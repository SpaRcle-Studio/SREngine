#
# Created by Monika on 28.11.2026.
#
# PostToolUse hook for Edit/Write: checks the written C++ code against CLAUDE.md rules.
# The tool has already run; violations are returned to the agent as JSON "decision": "block" with a reason.
# Only violations added by the edit are reported: those already present in the replaced text are not.

import collections
import json
import re
import sys

CPP_EXTENSIONS = (".cpp", ".cc", ".cxx", ".h", ".hpp", ".inl")
HEADER_EXTENSIONS = (".h", ".hpp")
SOURCE_EXTENSIONS = (".cpp", ".cc", ".cxx")

FORBIDDEN_STD = (
    "vector", "deque", "list", "forward_list", "map", "multimap", "unordered_map", "unordered_multimap",
    "set", "multiset", "unordered_set", "unordered_multiset", "string", "wstring", "u8string", "u16string",
    "u32string", "string_view", "wstring_view", "pair", "make_pair", "tuple", "make_tuple", "tie", "optional",
    "nullopt", "make_optional", "function", "bind", "ranges", "views", "unique_ptr", "make_unique",
    "shared_ptr", "make_shared", "weak_ptr", "enable_shared_from_this", "stack", "queue", "priority_queue",
    "to_string", "to_wstring", "stringstream", "ostringstream", "istringstream",
)

FORBIDDEN_INCLUDES = (
    "vector", "deque", "list", "map", "unordered_map", "set", "unordered_set", "string", "string_view",
    "optional", "functional", "tuple", "utility", "memory", "ranges", "sstream", "thread", "queue", "stack",
)

# std::thread::hardware_concurrency() and std::thread::id do not create a thread.
STD_PATTERN = re.compile(r"\bstd::(?:" + "|".join(FORBIDDEN_STD) + r"|thread(?!\s*::))\b")
INCLUDE_PATTERN = re.compile(r"^\s*#\s*include\s*<(?:" + "|".join(FORBIDDEN_INCLUDES) + r")>", re.MULTILINE)

OTHER_RULES = (
    (re.compile(r"^\s*#\s*pragma\s+once", re.MULTILINE), "#pragma once — нужен guard #ifndef SR_ENGINE_<МОДУЛЬ>_<ФАЙЛ>_H"),
    (re.compile(r"\bnamespace\s*\{"), "анонимный namespace — вынеси хелперы в отдельный файл с именованным namespace"),
    (re.compile(r"\bauto\s*\*|\bauto\s*&(?!&)"), "auto*/auto& — используй auto&&"),
    (re.compile(r"^\s*using\s+namespace\b", re.MULTILINE), "using namespace запрещён"),
)

COMMENT_OR_LITERAL = re.compile(
    r"\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])'|//[^\n]*|/\*.*?\*/", re.DOTALL)

TEMPORARY_PATH = re.compile(r"/(tmp|temp|scratchpad)/")


def ReadInput():
    try:
        return json.loads(sys.stdin.buffer.read().decode("utf-8", errors="replace"))
    except Exception:
        return {}


def StripCommentsAndLiterals(text):
    return COMMENT_OR_LITERAL.sub(lambda match: "" if match.group(0).startswith("/") else "\"\"", text)


def GetChange(toolName, toolInput, toolResponse):
    """Returns the replaced text, the written text and whether the file is new."""
    if toolName != "Write":
        return toolInput.get("old_string") or "", toolInput.get("new_string") or "", False

    written = toolInput.get("content") or ""
    if toolResponse.get("type") != "update":
        return "", written, True

    original = toolResponse.get("originalFile")
    if isinstance(original, str):
        return original, written, False

    lines = [line for hunk in (toolResponse.get("structuredPatch") or []) for line in (hunk.get("lines") or [])]
    return ("\n".join(line[1:] for line in lines if line.startswith("-")),
            "\n".join(line[1:] for line in lines if line.startswith("+")), False)


def FindAdded(pattern, oldCode, newCode):
    added = collections.Counter(match.strip() for match in pattern.findall(newCode))
    added.subtract(match.strip() for match in pattern.findall(oldCode))
    return sorted(name for name, count in added.items() if count > 0)


def CheckCode(oldText, newText):
    problems = []
    oldCode = StripCommentsAndLiterals(oldText)
    newCode = StripCommentsAndLiterals(newText)

    stdUsages = FindAdded(STD_PATTERN, oldCode, newCode)
    if stdUsages:
        problems.append("STL вместо типов движка: " + ", ".join(stdUsages)
                        + " (замени на SR_UTILS_NS::/SR_HTYPES_NS:: аналоги или объясни, почему оставлено)")

    includes = FindAdded(INCLUDE_PATTERN, oldCode, newCode)
    if includes:
        problems.append("инклюд STL (" + ", ".join(includes) + ") — STL уже в pch")

    for pattern, message in OTHER_RULES:
        if len(pattern.findall(newCode)) > len(pattern.findall(oldCode)):
            problems.append(message)

    return problems


def CheckNewFile(text, path):
    problems = []

    if path.endswith(SOURCE_EXTENSIONS) and "/inc/" in path:
        problems.append("cpp лежит в inc — cpp только в src")

    if path.endswith(HEADER_EXTENSIONS) and "/src/" in path:
        problems.append("h лежит в src — h только в inc")

    if not re.match(r"\s*//\s*\n\s*//\s*Created by .+ on \d{2}\.\d{2}\.\d{4}\.", text):
        problems.append("нет шапки `// Created by <author> on DD.MM.YYYY.`")

    if path.endswith(HEADER_EXTENSIONS) and not re.search(r"^\s*#ifndef\s+SR_ENGINE_\w+_H\b", text, re.MULTILINE):
        problems.append("нет guard #ifndef SR_ENGINE_<МОДУЛЬ>_<ФАЙЛ>_H")

    return problems


def IsChecked(path):
    if not path.endswith(CPP_EXTENSIONS) or path.endswith(".generated.hpp"):
        return False

    if "/codegen/" in path or TEMPORARY_PATH.search(path):
        return False

    return path.count("/libs/") == 0 or (path.count("/libs/") == 1 and "/engine/libs/" in path)


def Main():
    data = ReadInput()
    toolInput = data.get("tool_input") or {}
    toolResponse = data.get("tool_response")
    path = toolInput.get("file_path") or ""
    normalizedPath = path.replace("\\", "/").lower()

    if not IsChecked(normalizedPath):
        return 0

    oldText, newText, isNewFile = GetChange(
        data.get("tool_name") or "", toolInput, toolResponse if isinstance(toolResponse, dict) else {})

    problems = CheckCode(oldText, newText)
    if isNewFile and newText:
        problems += CheckNewFile(newText, normalizedPath)
    if not problems:
        return 0

    reason = "check_source.py : " + path + " нарушает CLAUDE.md:\n- " + "\n- ".join(problems) \
        + "\nИсправь, если это не осознанное исключение (тогда упомяни его в итоге)."
    sys.stdout.write(json.dumps({"decision": "block", "reason": reason}))
    return 0


if __name__ == "__main__":
    sys.exit(Main())

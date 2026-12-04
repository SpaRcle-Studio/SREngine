#
# Created by Monika on 28.11.2026.
#
# PreToolUse hook for Bash/PowerShell.
# Shell edits of sources are always blocked (exit code 2, stderr is shown to the agent).
# Direct calls of build tools and compilers bypass codegen and the user's build directory, so they require
# user confirmation ("ask"); .claude/scripts/build.py and run.py are allowed. SRENGINE_ALLOW_BUILD=1 in the
# environment of Claude Code disables this check for the whole session.

import json
import os
import re
import sys

BLOCKED_PROGRAMS = {
    "cmake", "cmake-gui", "ctest", "ninja", "msbuild", "make", "mingw32-make", "nmake",
    "cl", "clang", "clang++", "clang-cl", "gcc", "g++", "devenv",
}

SOURCE_EXTENSION = r"\.(cpp|cc|cxx|c|h|hpp|inl|srsl|as)\b"

SHELL_EDIT_PATTERNS = [
    (r"\bsed\b[^|;&]*\s-[a-zA-Z]*i", "sed -i"),
    (r"\bsed\b[^|;&]*--in-place", "sed --in-place"),
    (r"\bperl\b[^|;&]*\s-[a-zA-Z]*i", "perl -i"),
    (r"(?<![0-9&\-=])>>?\s*['\"]?[^\s'\"|;&>]*" + SOURCE_EXTENSION, "перенаправление вывода в исходник"),
    (r"\btee\b[^|;&]*" + SOURCE_EXTENSION, "tee в исходник"),
    (r"\b(Set-Content|Add-Content|Out-File|WriteAllText|WriteAllLines)\b[^|;]*" + SOURCE_EXTENSION, "запись PowerShell в исходник"),
]

SHELL_LAUNCHERS = {"cmd", "powershell", "pwsh", "bash", "sh"}

SHELL_COMMAND_FLAGS = {"/c", "//c", "/k", "-c", "-command"}

COMMAND_PREFIXES = {"&", "sudo", "time", "call", "start", "exec", "env", "command", "start-process", "-filepath"}

SEPARATORS = ("&&", "||", "$(", ";", "|", "\n", "`", "(", ")")


def ReadInput():
    try:
        return json.loads(sys.stdin.buffer.read().decode("utf-8", errors="replace"))
    except Exception:
        return {}


def NormalizeProgram(token):
    token = token.strip("'\"")
    token = token.replace("\\", "/").split("/")[-1].lower()
    for suffix in (".exe", ".bat", ".cmd", ".ps1"):
        if token.endswith(suffix):
            token = token[:-len(suffix)]
    return token


def SplitSegments(command):
    """Splits by command separators outside quotes, so text inside string arguments is never treated as a command."""
    segments = []
    current = []
    quote = None
    index = 0

    while index < len(command):
        character = command[index]

        if quote:
            current.append(character)
            if character == quote:
                quote = None
            index += 1
            continue

        if character == "\\" and index + 1 < len(command) and command[index + 1] in "\"'":
            current.append(command[index:index + 2])
            index += 2
            continue

        if character in "\"'":
            quote = character
            current.append(character)
            index += 1
            continue

        separator = next((item for item in SEPARATORS if command.startswith(item, index)), None)
        if separator:
            segments.append("".join(current))
            current = []
            index += len(separator)
            continue

        current.append(character)
        index += 1

    segments.append("".join(current))
    return segments


def Tokenize(segment):
    tokens = []
    current = []
    quote = None
    hasToken = False

    for character in segment:
        if quote:
            if character == quote:
                quote = None
            else:
                current.append(character)
        elif character in "\"'":
            quote = character
            hasToken = True
        elif character.isspace():
            if hasToken:
                tokens.append("".join(current))
                current = []
                hasToken = False
        else:
            current.append(character)
            hasToken = True

    if hasToken:
        tokens.append("".join(current))

    return tokens


def GetSegmentTokens(segment):
    tokens = Tokenize(segment)
    while tokens and (tokens[0].lower() in COMMAND_PREFIXES or re.match(r"^\w+=", tokens[0])):
        tokens = tokens[1:]
    return tokens


def FindBuildCommand(command):
    for segment in SplitSegments(command):
        tokens = GetSegmentTokens(segment)
        if not tokens:
            continue

        program = NormalizeProgram(tokens[0])

        if program in BLOCKED_PROGRAMS or program.startswith("vcvars"):
            return f"прямой запуск `{program}`"

        if program in SHELL_LAUNCHERS:
            for index, token in enumerate(tokens[1:], start=1):
                if token.lower() in SHELL_COMMAND_FLAGS:
                    nested = FindBuildCommand(" ".join(tokens[index + 1:]))
                    if nested:
                        return nested
                    break

    return None


def FindShellEdit(command):
    if not re.search(SOURCE_EXTENSION, command, re.IGNORECASE):
        return None

    for pattern, name in SHELL_EDIT_PATTERNS:
        if re.search(pattern, command, re.IGNORECASE):
            return f"правка исходников через shell ({name}) запрещена CLAUDE.md: используй Edit/Write"

    if re.search(r"\b(python3?|py|node|ruby)\b", command, re.IGNORECASE) \
            and re.search(r"\.write\(|write_text|writeFileSync|open\([^)]*['\"][wa]", command):
        return "правка исходников скриптом запрещена CLAUDE.md: используй Edit/Write"

    return None


def Main():
    data = ReadInput()
    command = (data.get("tool_input") or {}).get("command") or ""
    if not command:
        return 0

    violation = FindShellEdit(command)
    if violation:
        sys.stderr.buffer.write(f"guard_shell.py : заблокировано — {violation}.\n".encode("utf-8"))
        return 2

    if os.environ.get("SRENGINE_ALLOW_BUILD") == "1":
        return 0

    buildCommand = FindBuildCommand(command)
    if buildCommand:
        reason = (f"guard_shell.py : {buildCommand} — по CLAUDE.md сборка только через .claude/scripts/build.py "
                  f"(кодоген и конфигурация пользователя). Разрешить этот вызов?")
        output = {
            "hookSpecificOutput": {
                "hookEventName": "PreToolUse",
                "permissionDecision": "ask",
                "permissionDecisionReason": reason,
            }
        }
        sys.stdout.write(json.dumps(output))

    return 0


if __name__ == "__main__":
    sys.exit(Main())

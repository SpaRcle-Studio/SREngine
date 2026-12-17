#
# Created by Monika on 28.11.2026.
#
# PreToolUse hook for Bash/PowerShell.
# - Writing to a source file through shell is blocked (exit code 2, stderr is shown to the agent). The written file is
#   what matters: other file types and temporary directories are allowed.
# - Direct calls of build tools and compilers bypass codegen and the user's build directory, so they require
#   confirmation ("ask"). SRENGINE_ALLOW_BUILD=1 in the environment of Claude Code disables this check.
# - `git -C <path> commit` and similar require confirmation: permission rules match only `git <command>`.

import json
import os
import re
import sys

BUILD_PROGRAMS = {
    "cmake", "cmake-gui", "ctest", "ninja", "msbuild", "make", "mingw32-make", "nmake",
    "cl", "clang", "clang++", "clang-cl", "gcc", "g++", "devenv",
}

INFO_FLAGS = {"--version", "-version", "--help", "-help"}

NINJA_READ_TOOLS = {"deps", "query", "commands", "targets", "graph", "inputs", "missingdeps", "compdb", "rules"}

# Same commands as in permissions.ask of .claude/settings.json.
GIT_COMMANDS = {
    "commit", "reset", "rebase", "push", "merge", "cherry-pick", "stash", "clean", "restore", "checkout", "switch",
}

GIT_OPTIONS_WITH_VALUE = {"-C", "-c", "--git-dir", "--work-tree", "--namespace"}

EXTENSIONS = r"\.(?:cpp|cc|cxx|c|h|hpp|inl|srsl|as)"
SOURCE_PATH = re.compile(EXTENSIONS + r"$", re.IGNORECASE)
SOURCE_LITERAL = re.compile(r"""(['"])([^'"\n]*""" + EXTENSIONS + r")\1", re.IGNORECASE)
HAS_EXTENSION = re.compile(r"\.\w+$")
SOURCE_HINT = re.compile(EXTENSIONS + r"\b|\b(?:src|inc|Scripts|Shaders)\b")

TEMPORARY_PATH = re.compile(r"(^|/)(tmp|temp|scratchpad)(/|$)|^/dev/|^nul$", re.IGNORECASE)

SHELL_LAUNCHERS = {"cmd", "powershell", "pwsh", "bash", "sh"}
SHELL_COMMAND_FLAGS = {"/c", "//c", "/k", "-c", "-lc", "-command"}
SCRIPT_LAUNCHERS = {"python", "python3", "py", "node", "ruby", "perl"}
SCRIPT_FLAGS = {"-c", "-e", "--eval"}
SCRIPT_EXTENSIONS = (".py", ".js", ".mjs", ".rb", ".pl")

PREFIXES = {
    "&", "sudo", "time", "call", "start", "exec", "env", "command", "start-process", "-filepath", "nohup",
    "if", "then", "elif", "else", "while", "until", "do", "{", "}", "!",
}
XARGS_OPTIONS_WITH_VALUE = {"-I", "-n", "-P", "-L", "-d", "-a", "-s"}

POWERSHELL_WRITERS = {"set-content", "add-content", "out-file", "sc", "ac"}
POWERSHELL_PATH_FLAGS = {"-path", "-literalpath", "-filepath"}

HEREDOC = re.compile(r"<<-?[ \t]*(['\"]?)(\w+)\1([^\n]*)\n(.*?)(?:^[ \t]*\2[ \t]*$|\Z)", re.DOTALL | re.MULTILINE)
VARIABLE = re.compile(r"\$(?:env:)?\{?(\w+)\}?", re.IGNORECASE)

SCRIPT_WRITES = (
    re.compile(r"""\bopen\(\s*([^,()]+(?:\([^()]*\))?)\s*,\s*(?:mode\s*=\s*)?[rbu]*['"][rbt]*[wax+]"""),
    re.compile(r"""\bPath\(([^()]*)\)\s*\.\s*(?:write_text|write_bytes|open\(\s*['"][wax])"""),
    re.compile(r"""\b([A-Za-z_]\w*)\s*\.\s*(?:write_text|write_bytes|open\(\s*['"][wax])"""),
    re.compile(r"""\b(?:writeFileSync|writeFile|appendFileSync)\(\s*([^,()]+)"""),
)
POWERSHELL_FILE_WRITE = re.compile(r"\[(?:System\.)?IO\.File\]::(?:Write|Append)\w+\(\s*([^,()]+)", re.IGNORECASE)


class Segment:
    def __init__(self):
        self.words = []
        self.redirects = []
        self.heredocs = []


def ReadInput():
    try:
        return json.loads(sys.stdin.buffer.read().decode("utf-8", errors="replace"))
    except Exception:
        return {}


def NormalizeProgram(token):
    token = token.replace("\\", "/").split("/")[-1].lower()
    for suffix in (".exe", ".bat", ".cmd", ".ps1"):
        if token.endswith(suffix):
            token = token[:-len(suffix)]
    return token


def Parse(command, isPowerShell):
    """Splits a command into segments with words and redirect targets; quoted text never becomes a command."""
    heredocs = []

    def TakeHeredoc(match):
        heredocs.append(match.group(4))
        return f" \x00{len(heredocs) - 1}\x00 " + match.group(3) + "\n"

    if not isPowerShell:
        command = HEREDOC.sub(TakeHeredoc, command)
        command = command.replace("\\\r\n", " ").replace("\\\n", " ")

    segments = [Segment()]
    word = []
    hasWord = False
    isRedirect = False
    quote = None
    index = 0

    def FinishWord():
        nonlocal word, hasWord, isRedirect
        if hasWord:
            text = "".join(word)
            heredoc = re.fullmatch("\x00(\\d+)\x00", text)
            if heredoc:
                segments[-1].heredocs.append(heredocs[int(heredoc.group(1))])
            elif isRedirect:
                segments[-1].redirects.append(text)
                isRedirect = False
            else:
                segments[-1].words.append(text)
        word = []
        hasWord = False

    while index < len(command):
        character = command[index]
        following = command[index + 1:index + 2]

        if quote:
            if character == "\\" and quote == "\"" and not isPowerShell and following in ("\"", "\\", "$", "`"):
                word.append(following)
                index += 2
                continue
            if character == quote:
                quote = None
            else:
                word.append(character)
            index += 1
            continue

        if character in "\"'":
            quote = character
            hasWord = True
        elif character == "\\" and following and following in "\"' \\$&|;()<>" and not isPowerShell:
            word.append(following)
            hasWord = True
            index += 1
        elif character == "#" and not hasWord:
            end = command.find("\n", index)
            index = len(command) if end < 0 else end
            continue
        elif character == ">":
            if "".join(word) in ("1", "2", "*"):
                word = []
                hasWord = False
            FinishWord()
            if following == ">":
                index += 1
            if command[index + 1:index + 2] == "&":
                index += 1
                while command[index + 1:index + 2].isdigit():
                    index += 1
            else:
                isRedirect = True
        elif character == "&" and following == ">":
            FinishWord()
        elif character == "&" and isPowerShell and not hasWord and not segments[-1].words:
            pass
        elif character in ";|&\n()`":
            FinishWord()
            isRedirect = False
            segments.append(Segment())
        elif character.isspace():
            FinishWord()
        else:
            word.append(character)
            hasWord = True

        index += 1

    FinishWord()
    return [segment for segment in segments if segment.words or segment.redirects or segment.heredocs]


def SkipPrefixes(words):
    while words:
        program = NormalizeProgram(words[0])
        if words[0].lower() in PREFIXES or re.match(r"^\w+=", words[0]):
            words = words[1:]
        elif program == "timeout":
            words = words[1:]
            while words and (words[0].startswith("-") or re.fullmatch(r"[\d.]+[smhd]?", words[0])):
                words = words[1:]
        elif program == "xargs":
            words = words[1:]
            while words and words[0].startswith("-"):
                words = words[2 if words[0] in XARGS_OPTIONS_WITH_VALUE else 1:]
        else:
            break
    return words


class Analyzer:
    def __init__(self, isPowerShell, directory):
        self.isPowerShell = isPowerShell
        self.directory = directory
        self.hasSourceHint = False
        self.variables = {}
        self.edit = None
        self.ask = None

    def Expand(self, text):
        for _ in range(4):
            expanded = VARIABLE.sub(
                lambda match: self.variables.get(match.group(1), os.environ.get(match.group(1), match.group(0))), text)
            if expanded == text:
                break
            text = expanded
        return text

    def IsTemporary(self, path):
        path = self.Expand(path).strip("'\"").replace("\\", "/")
        isAbsolute = re.match(r"^([A-Za-z]:|/|~|\$)", path)
        if not isAbsolute:
            path = self.directory.replace("\\", "/") + "/" + path

        parts = []
        for part in path.split("/"):
            if part == ".." and parts:
                parts.pop()
            elif part != ".":
                parts.append(part)
        return TEMPORARY_PATH.search("/".join(parts)) is not None

    def IsSource(self, path):
        return SOURCE_PATH.search(self.Expand(path).strip("'\"")) is not None and not self.IsTemporary(path)

    def ReportEdit(self, name, path):
        self.edit = self.edit or f"{name} → {path}"

    def CheckInPlaceEdit(self, program, words):
        isInPlace = any(re.match(r"^-[a-zA-Z]*i", word) or word.startswith("--in-place") for word in words)
        if not isInPlace:
            return

        hasScriptFlag = any(re.match(r"^-[a-zA-Z]*[ef]$", word) or word.startswith("--expression") for word in words)
        files = []
        isValue = False
        for word in words:
            if isValue:
                isValue = False
            elif word.startswith("-"):
                isValue = re.match(r"^-[a-zA-Z]*[ef]$", word) is not None
            else:
                files.append(word)
        if not hasScriptFlag:
            files = files[1:]

        if not files:
            if self.hasSourceHint and not self.IsTemporary("."):
                self.ReportEdit(program + " -i", "список файлов из другой команды")
            return

        for path in files:
            isUnknown = not HAS_EXTENSION.search(self.Expand(path)) and not self.IsTemporary(path)
            if self.IsSource(path) or (isUnknown and self.hasSourceHint):
                self.ReportEdit(program + " -i", path)

    def CheckPowerShellWrite(self, program, words):
        if program not in POWERSHELL_WRITERS:
            return

        target = None
        for index, word in enumerate(words):
            if word.lower() in POWERSHELL_PATH_FLAGS and index + 1 < len(words):
                target = words[index + 1]
                break
        if target is None:
            target = next((word for word in words if not word.startswith("-")), None)
        if target and self.IsSource(target):
            self.ReportEdit(program, target)

    def CheckScript(self, code, arguments):
        """A target that is not a literal is unknown, so every source path of the script that is not read counts."""
        targets = [match.group(1).strip() for pattern in SCRIPT_WRITES for match in pattern.finditer(code)]
        for target in targets:
            literal = re.fullmatch(r"""[rbfu]*(['"])(.*)\1""", target) or re.search(r"""(['"])([^'"]*\.\w+)\1$""", target)
            if not literal:
                assignments = re.findall(
                    r"""^\s*""" + re.escape(target) + r"""\s*=\s*[rbfu]*(['"])([^'"\n]*)\1\s*(?:[;#]|$)""", code, re.MULTILINE)
                literals = [path for _, path in assignments]
                isParameter = re.search(r"\bdef\s+\w+\([^)]*\b" + re.escape(target) + r"\b", code)
                isLoop = re.search(r"\bfor\s[^\n:]*\b" + re.escape(target) + r"\b[^\n:]*\bin\b", code)
                if not literals or isParameter or isLoop:
                    readOnly = {path for _, path in re.findall(r"""\bopen\(\s*[rbfu]*(['"])([^'"\n]+)\1\s*(?:\)|,\s*encoding)""", code)}
                    literals += [path for _, path in SOURCE_LITERAL.findall(code)
                                 if path not in readOnly and re.fullmatch(r"[\w./\\:$%{} +-]+", path)
                                 and not re.fullmatch(EXTENSIONS, path, re.IGNORECASE)]
                    if "argv" in code:
                        literals += arguments
            else:
                literals = [literal.group(2)]

            for path in literals:
                if self.IsSource(path):
                    self.ReportEdit("скрипт", path)

    def CheckBuild(self, program, words):
        if program not in BUILD_PROGRAMS and not program.startswith("vcvars"):
            return
        if words and all(word.lower() in INFO_FLAGS for word in words):
            return
        if program == "ninja" and any(
                word == "-t" and words[index + 1:index + 2] and words[index + 1] in NINJA_READ_TOOLS
                for index, word in enumerate(words)):
            return
        if os.environ.get("SRENGINE_ALLOW_BUILD") != "1":
            self.ask = self.ask or (f"прямой запуск `{program}` — по CLAUDE.md сборка только через .claude/scripts/build.py "
                                    f"(кодоген и конфигурация пользователя)")

    def CheckGit(self, words):
        index = 0
        while index < len(words) and words[index].startswith("-"):
            index += 2 if words[index] in GIT_OPTIONS_WITH_VALUE else 1
        if index == 0 or index >= len(words) or words[index] not in GIT_COMMANDS:
            return
        if words[index] == "stash" and words[index + 1:index + 2] and words[index + 1] in ("list", "show"):
            return
        self.ask = self.ask or f"`git {words[index]}` — по CLAUDE.md только по явной просьбе пользователя"

    def CheckSegment(self, segment):
        for path in segment.redirects:
            if self.IsSource(path):
                self.ReportEdit("перенаправление вывода", path)

        words = segment.words
        assignment = re.match(r"^(\w+)=(.*)$", words[0], re.DOTALL) if words else None
        if assignment:
            self.variables[assignment.group(1)] = self.Expand(assignment.group(2))
        elif self.isPowerShell and len(words) >= 3 and words[0].startswith("$") and words[1] == "=":
            self.variables[words[0][1:]] = self.Expand(words[2])
        elif len(words) >= 4 and words[0] == "for" and words[2] == "in":
            self.variables[words[1]] = self.Expand(words[3])

        words = SkipPrefixes(words)
        if not words:
            return

        program = NormalizeProgram(self.Expand(words[0]))
        arguments = words[1:]

        if program in ("cd", "set-location", "pushd") and arguments:
            path = self.Expand(arguments[-1]).replace("\\", "/")
            isAbsolute = re.match(r"^([A-Za-z]:|/|~|\$)", path)
            self.directory = path if isAbsolute else self.directory + "/" + path
        elif program in ("sed", "perl"):
            self.CheckInPlaceEdit(program, arguments)
        elif program == "tee" or program == "tee-object":
            for path in arguments:
                if self.IsSource(path):
                    self.ReportEdit("tee", path)
        elif program == "git":
            self.CheckGit(arguments)

        self.CheckPowerShellWrite(program, arguments)
        self.CheckBuild(program, arguments)

        if program in SCRIPT_LAUNCHERS:
            if arguments[:1] == ["-m"] and arguments[1:]:
                self.CheckBuild(NormalizeProgram(arguments[1]), arguments[2:])
            for code in segment.heredocs:
                self.CheckScript(code, arguments)
            for index, word in enumerate(arguments[:-1]):
                if word in SCRIPT_FLAGS:
                    self.CheckScript(arguments[index + 1], arguments[index + 2:])
                    break
        elif program in SHELL_LAUNCHERS:
            for code in segment.heredocs:
                self.CheckCommand(code)
            for index, word in enumerate(arguments):
                if word.lower() in SHELL_COMMAND_FLAGS:
                    self.CheckCommand(" ".join(arguments[index + 1:]))
                    break
        elif any(path.lower().endswith(SCRIPT_EXTENSIONS) for path in segment.redirects):
            for code in segment.heredocs:
                self.CheckScript(code, [])

    def CheckCommand(self, command):
        self.hasSourceHint = self.hasSourceHint or SOURCE_HINT.search(command) is not None
        if self.isPowerShell:
            for target in POWERSHELL_FILE_WRITE.findall(command):
                if self.IsSource(target.strip()):
                    self.ReportEdit("запись PowerShell", target.strip())
        for segment in Parse(command, self.isPowerShell):
            self.CheckSegment(segment)


def Main():
    data = ReadInput()
    command = (data.get("tool_input") or {}).get("command") or ""
    if not command:
        return 0

    analyzer = Analyzer(data.get("tool_name") == "PowerShell", data.get("cwd") or os.getcwd())
    analyzer.CheckCommand(command)

    if analyzer.edit:
        sys.stderr.buffer.write((f"guard_shell.py : заблокировано — правка исходника через shell ({analyzer.edit}). "
                                 f"По CLAUDE.md исходники меняются только Edit/Write; временные папки и остальные типы "
                                 f"файлов разрешены.\n").encode("utf-8"))
        return 2

    if analyzer.ask:
        output = {
            "hookSpecificOutput": {
                "hookEventName": "PreToolUse",
                "permissionDecision": "ask",
                "permissionDecisionReason": f"guard_shell.py : {analyzer.ask}. Разрешить этот вызов?",
            }
        }
        sys.stdout.write(json.dumps(output))

    return 0


if __name__ == "__main__":
    sys.exit(Main())

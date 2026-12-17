#
# Created by Monika on 28.11.2026.
#
# Builds SREngine the same way the IDE does: CMake reconfigure (runs CI/scripts/codegen.py) and
# `cmake --build` of an existing build directory inside the MSVC environment.
# Reconfigure is skipped when the engine source file set, headers and codegen inputs did not change since the last
# configure made by this script (<build dir>/claude-configure-manifest.json).
# The full log goes to <build dir>/claude-build.log (lines prefixed with seconds since the step start),
# stdout gets only a short summary of errors.
#
# Usage: python .claude/scripts/build.py [--config auto|debug|release|release-monolithic] [--dir <build dir>]
#                                        [--target SREngine|all|<target>] [--no-configure|--force-configure]
#                                        [--keep-going] [--clean-pch]
#   --config auto (default) -> the build directory of the profile the user has selected in CLion

import argparse
import glob
import json
import os
import re
import subprocess
import sys
import time

from build_config import DEFAULT_BUILD_DIRECTORIES, ROOT_DIRECTORY, FindRunningBuildProcesses, GetBuildDirectory

VSWHERE_PATH = r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"

ERROR_PATTERN = re.compile(r"\berror [A-Z]+\d+|fatal error|\berror:|^FAILED:|CMake Error|unresolved external|LINK : fatal", re.IGNORECASE)

# Errors that a stale precompiled header produces: members/identifiers missing although the header declares them,
# or a missing .pch whose producing cmake_pch.cxx.obj ninja still considers up to date.
STALE_PCH_PATTERN = re.compile(r"error C2039|error C3861|error C2511|cmake_pch\.cxx\.pch", re.IGNORECASE)

MAX_REPORTED_ERRORS = 40

CONFIGURE_MANIFEST_NAME = "claude-configure-manifest.json"

# Only the presence of these files matters to configure (BuildGenerator lists them); their content is ninja's business.
SOURCE_EXTENSIONS = (".cpp", ".c", ".cc", ".cxx")

MODULE_TRACKED_SUBDIRECTORIES = ("inc", "src", "cxx", "py")


def DecodeToolOutput(rawLine):
    # MSVC without the English language pack ignores VSLANG and prints in the console OEM code page.
    try:
        return rawLine.decode("utf-8")
    except UnicodeDecodeError:
        return rawLine.decode("oem" if sys.platform == "win32" else "latin-1", errors="replace")


def CleanPrecompiledHeaders(buildDirectory):
    # The .pch is a byproduct of cmake_pch.cxx.obj, so both must go, otherwise ninja will not regenerate it.
    removed = 0
    for pattern in ("cmake_pch.cxx.obj", "cmake_pch.cxx.pch"):
        for path in glob.glob(os.path.join(buildDirectory, "**", pattern), recursive=True):
            os.remove(path)
            removed += 1
    print(f"build.py : removed {removed} precompiled header file(s)")


def AddManifestFile(manifest, path):
    relative = os.path.relpath(path, ROOT_DIRECTORY).replace("\\", "/")
    manifest[relative] = 0 if path.endswith(SOURCE_EXTENSIONS) else os.stat(path).st_mtime_ns


def AddManifestDirectory(manifest, directory, recursive):
    if not os.path.isdir(directory):
        return

    if not recursive:
        for entry in os.scandir(directory):
            if entry.is_file():
                AddManifestFile(manifest, entry.path)
        return

    for currentDirectory, directoryNames, fileNames in os.walk(directory):
        directoryNames[:] = [name for name in directoryNames if name != "__pycache__"]
        for fileName in fileNames:
            AddManifestFile(manifest, os.path.join(currentDirectory, fileName))


def BuildConfigureManifest():
    """Inputs of configure that ninja does not track: the engine source file lists (BuildGenerator) and the headers,
    configs and scripts of codegen. CMake files are not needed: ninja reruns CMake (with codegen) when they change."""
    manifest = {}
    engineDirectory = os.path.join(ROOT_DIRECTORY, "Engine")
    moduleDirectories = [engineDirectory] + [entry.path for entry in os.scandir(os.path.join(engineDirectory, "libs")) if entry.is_dir()]

    for moduleDirectory in moduleDirectories:
        AddManifestDirectory(manifest, moduleDirectory, recursive=False)
        for subdirectory in MODULE_TRACKED_SUBDIRECTORIES:
            AddManifestDirectory(manifest, os.path.join(moduleDirectory, subdirectory), recursive=True)

    AddManifestDirectory(manifest, os.path.join(ROOT_DIRECTORY, "CI", "scripts"), recursive=False)
    for path in glob.glob(os.path.join(ROOT_DIRECTORY, "Resources", "Engine", "Utilities", "codegen*.json")):
        AddManifestFile(manifest, path)

    return manifest


def ReadConfigureManifest(buildDirectory):
    try:
        with open(os.path.join(buildDirectory, CONFIGURE_MANIFEST_NAME), encoding="utf-8") as file:
            return json.load(file)
    except (OSError, ValueError):
        return None


def WriteConfigureManifest(buildDirectory, manifest):
    path = os.path.join(buildDirectory, CONFIGURE_MANIFEST_NAME)
    if manifest is None:
        if os.path.isfile(path):
            os.remove(path)
        return

    with open(path, "w", encoding="utf-8") as file:
        json.dump(manifest, file)


def DescribeManifestChanges(previous, current):
    added = sorted(set(current) - set(previous))
    removed = sorted(set(previous) - set(current))
    changed = sorted(path for path in set(current) & set(previous) if current[path] != previous[path])
    parts = []
    for name, paths in (("added", added), ("removed", removed), ("changed", changed)):
        if paths:
            parts.append(f"{len(paths)} {name} ({paths[0]}{', ...' if len(paths) > 1 else ''})")
    return ", ".join(parts)


def ReadCache(buildDirectory):
    cachePath = os.path.join(buildDirectory, "CMakeCache.txt")
    if not os.path.isfile(cachePath):
        return None

    cache = {}
    with open(cachePath, encoding="utf-8", errors="replace") as file:
        for line in file:
            match = re.match(r"^([A-Za-z_0-9]+):[A-Z]+=(.*)$", line.rstrip("\n"))
            if match:
                cache[match.group(1)] = match.group(2)

    return cache


def FindVcvars(cache):
    compilerPath = cache.get("CMAKE_CXX_COMPILER", "").replace("\\", "/")
    marker = "/VC/Tools/MSVC/"
    if marker in compilerPath:
        vcvarsPath = compilerPath.split(marker)[0] + "/VC/Auxiliary/Build/vcvars64.bat"
        if os.path.isfile(vcvarsPath):
            return vcvarsPath

    if os.path.isfile(VSWHERE_PATH):
        result = subprocess.run([VSWHERE_PATH, "-latest", "-prerelease", "-products", "*", "-property", "installationPath"],
                                capture_output=True, text=True)
        installationPath = result.stdout.strip().splitlines()[0] if result.stdout.strip() else ""
        vcvarsPath = os.path.join(installationPath, "VC", "Auxiliary", "Build", "vcvars64.bat")
        if installationPath and os.path.isfile(vcvarsPath):
            return vcvarsPath

    return None


def GetMsvcEnvironment(vcvarsPath):
    result = subprocess.run(f'cmd /d /s /c ""{vcvarsPath}" >nul && set"', capture_output=True)
    if result.returncode != 0:
        return None

    environment = {}
    for line in result.stdout.decode("utf-8", errors="replace").splitlines():
        if "=" in line:
            name, value = line.split("=", 1)
            environment[name] = value

    environment["VSLANG"] = "1033"
    return environment


def RunStep(name, command, environment, logFile):
    logFile.write(f"\n===== {name}: {subprocess.list2cmdline(command)}\n")
    logFile.flush()

    errors = []
    started = time.time()
    process = subprocess.Popen(command, cwd=ROOT_DIRECTORY, env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

    for rawLine in process.stdout:
        line = DecodeToolOutput(rawLine).rstrip()
        logFile.write(f"[{time.time() - started:7.2f}] {line}\n")
        if ERROR_PATTERN.search(line) and line not in errors:
            errors.append(line)

    process.wait()
    duration = time.time() - started
    print(f"build.py : {name} - {'OK' if process.returncode == 0 else 'FAILED (code ' + str(process.returncode) + ')'}, {duration:.0f} s")

    return process.returncode, errors


def Main():
    parser = argparse.ArgumentParser(description="Configure (with codegen) and build SREngine.")
    parser.add_argument("--config", choices=["auto"] + sorted(DEFAULT_BUILD_DIRECTORIES.keys()), default="auto")
    parser.add_argument("--dir", help="build directory (absolute or relative to the repo root)")
    parser.add_argument("--target", default="SREngine", help="SREngine (engine with all its modules), all, or any CMake target")
    parser.add_argument("--no-configure", action="store_true", help="skip CMake reconfigure and codegen")
    parser.add_argument("--force-configure", action="store_true",
                        help="reconfigure even if no engine file was added/removed and no header or codegen input changed")
    parser.add_argument("--keep-going", action="store_true", help="continue building other targets after an error")
    parser.add_argument("--clean-pch", action="store_true", help="remove precompiled headers so they are rebuilt (stale PCH errors)")
    arguments = parser.parse_args()

    runningProcesses = FindRunningBuildProcesses()
    if runningProcesses:
        print(f"build.py : another build is running ({', '.join(runningProcesses)}), probably from the IDE. "
              "Two builds in one directory corrupt ninja state; wait for it to finish and retry.")
        return 3

    buildDirectory, source = GetBuildDirectory(arguments.config, arguments.dir)
    print(f"build.py : build directory from {source}")
    cache = ReadCache(buildDirectory)
    if cache is None:
        print(f"build.py : no CMakeCache.txt in {buildDirectory}. Configure it once from the IDE first.")
        return 2

    cmakePath = cache.get("CMAKE_COMMAND") or "cmake"

    if sys.platform == "win32":
        vcvarsPath = FindVcvars(cache)
        if not vcvarsPath:
            print("build.py : vcvars64.bat not found (neither near CMAKE_CXX_COMPILER nor via vswhere).")
            return 2

        environment = GetMsvcEnvironment(vcvarsPath)
        if environment is None:
            print(f"build.py : failed to initialize the MSVC environment from {vcvarsPath}.")
            return 2
    else:
        environment = os.environ.copy()

    logPath = os.path.join(buildDirectory, "claude-build.log")
    print(f"build.py : {buildDirectory} ({cache.get('CMAKE_BUILD_TYPE', '?')}), target {arguments.target}, log {logPath}")

    allErrors = []
    with open(logPath, "w", encoding="utf-8") as logFile:
        if not arguments.no_configure:
            manifest = BuildConfigureManifest()
            previousManifest = None if arguments.force_configure else ReadConfigureManifest(buildDirectory)

            if previousManifest == manifest:
                print("build.py : configure skipped - no engine files added/removed, no headers or codegen inputs changed "
                      "since the last configure (--force-configure to run it)")
            else:
                if previousManifest is not None:
                    print(f"build.py : configure inputs changed: {DescribeManifestChanges(previousManifest, manifest)}")

                WriteConfigureManifest(buildDirectory, None)
                code, errors = RunStep("configure + codegen", [cmakePath, "-S", ROOT_DIRECTORY, "-B", buildDirectory], environment, logFile)
                allErrors.extend(errors)
                if code != 0:
                    PrintErrors(allErrors, logPath)
                    return code

                WriteConfigureManifest(buildDirectory, manifest)

        if arguments.clean_pch:
            CleanPrecompiledHeaders(buildDirectory)

        buildCommand = [cmakePath, "--build", buildDirectory]
        if arguments.target != "all":
            buildCommand += ["--target", arguments.target]
        if arguments.keep_going and cache.get("CMAKE_GENERATOR", "").startswith("Ninja"):
            buildCommand += ["--", "-k", "0"]

        code, errors = RunStep("build", buildCommand, environment, logFile)
        allErrors.extend(errors)

    PrintErrors(allErrors, logPath)
    return code


def PrintErrors(errors, logPath):
    if not errors:
        return

    print(f"build.py : {len(errors)} error line(s), first {min(len(errors), MAX_REPORTED_ERRORS)}:")
    for line in errors[:MAX_REPORTED_ERRORS]:
        print("  " + line[:400])
    print(f"build.py : full log: {logPath}")

    if any(STALE_PCH_PATTERN.search(line) for line in errors):
        print("build.py : errors look like a stale precompiled header; if the declarations exist in the headers, "
              "rerun with --no-configure --clean-pch")


if __name__ == "__main__":
    # The console code page (cp1251 and others) cannot encode every compiler message.
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(Main())

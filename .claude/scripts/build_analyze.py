#
# Created by Monika on 04.12.2026.
#
# Compile time analysis of an existing ninja build directory, without running ninja:
#   times    - per target and per file compile times from .ninja_log (the latest record of every output)
#   sessions - the same records grouped by the ninja run that produced them last
#   headers  - headers outside the precompiled header ranked by how many translation units parse them,
#              from the dependencies MSVC reported with /showIncludes (.ninja_deps)
#   pch      - project headers inside the precompiled headers: editing one of them rebuilds every target
#   phases   - MSVC front-end vs back-end time per object, from claude-build.log of a build made with CL=/Bt+
#
# Usage: python .claude/scripts/build_analyze.py [times|sessions|headers|pch|phases|all] [--config auto|debug|...]
#                                                [--dir <build dir>] [--top N] [--filter <substring>]
#                                                [--project-only [--all-headers]] [--sessions N]

import argparse
import json
import os
import re
import struct
import sys
from collections import defaultdict

from build_config import DEFAULT_BUILD_DIRECTORIES, ROOT_DIRECTORY, GetBuildDirectory

TARGET_PATTERN = re.compile(r"CMakeFiles[\\/]([^\\/]+)\.dir[\\/]")
THIRD_PARTY_PATTERN = re.compile(r"[\\/]libs[\\/][^\\/]+[\\/]libs[\\/]|[\\/]Engine[\\/]libs[\\/]Utils[\\/]libs[\\/]", re.IGNORECASE)
PROJECT_SOURCE_DIRECTORIES = ("engine/libs/", "engine/src/", "engine/inc/")


def NormalizePath(path):
    return os.path.normpath(path).replace("\\", "/")


def IsProjectFile(path):
    relative = NormalizePath(os.path.relpath(path, ROOT_DIRECTORY)).lower() if os.path.isabs(path) else NormalizePath(path).lower()
    if relative.startswith(".."):
        return False

    if not relative.startswith(PROJECT_SOURCE_DIRECTORIES):
        return False

    return not THIRD_PARTY_PATTERN.search("/" + relative)


def GetTarget(output):
    match = TARGET_PATTERN.search(output)
    return match.group(1) if match else "<other>"


def ReadNinjaLog(buildDirectory):
    path = os.path.join(buildDirectory, ".ninja_log")
    if not os.path.isfile(path):
        return None

    records = {}
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            if line.startswith("#"):
                continue

            parts = line.rstrip("\n").split("\t")
            if len(parts) < 4:
                continue

            start, end = int(parts[0]), int(parts[1])
            records[parts[3]] = (end - start) / 1000.0

    return records


SESSION_GAP_MS = 3000


def ReadNinjaSessions(buildDirectory):
    """Groups .ninja_log records into ninja runs. Ninja recompacts the log in arbitrary order, so the line order
    is useless. The recorded mtime (100 ns ticks on Windows) is the command start time for ordinary edges and the real
    output mtime for restat edges (links), so mtime minus start or end gives the moment the run started."""
    path = os.path.join(buildDirectory, ".ninja_log")
    records = []
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            if line.startswith("#"):
                continue

            parts = line.rstrip("\n").split("\t")
            if len(parts) < 4:
                continue

            start, end, mtime = int(parts[0]), int(parts[1]), int(parts[2])
            if mtime <= 0:
                continue

            isRestat = parts[3].endswith((".dll", ".exe", ".lib", ".so", ".a", ".pdb", ".exp"))
            records.append((mtime // 10000 - (end if isRestat else start), start, end, parts[3]))

    sessions = []
    lastOrigin = None
    for origin, start, end, output in sorted(records):
        if lastOrigin is None or origin - lastOrigin > SESSION_GAP_MS:
            sessions.append([])
        sessions[-1].append((start, end, output))
        lastOrigin = origin

    return sessions


def PrintSessions(buildDirectory, arguments):
    sessions = ReadNinjaSessions(buildDirectory)
    shown = sessions[-arguments.sessions:]
    print(f"== Last {len(shown)} of {len(sessions)} ninja runs (log is compacted by ninja, older runs may be cut)")

    for index, session in enumerate(shown, start=len(sessions) - len(shown) + 1):
        edges = {}
        for start, end, output in session:
            edges.setdefault((start, end, GetTarget(output)), output)

        objects = [(end - start, output) for (start, end, target), output in edges.items() if output.endswith((".obj", ".o"))]
        wall = max(end for start, end, output in session) / 1000.0
        cpu = sum(end - start for start, end, target in edges) / 1000.0
        perTarget = defaultdict(int)
        for duration, output in objects:
            perTarget[GetTarget(output)] += 1

        targets = ", ".join(f"{target} {count}" for target, count in sorted(perTarget.items(), key=lambda item: -item[1])[:8])
        print(f"\n-- run {index}: wall {wall:.0f} s, CPU {cpu:.0f} s, {len(edges)} edges, {len(objects)} objects")
        if targets:
            print(f"   objects per target: {targets}")
        for duration, output in sorted(objects, reverse=True)[:arguments.top if arguments.mode == "sessions" else 5]:
            print(f"   {duration / 1000.0:>7.1f} s  {output}")


def ReadNinjaDeps(buildDirectory):
    """Returns {output path: [input paths]} with the latest dependency record of every output."""
    path = os.path.join(buildDirectory, ".ninja_deps")
    if not os.path.isfile(path):
        return None

    with open(path, "rb") as file:
        data = file.read()

    signature = b"# ninjadeps\n"
    if not data.startswith(signature):
        raise RuntimeError(f"{path}: unknown format")

    offset = len(signature)
    version = struct.unpack_from("<i", data, offset)[0]
    offset += 4
    if version != 4:
        raise RuntimeError(f"{path}: unsupported version {version}")

    nodes = []
    dependencies = {}
    while offset + 4 <= len(data):
        size = struct.unpack_from("<I", data, offset)[0]
        offset += 4
        isDeps = (size & 0x80000000) != 0
        size &= 0x7FFFFFFF
        if offset + size > len(data):
            break

        if isDeps:
            values = struct.unpack_from(f"<{size // 4}i", data, offset)
            dependencies[values[0]] = values[3:]
        else:
            nodes.append(data[offset:offset + size - 4].rstrip(b"\0").decode("utf-8", errors="replace"))

        offset += size

    result = {}
    for outputId, inputIds in dependencies.items():
        if outputId < len(nodes):
            result[nodes[outputId]] = [nodes[i] for i in inputIds if i < len(nodes)]

    return result


def ResolveInput(buildDirectory, path):
    return NormalizePath(path if os.path.isabs(path) else os.path.join(buildDirectory, path))


def FileLines(path, cache):
    if path not in cache:
        try:
            with open(path, "rb") as file:
                cache[path] = file.read().count(b"\n") + 1
        except OSError:
            cache[path] = 0

    return cache[path]


def DisplayPath(path):
    try:
        relative = os.path.relpath(path, ROOT_DIRECTORY)
    except ValueError:
        return path

    return path if relative.startswith("..") else NormalizePath(relative)


def PrintTimes(records, arguments):
    objects = {output: seconds for output, seconds in records.items() if output.endswith((".obj", ".o")) and "cmake_pch" not in output}
    pchs = {output: seconds for output, seconds in records.items() if "cmake_pch" in output and output.endswith((".obj", ".o"))}
    scans = {output: seconds for output, seconds in records.items() if output.endswith(".ddi")}
    links = {output: seconds for output, seconds in records.items() if output.endswith((".dll", ".exe", ".lib", ".so", ".a"))}

    if arguments.filter:
        objects = {output: seconds for output, seconds in objects.items() if arguments.filter.lower() in output.lower()}

    perTarget = defaultdict(lambda: [0.0, 0, 0.0])
    for output, seconds in objects.items():
        entry = perTarget[GetTarget(output)]
        entry[0] += seconds
        entry[1] += 1
        entry[2] = max(entry[2], seconds)

    total = sum(objects.values())
    print(f"== Compilation: {len(objects)} objects, {total:.0f} s CPU in total (latest record of every object)")
    print(f"{'target':<34}{'CPU s':>9}{'share':>8}{'files':>7}{'avg s':>8}{'max s':>8}")
    for target, (seconds, count, maximum) in sorted(perTarget.items(), key=lambda item: -item[1][0])[:arguments.top]:
        print(f"{target:<34}{seconds:>9.0f}{seconds / max(total, 1e-9) * 100:>7.1f}%{count:>7}{seconds / count:>8.1f}{maximum:>8.1f}")

    print(f"\n== Slowest objects (top {arguments.top})")
    for output, seconds in sorted(objects.items(), key=lambda item: -item[1])[:arguments.top]:
        print(f"{seconds:>8.1f} s  {GetTarget(output):<20} {re.sub(r'^.*?CMakeFiles[\\/][^\\/]+[\\/]', '', output)}")

    if pchs:
        print(f"\n== Precompiled headers: {sum(pchs.values()):.0f} s in total")
        for output, seconds in sorted(pchs.items(), key=lambda item: -item[1]):
            print(f"{seconds:>8.1f} s  {GetTarget(output)}")

    if scans:
        print(f"\n== Module dependency scans: {len(scans)} files, {sum(scans.values()):.0f} s")

    if links:
        print(f"\n== Linking / archiving: {sum(links.values()):.0f} s")
        for output, seconds in sorted(links.items(), key=lambda item: -item[1])[:arguments.top]:
            print(f"{seconds:>8.1f} s  {output}")


def ReadCompileCommands(buildDirectory):
    """Returns [(object path, source path)] from compile_commands.json."""
    path = os.path.join(buildDirectory, "compile_commands.json")
    if not os.path.isfile(path):
        return []

    with open(path, encoding="utf-8") as file:
        commands = json.load(file)

    result = []
    for command in commands:
        if "output" in command:
            directory = command.get("directory", buildDirectory)
            result.append((ResolveInput(directory, command["output"]), ResolveInput(directory, command["file"])))

    return result


def ReadSources(buildDirectory):
    return {output.lower(): source for output, source in ReadCompileCommands(buildDirectory)}


def CollectPchHeaders(deps, buildDirectory):
    pchHeaders = {}
    for output, inputs in deps.items():
        if "cmake_pch" in output and output.endswith((".obj", ".o")):
            pchHeaders[GetTarget(output)] = [ResolveInput(buildDirectory, path) for path in inputs]

    return pchHeaders


def CollectTranslationUnits(deps, buildDirectory, arguments):
    """Returns {output: (source, [headers])}; headers of the target's PCH are dropped: MSVC lists them again on
    every re-include, but the include guard makes them nearly free."""
    sources = ReadSources(buildDirectory)
    pchHeaders = {target: set(headers) for target, headers in CollectPchHeaders(deps, buildDirectory).items()}

    units = {}
    for output, inputs in deps.items():
        if not output.endswith((".obj", ".o")) or "cmake_pch" in output:
            continue
        if arguments.filter and arguments.filter.lower() not in output.lower():
            continue

        source = sources.get(ResolveInput(buildDirectory, output).lower(), output)
        if arguments.project_only and not IsProjectFile(source):
            continue

        skipped = pchHeaders.get(GetTarget(output), set())
        headers = [path for path in (ResolveInput(buildDirectory, path) for path in inputs) if path not in skipped and path != source]
        units[output] = (source, headers)

    return units


def PrintHeaders(deps, records, buildDirectory, arguments):
    units = CollectTranslationUnits(deps, buildDirectory, arguments)

    lineCache = {}
    usage = defaultdict(list)
    for output, (source, headers) in units.items():
        for path in headers:
            usage[path].append(output)

    print(f"== Headers outside the precompiled header, {len(units)} translation units")
    print("   lines*TUs approximates the parsing work the header adds to a full rebuild;")
    print("   TU s is the summed compile time of the units that include it (rebuild cost after editing it).")
    print(f"{'lines*TUs':>11}{'TUs':>6}{'lines':>8}{'TU s':>8}  header")

    rows = []
    for path, outputs in usage.items():
        if path.endswith((".cpp", ".c", ".cxx")):
            continue
        if arguments.project_only and not arguments.all_headers and not IsProjectFile(path):
            continue

        lines = FileLines(path, lineCache)
        rebuildSeconds = sum(records.get(output, 0.0) for output in outputs) if records else 0.0
        rows.append((lines * len(outputs), len(outputs), lines, rebuildSeconds, path))

    for weight, count, lines, rebuildSeconds, path in sorted(rows, key=lambda row: -row[0])[:arguments.top]:
        print(f"{weight:>11}{count:>6}{lines:>8}{rebuildSeconds:>8.0f}  {DisplayPath(path)}")

    print(f"\n== Translation units with the most headers outside the PCH (top {arguments.top})")
    print(f"{'headers':>8}{'lines':>9}{'s':>7}  source")
    perUnit = []
    for output, (source, headers) in units.items():
        lines = sum(FileLines(path, lineCache) for path in headers)
        perUnit.append((len(headers), lines, records.get(output, 0.0) if records else 0.0, source))

    for count, lines, seconds, source in sorted(perUnit, key=lambda row: -row[1])[:arguments.top]:
        print(f"{count:>8}{lines:>9}{seconds:>7.1f}  {DisplayPath(source)}")


def PrintPch(deps, records, buildDirectory, arguments):
    pchHeaders = CollectPchHeaders(deps, buildDirectory)

    if not pchHeaders:
        print("== No precompiled header dependencies found")
        return

    allUnitsSeconds = sum(seconds for output, seconds in records.items()
                          if output.endswith((".obj", ".o")) and GetTarget(output) in pchHeaders) if records else 0.0
    lineCache = {}
    union = set()
    for target, inputs in sorted(pchHeaders.items()):
        lines = sum(FileLines(path, lineCache) for path in inputs)
        projectCount = sum(1 for path in inputs if IsProjectFile(path))
        print(f"== PCH of {target}: {len(inputs)} headers ({projectCount} project), {lines} lines, built in {records.get(next((o for o in records if 'cmake_pch' in o and GetTarget(o) == target and o.endswith(('.obj', '.o'))), ''), 0.0):.1f} s")
        union.update(inputs)

    print("   ninja drops system headers (STL, Windows SDK) from the dependencies, they are not counted")

    projectHeaders = sorted((path for path in union if IsProjectFile(path)), key=lambda path: -FileLines(path, lineCache))
    print(f"\n== {len(projectHeaders)} project headers inside the PCH: editing any of them rebuilds ~{allUnitsSeconds:.0f} s of objects")
    for path in projectHeaders[:arguments.top]:
        print(f"{FileLines(path, lineCache):>7}  {DisplayPath(path)}")


PHASE_PATTERN = re.compile(r"time\(.*[\\/](c1xx|c2)\.dll\)=([\d.]+)s .*\[(.+?)\]")


def PrintPhases(buildDirectory, arguments):
    """MSVC front-end (c1xx: parsing, templates) vs back-end (c2: code and debug info generation) per object,
    from claude-build.log of a build run with the CL=/Bt+ environment variable."""
    path = os.path.join(buildDirectory, "claude-build.log")
    phases = defaultdict(lambda: [0.0, 0.0])
    if os.path.isfile(path):
        with open(path, encoding="utf-8", errors="replace") as file:
            for line in file:
                match = PHASE_PATTERN.search(line)
                if match:
                    phases[match.group(3)][0 if match.group(1) == "c1xx" else 1] += float(match.group(2))

    if not phases:
        print("== No /Bt+ timings in claude-build.log: rebuild with the CL environment variable set to /Bt+")
        print("   (PowerShell: $env:CL='/Bt+'; python .claude/scripts/build.py --no-configure --clean-pch; Remove-Item Env:CL)")
        print("   With CL set, cl.exe localizes the /showIncludes prefix despite VSLANG and ninja loses header dependencies")
        print("   of every object it compiles: run a plain `build.py --no-configure --clean-pch` right after the measurement.")
        return

    print("!! Header dependencies of the objects compiled with CL=/Bt+ are lost: rebuild them with a plain")
    print("!! `build.py --no-configure --clean-pch`, otherwise header edits will not trigger recompilation.\n")

    if arguments.filter:
        phases = {output: times for output, times in phases.items() if arguments.filter.lower() in output.lower()}

    targets = {source.lower(): GetTarget(output) for output, source in ReadCompileCommands(buildDirectory)}
    perTarget = defaultdict(lambda: [0.0, 0.0, 0])
    for source, (frontEnd, backEnd) in phases.items():
        entry = perTarget[targets.get(NormalizePath(source).lower(), "<other>")]
        entry[0] += frontEnd
        entry[1] += backEnd
        entry[2] += 1

    frontTotal = sum(times[0] for times in phases.values())
    backTotal = sum(times[1] for times in phases.values())
    print(f"== Compiler phases of {len(phases)} objects: front-end {frontTotal:.0f} s, back-end {backTotal:.0f} s")
    print(f"{'target':<30}{'front s':>9}{'back s':>9}{'back %':>8}{'files':>7}")
    for target, (frontEnd, backEnd, count) in sorted(perTarget.items(), key=lambda item: -(item[1][0] + item[1][1]))[:arguments.top]:
        print(f"{target:<30}{frontEnd:>9.0f}{backEnd:>9.0f}{backEnd / max(frontEnd + backEnd, 1e-9) * 100:>7.0f}%{count:>7}")

    frontTimes = sorted(times[0] for times in phases.values())
    percentiles = ", ".join(f"p{p} {frontTimes[min(len(frontTimes) - 1, len(frontTimes) * p // 100)]:.2f} s" for p in (5, 25, 50, 75, 95))
    print(f"\n   front-end distribution: min {frontTimes[0]:.2f} s, {percentiles}; the minimum approximates the fixed cost of a TU (PCH load)")

    for title, index in (("front-end", 0), ("back-end", 1)):
        print(f"\n== Slowest {title} (top {arguments.top})")
        for output, times in sorted(phases.items(), key=lambda item: -item[1][index])[:arguments.top]:
            print(f"{times[index]:>7.2f} s  (other phase {times[1 - index]:.2f} s)  {DisplayPath(output)}")


def Main():
    parser = argparse.ArgumentParser(description="Analyze compile times of an existing ninja build directory.")
    parser.add_argument("mode", nargs="?", choices=["times", "sessions", "headers", "pch", "phases", "all"], default="all")
    parser.add_argument("--sessions", type=int, default=5, help="how many latest ninja runs to show in the sessions mode")
    parser.add_argument("--config", choices=["auto"] + sorted(DEFAULT_BUILD_DIRECTORIES.keys()), default="auto")
    parser.add_argument("--dir", help="build directory (absolute or relative to the repo root)")
    parser.add_argument("--top", type=int, default=30)
    parser.add_argument("--filter", help="only objects whose path contains this substring (e.g. Graphics.dir)")
    parser.add_argument("--project-only", action="store_true", help="only engine sources and headers, no third-party libraries")
    parser.add_argument("--all-headers", action="store_true", help="with --project-only: keep third-party headers included by engine sources")
    arguments = parser.parse_args()

    buildDirectory, source = GetBuildDirectory(arguments.config, arguments.dir)
    print(f"build_analyze.py : {buildDirectory} (from {source})\n")

    if arguments.mode == "phases":
        PrintPhases(buildDirectory, arguments)
        return 0

    records = ReadNinjaLog(buildDirectory)
    if records is None:
        print("build_analyze.py : no .ninja_log, build the directory with ninja first")
        return 2

    if arguments.mode in ("times", "all"):
        PrintTimes(records, arguments)
        print()

    if arguments.mode in ("sessions", "all"):
        PrintSessions(buildDirectory, arguments)
        print()

    if arguments.mode in ("headers", "pch", "all"):
        deps = ReadNinjaDeps(buildDirectory)
        if deps is None:
            print("build_analyze.py : no .ninja_deps, build the directory with ninja first")
            return 2

        if arguments.mode in ("pch", "all"):
            PrintPch(deps, records, buildDirectory, arguments)
            print()

        if arguments.mode in ("headers", "all"):
            PrintHeaders(deps, records, buildDirectory, arguments)

    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(Main())

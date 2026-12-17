#
# Created by Monika on 17.12.2026.
#
# Counts STL usages forbidden by CLAUDE.md in the engine code (without third-party libraries and generated code)
# and compares them with stl_baseline.json: the count of a file may only decrease.
#
# Usage: python .claude/scripts/stl_audit.py [--check | --update [--force]] [--files <count>] [--name <type>]
#   no mode  -> report by module and type
#   --check  -> exit code 1 if a file has more usages than in the baseline
#   --update -> write the current counts to the baseline, refused if some count has grown; --force accepts the growth
#   --files  -> how many files with the most usages to list
#   --name   -> count only one type, e.g. vector

import argparse
import collections
import json
import os
import sys

ROOT_DIRECTORY = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BASELINE_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "stl_baseline.json")

sys.path.insert(0, os.path.join(ROOT_DIRECTORY, ".claude", "hooks"))

from check_source import CPP_EXTENSIONS, STD_PATTERN, StripCommentsAndLiterals

SOURCE_DIRECTORIES = ("inc", "src", "cxx")


def FindSourceRoots():
    engineDirectory = os.path.join(ROOT_DIRECTORY, "Engine")
    roots = [("Engine", os.path.join(engineDirectory, name)) for name in SOURCE_DIRECTORIES]

    librariesDirectory = os.path.join(engineDirectory, "libs")
    for module in sorted(os.listdir(librariesDirectory)):
        roots += [(module, os.path.join(librariesDirectory, module, name)) for name in SOURCE_DIRECTORIES]

    evoVulkanDirectory = os.path.join(librariesDirectory, "Graphics", "libs", "EvoVulkan")
    roots += [("EvoVulkan", os.path.join(evoVulkanDirectory, name)) for name in SOURCE_DIRECTORIES]

    roots.append(("Platform", os.path.join(ROOT_DIRECTORY, "Platform", "Desktop")))
    return [(module, path) for module, path in roots if os.path.isdir(path)]


def CollectUsages(onlyName):
    """Returns {relative path: (module, Counter of type names)} for files with usages."""
    usages = {}
    for module, root in FindSourceRoots():
        for directory, _, names in os.walk(root):
            for name in names:
                if not name.endswith(CPP_EXTENSIONS) or name.endswith(".generated.hpp"):
                    continue

                path = os.path.join(directory, name)
                with open(path, encoding="utf-8", errors="replace") as file:
                    code = StripCommentsAndLiterals(file.read())

                counter = collections.Counter(match.group(0)[len("std::"):] for match in STD_PATTERN.finditer(code))
                if onlyName:
                    counter = collections.Counter({onlyName: counter[onlyName]})

                if sum(counter.values()) > 0:
                    usages[os.path.relpath(path, ROOT_DIRECTORY).replace("\\", "/")] = (module, counter)
    return usages


def ReadBaseline():
    if not os.path.isfile(BASELINE_PATH):
        return {}
    with open(BASELINE_PATH, encoding="utf-8") as file:
        return json.load(file)


def WriteBaseline(counts):
    with open(BASELINE_PATH, "w", encoding="utf-8", newline="\n") as file:
        json.dump(counts, file, indent=2, sort_keys=True)
        file.write("\n")


def PrintReport(usages, filesCount):
    modules = collections.defaultdict(lambda: [0, 0])
    types = collections.Counter()
    for module, counter in usages.values():
        modules[module][0] += sum(counter.values())
        modules[module][1] += 1
        types.update(counter)

    print(f"stl_audit.py : {sum(types.values())} usages in {len(usages)} files")
    for module, (count, files) in sorted(modules.items(), key=lambda item: -item[1][0]):
        print(f"  {module:<14}{count:>5} in {files} files")

    print("\n" + ", ".join(f"{name} {count}" for name, count in types.most_common() if count > 0))

    if filesCount > 0:
        print()
        for path, (_, counter) in sorted(usages.items(), key=lambda item: (-sum(item[1][1].values()), item[0]))[:filesCount]:
            print(f"  {sum(counter.values()):>4} {path}")


def PrintGrowth(counts, baseline):
    grown = [(path, baseline.get(path, 0), count) for path, count in sorted(counts.items()) if count > baseline.get(path, 0)]
    for path, before, after in grown:
        print(f"stl_audit.py : {path} : {before} -> {after}")
    return bool(grown)


def Main():
    parser = argparse.ArgumentParser(description="Count forbidden STL usages in the engine code.")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="fail if a file has more usages than in the baseline")
    mode.add_argument("--update", action="store_true", help="write the current counts to the baseline")
    parser.add_argument("--force", action="store_true", help="with --update: accept grown counts")
    parser.add_argument("--files", type=int, default=15, help="how many files with the most usages to list")
    parser.add_argument("--name", help="count only this type")
    arguments = parser.parse_args()

    if arguments.name and (arguments.check or arguments.update):
        parser.error("--name is only for the report")

    usages = CollectUsages(arguments.name)
    if not arguments.check and not arguments.update:
        PrintReport(usages, arguments.files)
        return 0

    counts = {path: sum(counter.values()) for path, (_, counter) in usages.items()}
    baseline = ReadBaseline()
    hasGrowth = bool(baseline) and PrintGrowth(counts, baseline)
    print(f"stl_audit.py : {sum(counts.values())} usages, {sum(baseline.values())} in the baseline")

    if arguments.check:
        return 1 if hasGrowth else 0

    if hasGrowth and not arguments.force:
        print("stl_audit.py : the baseline is not updated, use --force to accept the growth")
        return 1

    WriteBaseline(counts)
    return 0


if __name__ == "__main__":
    sys.exit(Main())

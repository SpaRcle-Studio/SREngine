"""Runs SREngine scenario tests (srengine_automation.scenario) and writes report.json and junit.xml.

    python CI/Automation/run_scenarios.py <files or directories> [--filter text] [--tag name] [--list]
        [--project path/.srproject] [--build debug|release|release-monolithic | --exe path]
        [--layout offscreen|grid|headless] [--output directory]

Scenario files: *_scenarios.py and scenarios_*.py in the given directories (or files given directly).
Exit code: 0 - all passed, 1 - failures, 2 - nothing to run."""

import argparse
import datetime
import importlib.util
import json
import os
import sys
import xml.etree.ElementTree as ElementTree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from srengine_automation import SCENARIOS  # noqa: E402
from srengine_automation.scenario import RunScenario  # noqa: E402


def FindScenarioFiles(paths):
    files = []
    for path in paths:
        if os.path.isfile(path):
            files.append(os.path.abspath(path))
            continue
        for root, _, names in os.walk(path):
            for name in sorted(names):
                if name.endswith(".py") and (name.endswith("_scenarios.py") or name.startswith("scenarios_")):
                    files.append(os.path.abspath(os.path.join(root, name)))
    return files


def LoadScenarios(files):
    for index, path in enumerate(files):
        sys.path.insert(0, os.path.dirname(path))
        spec = importlib.util.spec_from_file_location(f"srengine_scenarios_{index}", path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
    return list(SCENARIOS)


def WriteJunit(results, path, duration):
    failures = sum(1 for result in results if result["status"] != "passed")
    suite = ElementTree.Element("testsuite", name="SREngine scenarios", tests=str(len(results)),
                                failures=str(failures), errors="0", time=f"{duration:.2f}")
    for result in results:
        case = ElementTree.SubElement(suite, "testcase", name=result["name"],
                                      classname=os.path.splitext(os.path.basename(result["file"] or "scenarios"))[0],
                                      time=f"{result['duration']:.2f}")
        if result["status"] != "passed":
            failure = ElementTree.SubElement(case, "failure", message=result["message"].splitlines()[0] if result["message"] else "failed")
            failure.text = (result["message"] or "") + ("\n\n" + result["traceback"] if result["traceback"] else "")
        output = ElementTree.SubElement(case, "system-out")
        output.text = "\n".join(f"[{step['time']:8.2f}] {step['text']}" for step in result["steps"])
    ElementTree.ElementTree(suite).write(path, encoding="utf-8", xml_declaration=True)


def Main():
    parser = argparse.ArgumentParser(description="Run SREngine scenario tests")
    parser.add_argument("paths", nargs="*", default=["."], help="scenario files or directories")
    parser.add_argument("--filter", default="", help="run scenarios whose name contains this text")
    parser.add_argument("--tag", action="append", default=[], help="run scenarios with this tag (repeatable)")
    parser.add_argument("--list", action="store_true", help="list scenarios and exit")
    parser.add_argument("--project", default=None, help="default .srproject for scenarios without one")
    parser.add_argument("--build", choices=["debug", "release", "release-monolithic"], default=None)
    parser.add_argument("--exe", default=None, help="engine executable instead of the newest built one")
    parser.add_argument("--layout", choices=["offscreen", "grid", "headless"], default="offscreen",
                        help="windows outside the screen (default), tiled on the screen, or without rendering")
    parser.add_argument("--output", default=None, help="results directory, default ScenarioResults/<time> in the current directory")
    arguments = parser.parse_args()

    scenarios = LoadScenarios(FindScenarioFiles(arguments.paths))
    selected = [entry for entry in scenarios
                if arguments.filter.lower() in entry["name"].lower()
                and (not arguments.tag or set(arguments.tag) & set(entry["tags"]))]

    if arguments.list:
        for entry in selected:
            print(f"{entry['name']:40} tags={','.join(entry['tags']) or '-'} timeout={entry['timeout']:.0f}s  {entry['file']}")
        return 0

    if not selected:
        print("run_scenarios.py : no scenarios to run")
        return 2

    output = os.path.abspath(arguments.output or os.path.join("ScenarioResults", datetime.datetime.now().strftime("%Y-%m-%d_%H-%M-%S")))
    os.makedirs(output, exist_ok=True)

    results = []
    started = datetime.datetime.now()
    for entry in selected:
        print(f"run_scenarios.py : {entry['name']} ...", flush=True)
        result = RunScenario(entry, output, project=arguments.project, executable=arguments.exe,
                             build=arguments.build, layout=arguments.layout)
        results.append(result)
        print(f"run_scenarios.py : {entry['name']} - {result['status'].upper()} in {result['duration']:.1f} s"
              + (f"\n    {result['message']}" if result["message"] else ""), flush=True)

    duration = (datetime.datetime.now() - started).total_seconds()
    passed = sum(1 for result in results if result["status"] == "passed")

    with open(os.path.join(output, "report.json"), "w", encoding="utf-8") as file:
        json.dump({"started": started.isoformat(timespec="seconds"), "duration": round(duration, 2),
                   "passed": passed, "failed": len(results) - passed, "scenarios": results}, file, ensure_ascii=False, indent=1)
    WriteJunit(results, os.path.join(output, "junit.xml"), duration)

    print(f"run_scenarios.py : {passed}/{len(results)} passed in {duration:.0f} s, results in {output}")
    return 0 if passed == len(results) else 1


if __name__ == "__main__":
    sys.exit(Main())

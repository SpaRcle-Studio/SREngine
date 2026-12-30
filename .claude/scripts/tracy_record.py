#
# Created by Monika on 15.12.2026.
#
# Records a Tracy capture of a repeatable route: launches the engine through Automation (CI/Automation), waits until the
# game is ready, starts tracy-capture and drives the player with virtual input. The same route before and after a change
# gives captures that tracy_analyze.py --compare can compare.
#
# Usage: python .claude/scripts/tracy_record.py <name> [--project <.srproject>] [--scene <scene>] [--command "host 27658"]
#                                               [--ready-flag player.spawned] [--settle N] [--route "<steps>"]
#                                               [--config auto|debug|release|release-monolithic] [--dir <build dir>]
#                                               [--size WxH] [--show] [--out <dir>] [--startup S]
#   <name>    the capture is <out>/<name>.tracy, next to it <name>.png (last frame) and the engine log
#   --route   steps separated by ";":
#               wait S           idle S seconds
#               turn DX FRAMES   drag the mouse horizontally by DX over FRAMES frames
#               look DY FRAMES   the same vertically
#               hold KEY         press a key and keep it
#               release          release all keys
#               key KEY S        press a key for S seconds
#               console LINE     game console command
#               python FILE      run a Python file with `engine` (srengine_automation Engine) in scope: objects, components, method calls
#   --startup record from the launch of the engine for S seconds plus the route: loading of resources and scenes
#   --render-settings  JSON of graphics settings (render.settings.set), e.g. '{"antiAliasing": "TAA"}'
#   --show    put the window on the screen (by default it is left of all monitors)

import argparse
import ctypes
import glob
import json
import math
import os
import subprocess
import sys
import tempfile
import time

from build_config import ROOT_DIRECTORY, GetBuildDirectory

sys.path.insert(0, os.path.join(ROOT_DIRECTORY, "CI", "Automation"))

from srengine_automation.engine import Engine

CAPTURE_TOOL = os.path.join(ROOT_DIRECTORY, "Resources", "Engine", "Utilities", "tracy", "tracy-capture.exe")
DEFAULT_OUTPUT = os.path.join(tempfile.gettempdir(), "srengine-tracy", "captures")

# The client takes the port from TRACY_PORT; the default 8086 may belong to an engine or profiler of the user
CAPTURE_PORT = 8199
CONNECT_TIMEOUT = 30.0
SAVE_TIMEOUT = 300.0
ASSUMED_FPS = 60.0

# Standing frames give the cost of updates, turns and running - of command buffer rebuilds (frustum culling)
DEFAULT_ROUTE = "wait 3; turn 4000 360; hold W; wait 3; turn -2500 240; wait 3; release; look 200 60; wait 1"

SM_XVIRTUALSCREEN = 76


def Log(message):
    print(f"tracy_record.py : {message}", flush=True)


def ParseRoute(text):
    steps = []
    for part in text.split(";"):
        words = part.split()
        if not words:
            continue

        name, values = words[0].lower(), words[1:]
        expected = {"wait": 1, "turn": 2, "look": 2, "hold": 1, "release": 0, "key": 2}
        if name in ("console", "python"):
            steps.append((name, [part.strip()[len(name):].strip()]))
        elif name in expected and len(values) == expected[name]:
            steps.append((name, values))
        else:
            raise SystemExit(f"tracy_record.py : bad route step '{part.strip()}'")
    return steps


def EstimateDuration(steps):
    duration = 0.0
    for name, values in steps:
        if name == "wait":
            duration += float(values[0])
        elif name in ("turn", "look"):
            duration += int(values[1]) / ASSUMED_FPS
        elif name == "key":
            duration += float(values[1])
    return duration


def RunRoute(engine, steps):
    for name, values in steps:
        if name == "wait":
            engine.WaitSeconds(float(values[0]))
        elif name == "turn":
            engine.Drag(float(values[0]), 0.0, frames=int(values[1]))
        elif name == "look":
            engine.Drag(0.0, float(values[0]), frames=int(values[1]))
        elif name == "hold":
            engine.Key(values[0], "down")
        elif name == "release":
            engine.ReleaseInput()
        elif name == "key":
            engine.Key(values[0], seconds=float(values[1]))
        elif name == "console":
            engine.Console(values[0])
        elif name == "python":
            with open(values[0], encoding="utf-8") as file:
                exec(compile(file.read(), values[0], "exec"), {"engine": engine})


def FindBuildExecutable(config, directory):
    buildDirectory, source = GetBuildDirectory(config, directory)
    executables = [path for path in glob.glob(os.path.join(buildDirectory, "Bin", "SREngine*.exe")) if "packed" not in path]
    if not executables:
        raise SystemExit(f"tracy_record.py : no SREngine executable in {buildDirectory}, build the engine first")
    return max(executables, key=os.path.getmtime), source


def WindowRect(size, show):
    width, height = (int(value) for value in size.lower().split("x"))
    if show or os.name != "nt":
        return 60, 60, width, height
    return ctypes.windll.user32.GetSystemMetrics(SM_XVIRTUALSCREEN) - width - 100, 100, width, height


def IsConnected(pid):
    output = subprocess.run(["netstat", "-ano", "-p", "TCP"], capture_output=True).stdout.decode("ascii", errors="replace")
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 5 and fields[2].endswith(f":{CAPTURE_PORT}") and fields[4] == str(pid):
            return fields[3] == "ESTABLISHED"
    return False


def StartCapture(path, seconds, logPath, isEngineRunning=True):
    with open(logPath, "wb") as output:
        process = subprocess.Popen([CAPTURE_TOOL, "-o", path, "-f", "-a", "127.0.0.1", "-p", str(CAPTURE_PORT), "-s", str(seconds)],
                                   stdout=output, stderr=output)

    # Without a client the tool repeats the connection by itself
    if not isEngineRunning:
        return process

    # The output of tracy-capture redirected to a file is buffered until it exits, so it cannot tell about the connection
    deadline = time.monotonic() + CONNECT_TIMEOUT
    while time.monotonic() < deadline and process.poll() is None:
        if IsConnected(process.pid):
            return process
        time.sleep(0.05)

    if process.poll() is None:
        process.kill()
    raise RuntimeError(f"tracy-capture did not connect, see {logPath}")


def Main():
    parser = argparse.ArgumentParser(description="Records a Tracy capture of a repeatable route")
    parser.add_argument("name")
    parser.add_argument("--project")
    parser.add_argument("--scene")
    parser.add_argument("--command", action="append", default=[])
    parser.add_argument("--ready-flag")
    parser.add_argument("--settle", type=float, default=15.0)
    parser.add_argument("--route", default=DEFAULT_ROUTE)
    parser.add_argument("--config", default="auto", choices=("auto", "debug", "release", "release-monolithic"))
    parser.add_argument("--dir")
    parser.add_argument("--size", default="1280x720")
    parser.add_argument("--show", action="store_true")
    parser.add_argument("--out", default=DEFAULT_OUTPUT)
    parser.add_argument("--startup", type=int, default=0)
    parser.add_argument("--render-settings", help="JSON of ActiveGraphicsSettings fields, applied before settling, reverted on exit")
    arguments = parser.parse_args()
    renderSettings = json.loads(arguments.render_settings) if arguments.render_settings else None

    steps = ParseRoute(arguments.route)
    seconds = arguments.startup + math.ceil(EstimateDuration(steps)) + 1
    executable, source = FindBuildExecutable(arguments.config, arguments.dir)

    outputDirectory = os.path.abspath(arguments.out)
    logDirectory = os.path.join(outputDirectory, arguments.name + "_logs")
    os.makedirs(logDirectory, exist_ok=True)
    capturePath = os.path.join(outputDirectory, arguments.name + ".tracy")
    if os.path.exists(capturePath):
        os.remove(capturePath)

    Log(f"{executable} ({source})")
    Log(f"route {seconds} s: {arguments.route}")

    os.environ["TRACY_PORT"] = str(CAPTURE_PORT)

    captureLogPath = os.path.join(logDirectory, "tracy-capture.txt")
    capture = StartCapture(capturePath, seconds, captureLogPath, isEngineRunning=False) if arguments.startup > 0 else None
    engine = Engine.Launch(project=arguments.project, scene=arguments.scene, windowRect=WindowRect(arguments.size, arguments.show),
                           commands=arguments.command, executable=executable, logDirectory=logDirectory, output=subprocess.DEVNULL)
    try:
        if arguments.ready_flag:
            engine.WaitFlag(arguments.ready_flag, timeout=180.0)
        if renderSettings:
            engine.SetGraphicsSettings(**renderSettings)
        engine.WaitSeconds(arguments.settle)
        engine.WaitIdle(timeout=120.0)

        if capture is None:
            capture = StartCapture(capturePath, seconds, captureLogPath)
        started = time.monotonic()
        RunRoute(engine, steps)
        routeDuration = time.monotonic() - started
        isCovered = capture.poll() is None
        capture.wait(SAVE_TIMEOUT)

        engine.ReleaseInput()
        engine.Screenshot(os.path.join(outputDirectory, arguments.name + ".png"), waitIdle=False)
        engine.ExpectNoErrors()
    finally:
        if capture is not None and capture.poll() is None:
            capture.kill()
        engine.Stop()

    if not os.path.isfile(capturePath):
        Log(f"capture was not saved, see {logDirectory}")
        return 1

    if not isCovered:
        Log(f"WARNING: the route took {routeDuration:.1f} s, the capture ended before it ({seconds} s)")
    Log(f"route took {routeDuration:.1f} s, {os.path.getsize(capturePath) / 1048576.0:.1f} MB: {capturePath}")
    return 0


if __name__ == "__main__":
    sys.exit(Main())

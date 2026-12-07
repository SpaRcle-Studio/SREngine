"""Scenario tests: functions decorated with @scenario get a Session that launches engines, waits and checks.

    from srengine_automation import scenario

    @scenario(timeout=300, tags=["network"])
    def HarvestIsShared(session):
        host = session.Launch("host", commands=["host 27015"])
        client = session.Launch("client", commands=["connect 127.0.0.1 27015"])
        session.Step("both players spawn")
        host.WaitFlag("player.spawned", timeout=120)
        client.WaitFlag("player.spawned", timeout=120)
        session.Eventually(lambda: Checksum(host) == Checksum(client), timeout=20, message="objects differ")

The session closes all engines at the end and fails the scenario if any of them logged errors or asserts
(session.allowErrors = True to skip that). On failure every running engine is captured to the artifacts."""

import os
import re
import threading
import time
import traceback

from .client import AutomationError
from .engine import Engine

SCENARIOS = []


class ScenarioFailure(AssertionError):
    pass


def scenario(name=None, timeout=300.0, tags=(), project=None, scene=None):
    """Registers a scenario. project/scene are defaults of session.Launch for this scenario"""
    def Register(function):
        SCENARIOS.append({
            "name": name or function.__name__,
            "function": function,
            "timeout": timeout,
            "tags": list(tags),
            "project": project,
            "scene": scene,
            "module": function.__module__,
            "file": getattr(function, "__code__", None) and function.__code__.co_filename,
        })
        return function
    return Register


class Session:
    WINDOW_SIZE = (960, 540)

    def __init__(self, name, artifacts, project=None, scene=None, executable=None, build=None, layout="offscreen"):
        self.name = name
        self.artifacts = artifacts
        self.project = project
        self.scene = scene
        self.executable = executable
        self.build = build
        self.layout = layout
        self.allowErrors = False
        self.engines = {}
        self.steps = []
        self.isClosed = False
        self._outputs = []
        self._startTime = time.monotonic()
        os.makedirs(artifacts, exist_ok=True)

    @staticmethod
    def _VirtualScreenLeft():
        """Left edge of all monitors: offscreen windows go left of it, not onto a monitor placed on the left"""
        if os.name == "nt":
            import ctypes
            smXVirtualScreen = 76
            return ctypes.windll.user32.GetSystemMetrics(smXVirtualScreen)
        return 0

    def _WindowRect(self, index):
        width, height = self.WINDOW_SIZE
        if self.layout == "grid":
            columns = 2
            return (40 + (index % columns) * (width + 20), 40 + (index // columns) * (height + 40), width, height)
        return (self._VirtualScreenLeft() - (index + 1) * (width + 100), 100, width, height)

    def Launch(self, name, project=None, scene=None, commands=None, arguments=None, headless=None, startTimeout=180.0):
        """Starts an engine named name; its log goes to the scenario artifacts (<artifacts>/<name>)"""
        if self.isClosed:
            raise ScenarioFailure("the scenario is already finished (timeout)")
        if name in self.engines:
            raise ScenarioFailure(f"engine '{name}' is already launched")

        headless = self.layout == "headless" if headless is None else headless
        logDirectory = os.path.join(self.artifacts, name)
        os.makedirs(logDirectory, exist_ok=True)

        self.Step(f"launch {name}")
        output = open(os.path.join(logDirectory, "console.txt"), "wb")
        self._outputs.append(output)
        engine = Engine.Launch(project=project or self.project, scene=scene or self.scene, headless=headless,
                               windowRect=None if headless else self._WindowRect(len(self.engines)),
                               commands=commands, arguments=arguments, executable=self.executable, build=self.build,
                               logDirectory=logDirectory, startTimeout=startTimeout, output=output)
        self.engines[name] = engine
        return engine

    def Step(self, text):
        """Named step: goes to the report and as a mark to the logs of all engines"""
        elapsed = time.monotonic() - self._startTime
        self.steps.append({"time": round(elapsed, 2), "text": text})
        for engine in self.engines.values():
            try:
                if engine.IsRunning():
                    engine.Mark(f"scenario step: {text}")
            except AutomationError:
                pass

    def Expect(self, condition, message):
        if not condition:
            raise ScenarioFailure(message)

    def Eventually(self, function, timeout=30.0, interval=0.25, message="condition was not met"):
        """Calls function until it returns a truthy value (returned) or the timeout passes"""
        deadline = time.monotonic() + timeout
        last = None
        while True:
            last = function()
            if last:
                return last
            if time.monotonic() >= deadline:
                raise ScenarioFailure(f"{message} in {timeout:.0f} s (last value: {last!r})")
            time.sleep(interval)

    def Screenshot(self, engineName, label):
        """PNG of an engine into the artifacts; returns the path"""
        path = os.path.join(self.artifacts, f"{engineName}_{label}.png")
        self.engines[engineName].Screenshot(path)
        return path

    def CaptureAll(self, label):
        """Screenshots of all running engines with rendering, errors are ignored (used on failure)"""
        paths = []
        for name, engine in self.engines.items():
            try:
                if engine.IsRunning() and not engine.instance.get("headless"):
                    paths.append(self.Screenshot(name, label))
            except (AutomationError, OSError):
                pass
        return paths

    def Close(self):
        """Checks errors and stops all engines; returns the list of error descriptions"""
        self.isClosed = True
        engines = dict(self.engines)
        problems = []
        for name, engine in engines.items():
            if not self.allowErrors and engine.IsRunning():
                try:
                    engine.ExpectNoErrors()
                except AutomationError as error:
                    problems.append(f"{name}: {error.message}")

        for name, engine in engines.items():
            try:
                code = engine.Stop(30.0)
                if code not in (0, None):
                    problems.append(f"{name}: exited with code {code}")
            except Exception as error:
                engine.Kill()
                problems.append(f"{name}: failed to stop ({error})")

        for output in self._outputs:
            output.close()
        self._outputs.clear()

        return problems

    def KillAll(self):
        self.isClosed = True
        for engine in list(self.engines.values()):
            engine.Kill()


def Slug(text):
    return re.sub(r"[^A-Za-z0-9_.-]+", "_", text).strip("_") or "scenario"


def CollectArtifacts(directory):
    files = []
    for root, _, names in os.walk(directory):
        for name in names:
            files.append(os.path.relpath(os.path.join(root, name), directory))
    return sorted(files)


def RunScenario(entry, artifactsRoot, project=None, executable=None, build=None, layout="offscreen"):
    """Runs one scenario with its timeout; returns the result dictionary"""

    artifacts = os.path.join(artifactsRoot, Slug(entry["name"]))
    session = Session(entry["name"], artifacts, project=entry["project"] or project, scene=entry["scene"],
                      executable=executable, build=build, layout=layout)

    outcome = {"error": None, "traceback": None}

    def Body():
        try:
            entry["function"](session)
        except BaseException as error:
            outcome["error"] = error
            outcome["traceback"] = traceback.format_exc()

    started = time.monotonic()
    thread = threading.Thread(target=Body, name=f"scenario {entry['name']}", daemon=True)
    thread.start()
    thread.join(entry["timeout"])

    status = "passed"
    message = ""

    if thread.is_alive():
        status = "failed"
        message = f"timed out after {entry['timeout']:.0f} s (last step: {session.steps[-1]['text'] if session.steps else '-'})"
        session.CaptureAll("timeout")
        session.KillAll()
        thread.join(30.0)
    elif outcome["error"] is not None:
        status = "failed"
        message = f"{type(outcome['error']).__name__}: {outcome['error']}"
        session.CaptureAll("failure")

    problems = session.Close()
    if problems and status == "passed":
        status = "failed"
        message = "; ".join(problems)
    elif problems:
        message += "\n" + "; ".join(problems)

    return {
        "name": entry["name"],
        "file": entry["file"],
        "tags": entry["tags"],
        "status": status,
        "message": message,
        "traceback": outcome["traceback"],
        "duration": round(time.monotonic() - started, 2),
        "steps": session.steps,
        "artifacts": os.path.relpath(artifacts, artifactsRoot),
        "files": CollectArtifacts(artifacts),
    }

import glob
import os
import subprocess
import time
import uuid

from .client import AutomationError, Client
from .discovery import FindInstance, GetDiscoveryDirectory, ReadDiscoveryFile

ENGINE_DIRECTORY = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
BUILD_DIRECTORIES = {
    "debug": "cmake-build-debug-visual-studio",
    "release": "cmake-build-release-visual-studio",
    "release-monolithic": "cmake-build-release-monolithic",
}


def FindExecutable(build=None, engineDirectory=ENGINE_DIRECTORY):
    """SREngine executable: $SRENGINE_EXE, otherwise the newest SREngine*.exe of the build (all builds if None)"""
    if os.environ.get("SRENGINE_EXE"):
        return os.environ["SRENGINE_EXE"]

    directories = [BUILD_DIRECTORIES[build]] if build else list(BUILD_DIRECTORIES.values())
    executables = []
    for directory in directories:
        executables += glob.glob(os.path.join(engineDirectory, directory, "Bin", "SREngine*.exe"))

    if not executables:
        raise FileNotFoundError(f"no SREngine executable in {engineDirectory} ({build or 'any build'}), build the engine first")

    return max(executables, key=os.path.getmtime)


class Engine:
    """Engine process (launched or attached) with an Automation connection.
    Calls are synchronous; the engine executes them on its own thread between frames.
    Stop quits only an engine this object launched: an attached one (for example the user's editor) is just disconnected."""

    NO_ERRORS = {"errors": 0, "asserts": 0, "scriptErrors": 0, "last": 0}

    def __init__(self, client, instance, process=None):
        self.client = client
        self.instance = instance
        self.process = process
        self.pid = instance.get("pid")
        self._startStats = None
        self._discoveryFile = None

    @staticmethod
    def Launch(project=None, scene=None, headless=False, windowRect=None, commands=None, arguments=None,
               executable=None, build=None, logDirectory=None, startTimeout=120.0, output=None, systemInput=False, sound=False):
        """Starts the engine with --automation-port 0 and connects once it writes its discovery file.
        commands - launch commands of the game ("host 27015"), arguments - other engine arguments,
        output - where the engine console goes (subprocess.DEVNULL to drop it; the log file is written anyway).
        Without systemInput the window does not take focus and ignores the user's keyboard and mouse
        (--no-system-input): only virtual input drives it. Without sound the output is silent (--mute), Sounds still lists
        what plays. ExpectNoErrors then counts errors from the process start"""
        executable = executable or FindExecutable(build)
        os.makedirs(GetDiscoveryDirectory(), exist_ok=True)
        discoveryFile = os.path.join(GetDiscoveryDirectory(), f"launch-{uuid.uuid4().hex}.json")

        command = [executable]
        if project:
            command.append(os.path.abspath(project))
        command += ["--automation-port", "0", "--automation-file", discoveryFile]
        if scene:
            command += ["--run-scene", scene]
        if headless:
            command.append("--headless")
        if not systemInput:
            command.append("--no-system-input")
        if not sound:
            command.append("--mute")
        if windowRect:
            command += ["--window-rect", ",".join(str(int(value)) for value in windowRect)]
        if logDirectory:
            command += ["--log-dir", logDirectory]
        command += list(arguments or [])
        for line in commands or []:
            command += ["+" + line.split()[0]] + line.split()[1:]

        process = subprocess.Popen(command, cwd=os.path.dirname(executable), stdout=output, stderr=output)

        try:
            deadline = time.monotonic() + startTimeout
            instance = None
            while time.monotonic() < deadline:
                if process.poll() is not None:
                    raise AutomationError(-1, f"engine exited with code {process.returncode} before automation started")

                instance = ReadDiscoveryFile(discoveryFile)
                if instance:
                    break
                time.sleep(0.2)

            if not instance:
                raise AutomationError(-1, f"engine did not start automation in {startTimeout:.0f} s")

            engine = Engine(Client(instance["port"], instance["token"]), instance, process)
        except BaseException:
            if process.poll() is None:
                process.kill()
                process.wait(10.0)
            Engine._RemoveFile(discoveryFile)
            raise

        engine._startStats = dict(Engine.NO_ERRORS)
        engine._discoveryFile = discoveryFile
        return engine

    @staticmethod
    def _RemoveFile(path):
        """The engine removes its discovery file on exit, but not after a crash"""
        try:
            if path and os.path.exists(path):
                os.remove(path)
        except OSError:
            pass

    @staticmethod
    def Attach(pid=None, mode=None):
        """Connects to a running engine started with --automation-port (by pid, or the newest one)"""
        instance = FindInstance(pid, mode)
        if not instance:
            raise AutomationError(-1, "no running engine with automation" + (f" (pid {pid})" if pid else ""))

        engine = Engine(Client(instance["port"], instance["token"]), instance)
        engine._startStats = engine.Stats()
        return engine

    def __enter__(self):
        return self

    def __exit__(self, excType, excValue, traceback):
        self.Stop()
        return False

    def Call(self, method, params=None, timeout=None):
        return self.client.Call(method, params, timeout)

    def Describe(self):
        return self.Call("rpc.describe")["commands"]

    def Info(self):
        return self.Call("engine.info")

    def Console(self, line, timeout=10.0):
        """Output of a game console command (the game must answer console requests)"""
        return self.Call("console.execute", {"line": line, "timeout": timeout})["output"]

    def Subscribe(self, log="none", script=False):
        self.Call("events.subscribe", {"log": log, "script": script})

    def WaitFrames(self, count=1, timeout=None):
        """timeout - seconds, by default the engine's 30 + count / 10"""
        params = {"count": count}
        if timeout is not None:
            params["timeout"] = timeout
        self.Call("wait.frames", params)

    def WaitSeconds(self, seconds):
        self.Call("wait.seconds", {"seconds": seconds})

    def WaitFlag(self, name, value=True, timeout=30.0):
        self.Call("wait.flag", {"name": name, "value": value, "timeout": timeout})

    def WaitLog(self, contains, since=0, level="all", timeout=30.0):
        return self.Call("wait.log", {"contains": contains, "since": since, "level": level, "timeout": timeout})

    def Flags(self):
        return self.Call("flags.list")["flags"]

    def Mark(self, text):
        """Writes a line to the log; returns the sequence for ReadLog/WaitLog after it"""
        return self.Call("log.mark", {"text": text})["since"]

    def ReadLog(self, since=0, level="all", contains="", limit=200):
        return self.Call("log.read", {"since": since, "level": level, "contains": contains, "limit": limit})

    def Stats(self):
        return self.Call("log.stats")

    def ExpectNoErrors(self, since=None):
        """Raises if errors, asserts or script errors appeared since the given log.stats result; by default since
        the process start for a launched engine and since the connection for an attached one"""
        start = since or self._startStats or Engine.NO_ERRORS
        stats = self.Stats()
        counters = ("errors", "asserts", "scriptErrors")
        if any(stats.get(name, 0) > start.get(name, 0) for name in counters):
            lines = self.ReadLog(since=start.get("last", 0), level="errors", limit=20)["lines"]
            text = "\n".join(f"  [{line['level']}] {line['text'].strip()}" for line in lines) or "  (see the engine log file)"
            summary = ", ".join(f"{stats.get(name, 0) - start.get(name, 0)} {name}" for name in counters)
            raise AutomationError(-1, f"{summary}:\n{text}")
        return stats

    @staticmethod
    def _Target(target, component=None):
        """target: scene object id (str from scene.find/scene.tree, or int) or path "Root/Child" (str)"""
        if isinstance(target, int) or (isinstance(target, str) and target.isdigit()):
            params = {"id": str(target)}
        else:
            params = {"path": target}
        if component:
            params["component"] = component
        return params

    def Tree(self, target=None, depth=2, components=True):
        params = self._Target(target) if target is not None else {}
        params.update({"depth": depth, "components": components})
        return self.Call("scene.tree", params)["objects"]

    def Find(self, name=None, component=None, limit=50):
        params = {"limit": limit}
        if name:
            params["name"] = name
        if component:
            params["component"] = component
        return self.Call("scene.find", params)["objects"]

    def Object(self, target):
        return self.Call("object.get", self._Target(target))

    def Properties(self, target, component=None):
        return self.Call("property.list", self._Target(target, component))["properties"]

    def GetProperty(self, target, name, component=None):
        params = self._Target(target, component)
        params["property"] = name
        return self.Call("property.get", params)["value"]

    def SetProperty(self, target, name, value, component=None):
        params = self._Target(target, component)
        params.update({"property": name, "value": value})
        self.Call("property.set", params)

    def CreateObject(self, name="GameObject", parent=None, position=None, rotation=None, scale=None, components=None):
        """position, rotation (euler degrees), scale - [x, y, z] local to parent (path); returns {id, path}"""
        params = {"name": name}
        if parent:
            params["parent"] = parent
        if position is not None:
            params["position"] = list(position)
        if rotation is not None:
            params["rotation"] = list(rotation)
        if scale is not None:
            params["scale"] = list(scale)
        if components:
            params["components"] = list(components)
        return self.Call("object.create", params)

    def DestroyObject(self, target):
        self.Call("object.destroy", self._Target(target))

    def AddComponent(self, target, component):
        self.Call("component.add", self._Target(target, component))

    def RemoveComponent(self, target, component):
        self.Call("component.remove", self._Target(target, component))

    def Invoke(self, target, method, args=None, component=None):
        params = self._Target(target, component)
        params.update({"method": method, "args": list(args or [])})
        return self.Call("method.invoke", params)

    def Key(self, key, action="press", frames=None, seconds=None):
        """Virtual key, works without window focus; press waits until the key is released"""
        params = {"key": key, "action": action}
        if frames is not None:
            params["frames"] = frames
        if seconds is not None:
            params["seconds"] = seconds
        self.Call("input.key", params)

    def Mouse(self, button="left", action="press", frames=None, seconds=None):
        params = {"button": button, "action": action}
        if frames is not None:
            params["frames"] = frames
        if seconds is not None:
            params["seconds"] = seconds
        self.Call("input.mouse", params)

    def Drag(self, dx, dy, frames=1):
        self.Call("input.drag", {"dx": dx, "dy": dy, "frames": frames})

    def Scroll(self, dy, dx=0.0):
        self.Call("input.scroll", {"dx": dx, "dy": dy})

    def Text(self, text):
        self.Call("input.text", {"text": text})

    def ReleaseInput(self):
        self.Call("input.release")

    def Sounds(self, minAudible=0.0):
        """Sounds that play now: sound, object, state, gain, audible (gain with the distance), time, duration, loop"""
        return self.Call("audio.sources", {"minAudible": minAudible})["sounds"]

    def Mute(self, muted=True):
        self.Call("audio.mute", {"muted": muted})

    def GraphicsSettings(self):
        """ActiveGraphicsSettings as plain JSON (fields as in the settings window)"""
        return self.Call("render.settings")["value"]

    def SetGraphicsSettings(self, **values):
        """Changes only the given fields, e.g. SetGraphicsSettings(motionVectors=True); not saved, reverted on disconnect"""
        return self.Call("render.settings.set", {"value": values})["value"]

    def ShaderMacros(self):
        return {macro["name"]: macro["value"] for macro in self.Call("render.macros")["macros"]}

    def SetShaderMacro(self, name, enabled=True):
        """Debug views of the editor Options menu (SR_DEBUG_MOTION_VECTORS...); shaders reload, reverted on disconnect"""
        self.Call("render.macro", {"name": name, "enabled": enabled})

    def EditorState(self):
        return self.Call("editor.state")

    def EditorPlay(self, gameMode=False):
        self.Call("editor.play", {"gameMode": gameMode})

    def EditorStop(self):
        self.Call("editor.stop")

    def EditorOpen(self, path, save=True):
        """save - save the edited scene first, as Play does"""
        self.Call("editor.open", {"path": path, "save": save})

    def Pause(self):
        self.Call("time.pause")

    def Resume(self):
        self.Call("time.resume")

    def Step(self, steps=1, timeout=None):
        """Pauses and runs exactly this many fixed simulation steps; fails if the scene does not simulate"""
        params = {"steps": steps}
        if timeout is not None:
            params["timeout"] = timeout
        return self.Call("time.step", params)

    def SetTimeScale(self, value):
        self.Call("time.timescale", {"value": value})

    def Screenshot(self, path, waitIdle=True, timeout=30.0):
        """First waits until asynchronous loading (textures, fonts) is idle; result "idle": false - it did not finish"""
        return self.Call("capture.screenshot", {"path": os.path.abspath(path), "waitIdle": waitIdle, "timeout": timeout})

    def WaitIdle(self, frames=5, timeout=30.0):
        """No asynchronous loading tasks for the given number of frames"""
        self.Call("wait.idle", {"frames": frames, "timeout": timeout})

    def IsRunning(self):
        if self.process is not None:
            return self.process.poll() is None
        return not self.client.IsClosed()

    def Detach(self):
        """Closes the connection and leaves the engine running; changes of this connection (held keys, pause,
        speed) are reverted by the engine"""
        self.client.Close()

    def Stop(self, timeout=30.0):
        """A launched engine is asked to quit (killed if it does not exit); an attached one is only detached"""
        if self.process is None:
            self.Detach()
            return None

        if self.IsRunning():
            try:
                self.Call("engine.quit", timeout=5.0)
            except Exception:
                pass

        self.client.Close()

        try:
            return self.process.wait(timeout)
        except subprocess.TimeoutExpired:
            self.process.kill()
            return self.process.wait(10.0)
        finally:
            Engine._RemoveFile(self._discoveryFile)

    def Kill(self):
        """Kills a launched engine; an attached one is only detached"""
        self.client.Close()
        if self.process is not None and self.process.poll() is None:
            self.process.kill()
            self.process.wait(10.0)
        Engine._RemoveFile(self._discoveryFile)

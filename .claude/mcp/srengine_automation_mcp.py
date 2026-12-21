"""MCP server (stdio) for SREngine Automation: launches or attaches to engines and calls their commands.
Instances are named ("main", "host", "client1"...); every tool takes the name, "main" by default.
Standard library only; the client package is CI/Automation/srengine_automation of this repository."""

import base64
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import traceback

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "CI", "Automation"))

from srengine_automation import AutomationError, Engine, ListInstances  # noqa: E402

PROTOCOL_VERSION = "2025-06-18"
SCREENSHOT_DIRECTORY = os.path.join(tempfile.gettempdir(), "srengine_automation")

instances = {}
instancesLock = threading.Lock()
outputLock = threading.Lock()


def Schema(properties, required=None):
    return {"type": "object", "properties": properties, "required": required or []}


NAME = {"type": "string", "description": "instance name, default \"main\""}

TOOLS = [
    {
        "name": "engine_launch",
        "description": "Launch an SREngine process with automation and connect to it. Returns engine.info. "
                       "The window is placed by windowRect; headless has no rendering (no screenshots). The output is silent "
                       "unless sound is true, engine_sounds lists what plays.",
        "inputSchema": Schema({
            "name": NAME,
            "project": {"type": "string", "description": "path to .srproject"},
            "scene": {"type": "string", "description": "scene to run, path from Resources (--run-scene)"},
            "headless": {"type": "boolean"},
            "sound": {"type": "boolean", "description": "the user hears the game, default false"},
            "windowRect": {"type": "array", "items": {"type": "integer"}, "description": "x, y, width, height"},
            "commands": {"type": "array", "items": {"type": "string"}, "description": "game launch commands, e.g. \"host 27015\""},
            "arguments": {"type": "array", "items": {"type": "string"}, "description": "extra engine arguments"},
            "build": {"type": "string", "enum": ["debug", "release", "release-monolithic"], "description": "default: newest executable"},
        }),
    },
    {
        "name": "engine_attach",
        "description": "Connect to a running engine started with --automation-port (by pid or the newest one).",
        "inputSchema": Schema({"name": NAME, "pid": {"type": "integer"}, "mode": {"type": "string", "enum": ["editor", "game"]}}),
    },
    {
        "name": "engine_instances",
        "description": "Connected instances and all running engines with automation.",
        "inputSchema": Schema({}),
    },
    {
        "name": "engine_call",
        "description": "Call any automation command with JSON params (full list: rpc.describe). Namespaces: engine, events, "
                       "log, wait, flags, time, console, capture, scene (tree/find), object.get/create/destroy, "
                       "component.add/remove, property.list/get/set, "
                       "method.list/invoke (target: id as a string or path, component: type/Transform/script class), "
                       "time.step {steps}, rpc.cancel, "
                       "input.key/mouse/drag/scroll/text/release (virtual, no focus needed), audio.sources/mute, "
                       "editor.state/play/stop/open, render.settings/settings.set {value: {field: x}}, "
                       "render.macros/macro {name, enabled} (debug views like SR_DEBUG_MOTION_VECTORS; reverted on disconnect).",
        "inputSchema": Schema({"name": NAME, "method": {"type": "string"}, "params": {"type": "object"}}, ["method"]),
    },
    {
        "name": "engine_console",
        "description": "Run a line in the game console and return its output.",
        "inputSchema": Schema({"name": NAME, "line": {"type": "string"}, "timeout": {"type": "number"}}, ["line"]),
    },
    {
        "name": "engine_wait",
        "description": "Wait for one condition: flag (set by the game), log (text in a log line after 'since'), frames or seconds.",
        "inputSchema": Schema({
            "name": NAME,
            "flag": {"type": "string"},
            "value": {"type": "boolean", "description": "flag value to wait for, default true"},
            "log": {"type": "string"},
            "since": {"type": "integer"},
            "frames": {"type": "integer"},
            "seconds": {"type": "number"},
            "timeout": {"type": "number", "description": "seconds, default 60"},
        }),
    },
    {
        "name": "engine_screenshot",
        "description": "Capture the next frame of the main camera and return the image.",
        "inputSchema": Schema({"name": NAME, "path": {"type": "string", "description": "PNG path, default a temp file"}}),
    },
    {
        "name": "engine_sounds",
        "description": "Sounds that play now, also when the output is muted: file, scene object, state, gain, audible (gain with "
                       "the distance attenuation), time and duration in seconds, loop.",
        "inputSchema": Schema({
            "name": NAME,
            "minAudible": {"type": "number", "description": "only sounds at least this loud, default 0"},
        }),
    },
    {
        "name": "engine_log",
        "description": "Read log lines after a sequence number, plus error/assert counters.",
        "inputSchema": Schema({
            "name": NAME,
            "since": {"type": "integer"},
            "level": {"type": "string", "enum": ["errors", "warnings", "all"]},
            "contains": {"type": "string"},
            "limit": {"type": "integer"},
        }),
    },
    {
        "name": "engine_events",
        "description": "Drain queued events (log lines, flags, script events) of an instance; subscribe first with "
                       "engine_call events.subscribe {log, script}.",
        "inputSchema": Schema({"name": NAME, "max": {"type": "integer"}}),
    },
    {
        "name": "engine_stop",
        "description": "Quit a launched engine (kill if it does not exit) or detach from an attached one (it keeps running).",
        "inputSchema": Schema({"name": NAME, "kill": {"type": "boolean"}}),
    },
]


def GetInstance(arguments):
    name = arguments.get("name") or "main"
    with instancesLock:
        engine = instances.get(name)
    if engine is None:
        raise AutomationError(-1, f"no instance '{name}', launch or attach it first")
    if not engine.IsRunning():
        with instancesLock:
            instances.pop(name, None)
        raise AutomationError(-1, f"instance '{name}' is not running anymore")
    return engine


def Register(name, engine):
    with instancesLock:
        previous = instances.get(name)
        isTaken = previous is not None and previous.IsRunning()
        if not isTaken:
            instances[name] = engine

    # Stopping takes seconds: outside the lock, other tool calls go on
    if isTaken:
        engine.Stop(10.0)
        raise AutomationError(-1, f"instance '{name}' is already connected (pid {previous.pid})")


def Text(value):
    return {"type": "text", "text": value if isinstance(value, str) else json.dumps(value, ensure_ascii=False, indent=1)}


def Launch(arguments):
    name = arguments.get("name") or "main"
    with instancesLock:
        if name in instances and instances[name].IsRunning():
            raise AutomationError(-1, f"instance '{name}' is already running (pid {instances[name].pid})")

    engine = Engine.Launch(project=arguments.get("project"), scene=arguments.get("scene"),
                           headless=arguments.get("headless", False), windowRect=arguments.get("windowRect"),
                           commands=arguments.get("commands"), arguments=arguments.get("arguments"),
                           build=arguments.get("build"), output=subprocess.DEVNULL, sound=arguments.get("sound", False))
    Register(name, engine)
    return [Text({"name": name, "launched": True, "info": engine.Info()})]


def Attach(arguments):
    name = arguments.get("name") or "main"
    engine = Engine.Attach(arguments.get("pid"), arguments.get("mode"))
    Register(name, engine)
    return [Text({"name": name, "launched": False, "info": engine.Info()})]


def ListAll(arguments):
    with instancesLock:
        current = dict(instances)
    connected = {name: {"pid": engine.pid, "running": engine.IsRunning(), "launched": engine.process is not None}
                 for name, engine in current.items()}
    running = [{key: instance.get(key) for key in ("pid", "port", "mode", "headless", "project")} for instance in ListInstances()]
    return [Text({"connected": connected, "running": running})]


def Call(arguments):
    return [Text(GetInstance(arguments).Call(arguments["method"], arguments.get("params") or {}))]


def Console(arguments):
    return [Text(GetInstance(arguments).Console(arguments["line"], arguments.get("timeout", 10.0)))]


def Wait(arguments):
    engine = GetInstance(arguments)
    timeout = arguments.get("timeout", 60.0)
    if arguments.get("flag"):
        engine.WaitFlag(arguments["flag"], arguments.get("value", True), timeout)
        return [Text(f"flag '{arguments['flag']}' is {arguments.get('value', True)}")]
    if arguments.get("log"):
        return [Text(engine.WaitLog(arguments["log"], arguments.get("since", 0), timeout=timeout))]
    if arguments.get("frames"):
        engine.WaitFrames(arguments["frames"], timeout)
        return [Text(f"{arguments['frames']} frames passed")]
    if arguments.get("seconds"):
        engine.WaitSeconds(arguments["seconds"])
        return [Text(f"{arguments['seconds']} s passed")]
    raise AutomationError(-1, "pass one of flag, log, frames, seconds")


def Screenshot(arguments):
    engine = GetInstance(arguments)
    path = arguments.get("path")
    if not path:
        os.makedirs(SCREENSHOT_DIRECTORY, exist_ok=True)
        path = os.path.join(SCREENSHOT_DIRECTORY, f"{arguments.get('name') or 'main'}_{int(time.time() * 1000)}.png")

    result = engine.Screenshot(path)
    with open(result["path"], "rb") as file:
        data = base64.b64encode(file.read()).decode("ascii")

    return [Text(result), {"type": "image", "data": data, "mimeType": "image/png"}]


def Sounds(arguments):
    return [Text(GetInstance(arguments).Call("audio.sources", {"minAudible": arguments.get("minAudible", 0.0)}))]


def Log(arguments):
    engine = GetInstance(arguments)
    result = engine.ReadLog(arguments.get("since", 0), arguments.get("level", "all"), arguments.get("contains", ""), arguments.get("limit", 100))
    lines = "\n".join(f"{line['sequence']} [{line['level']}] {line['text'].rstrip()}" for line in result["lines"])
    return [Text(f"{lines}\nlast {result['last']}; stats {json.dumps(engine.Stats())}")]


def Events(arguments):
    engine = GetInstance(arguments)
    events = []
    while len(events) < arguments.get("max", 200):
        event = engine.client.NextEvent()
        if event is None:
            break
        events.append(event)
    return [Text(events)]


def Stop(arguments):
    name = arguments.get("name") or "main"
    with instancesLock:
        engine = instances.pop(name, None)
    if engine is None:
        raise AutomationError(-1, f"no instance '{name}'")
    if engine.process is None:
        engine.Detach()
        return [Text(f"detached from '{name}' (attached engines keep running)")]
    if arguments.get("kill"):
        engine.Kill()
        return [Text(f"killed '{name}'")]
    return [Text(f"'{name}' exited with code {engine.Stop()}")]


HANDLERS = {
    "engine_launch": Launch,
    "engine_attach": Attach,
    "engine_instances": ListAll,
    "engine_call": Call,
    "engine_console": Console,
    "engine_wait": Wait,
    "engine_screenshot": Screenshot,
    "engine_sounds": Sounds,
    "engine_log": Log,
    "engine_events": Events,
    "engine_stop": Stop,
}


def Reply(requestId, result=None, error=None):
    message = {"jsonrpc": "2.0", "id": requestId}
    if error is not None:
        message["error"] = error
    else:
        message["result"] = result
    text = json.dumps(message, ensure_ascii=False) + "\n"
    with outputLock:
        sys.stdout.write(text)
        sys.stdout.flush()


def CallTool(requestId, handler, arguments):
    try:
        Reply(requestId, {"content": handler(arguments), "isError": False})
    except (AutomationError, OSError, KeyError, ValueError) as error:
        Reply(requestId, {"content": [Text(str(error))], "isError": True})
    except Exception:
        Reply(requestId, {"content": [Text(traceback.format_exc())], "isError": True})


def Handle(message):
    method = message.get("method")
    requestId = message.get("id")
    params = message.get("params") or {}

    if method == "initialize":
        Reply(requestId, {
            "protocolVersion": params.get("protocolVersion", PROTOCOL_VERSION),
            "capabilities": {"tools": {}},
            "serverInfo": {"name": "srengine-automation", "version": "1.0.0"},
        })
    elif method == "tools/list":
        Reply(requestId, {"tools": TOOLS})
    elif method == "tools/call":
        handler = HANDLERS.get(params.get("name"))
        if handler is None:
            Reply(requestId, error={"code": -32602, "message": f"unknown tool {params.get('name')}"})
            return
        # Tool calls wait on engines for minutes: each runs in its own thread, other requests are not blocked
        threading.Thread(target=CallTool, args=(requestId, handler, params.get("arguments") or {}), daemon=True).start()
    elif method == "ping":
        Reply(requestId, {})
    elif requestId is not None:
        Reply(requestId, error={"code": -32601, "message": f"unknown method {method}"})


def Main():
    sys.stdin.reconfigure(encoding="utf-8")
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")

    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            message = json.loads(line)
        except ValueError:
            continue
        Handle(message)

    # Launched engines quit, attached ones (the user's editor) are only disconnected
    with instancesLock:
        engines = list(instances.values())
    for engine in engines:
        try:
            engine.Stop(10.0)
        except Exception:
            engine.Kill()


if __name__ == "__main__":
    Main()

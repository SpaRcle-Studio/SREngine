---
title: "Automation — controlling the engine externally"
description: "Controlling a running engine from outside: the protocol, commands, the Python client, MCP, and scenario tests."
---

Automation lets an external program control a running engine: execute game console commands,
wait for game states and log lines, pause the simulation and step frame by frame, and take frame screenshots.
It underpins automated scenario tests (including network tests with several processes),
Python scripts, and an MCP server for AI assistants.

## Enabling

Start the engine with the `--automation-port <port>` option; `0` means any free port:

```
SREngine.exe Game/.srproject --run-scene Game/Scenes/Main.scene --automation-port 0 --no-system-input --mute
```

| Option | What it does |
|---|---|
| `--automation-port <port>` | Enables the server on `127.0.0.1` |
| `--automation-file <path>` | Where to write the discovery file (by default `<temp folder>/SREngine-Automation/<pid>.json`) |
| `--no-system-input` | The window does not take focus, the OS keyboard, mouse, and wheel are not read, and the cursor is not captured: the engine is controlled only by virtual input, and the user can work in other windows |
| `--mute` | Audio output is silent. The sounds themselves play as usual and are visible in `audio.sources` |

The temp folder is `TEMP`, `TMP`, `TMPDIR`, or `/tmp`; it is the same in every mode (editor, built game). The file:

```json
{"protocol": 2, "pid": 1234, "port": 51234, "token": "…", "mode": "editor", "headless": false, "project": "…"}
```

The client connects to the port and introduces itself with the token from this file in its first request (`rpc.hello`).
On exit the engine deletes the file; the Python client deletes the files of crashed processes itself. The log is collected from the creation of the
engine, so initialization errors are also visible to the client.

## Protocol

TCP, each message is JSON in UTF-8 with a length header (as in the Debug Adapter Protocol):

```
Content-Length: 61\r\n
\r\n
{"jsonrpc":"2.0","id":1,"method":"engine.info","params":{}}
```

Requests and responses use the JSON-RPC 2.0 format: the response carries the same `id` and either `result` or `error {code, message}`.
A request without an `id` is a notification and gets no response. Error codes: `-32700` invalid JSON, `-32600` invalid request,
`-32601` no such command, `-32603` internal error, `-32000` command failed, `-32001` timeout expired,
`-32002` not authorized, `-32800` call cancelled (`rpc.cancel`). Engine strings that are not UTF-8 (for example, error texts
from the system) are written as is: the client must decode the response, replacing such bytes.

Commands are executed on the engine thread between frames (after the scene update), so they see a consistent
state. Long commands (waits, screenshot, steps) respond when the condition is met; they have a `timeout` parameter
in seconds, and a call can be cancelled with `rpc.cancel {id}`. Requests on one connection can be sent
without waiting for responses. A client that does not read responses for 1 s, or that has accumulated more than 64 MB of them, is disconnected.

A connection is responsible for what it changed: when it closes, the engine releases the keys it held with `down`.
The pause, the speed (`time.speed`), the game time scale (`time.timescale`), the graphics settings (`render.settings.set`),
and the shader macros (`render.macro`) are shared: the value that was in effect before the first
change through Automation is restored when the last connection that changed them closes. A pause
set not through Automation (with the editor button) is not lifted.

Events arrive as messages without an `id` and with `"method": "event"` after the `events.subscribe` subscription:
log lines (`type: "log"`), game flags (`type: "flag"`), and script events (`type: "script"`).

## Commands

The full list with parameters is returned by `rpc.describe`.

| Command | What it does |
|---|---|
| `rpc.hello {token}` | Authorization, must come first |
| `rpc.describe` | List of commands |
| `rpc.cancel {id}` | Cancel a deferred call of this connection |
| `engine.info` | pid, mode, project, scene, frame, pause, FPS |
| `engine.quit` | Close the application |
| `events.subscribe {log, script}` | `log`: `none`/`errors`/`warnings`/`all`; `script`: game flags and events |
| `log.read {since, level, contains, limit}` | Log lines after the number `since` (the last 4096 are kept) |
| `log.stats` | Errors (including asserts), asserts, script errors, and warnings since the process started, and the number of the last line |
| `log.mark {text}` | A marker in the log; returns the number after which to wait or read |
| `wait.frames {count}` | Wait for frames |
| `wait.seconds {seconds}` | Wait for real time |
| `wait.flag {name, value, timeout}` | Wait for a game flag |
| `wait.log {contains, since, level, timeout}` | Wait for a log line |
| `flags.list`, `flags.clear {name}` | Game flags |
| `time.info` | Pause, remaining steps, speed, game time, scale, step duration |
| `time.pause`, `time.resume` | Pause the scene update (frames and rendering keep going); `resume` cancels the remaining steps |
| `time.step {steps}` | Pause and exactly N fixed simulation steps, one per frame (per-frame updates in such frames receive the step duration); the response comes when they are done, an error if the scene is not running or not being simulated |
| `time.speed {value}`, `time.timescale {value}` | Engine simulation speed; game time scale (`GameClock`) |
| `console.execute {line, timeout}` | Execute a game console line and return the output |
| `wait.idle {frames, timeout}` | Wait until there is no asynchronous loading (textures, fonts, meshes, sounds) for several frames in a row |
| `capture.screenshot {path, waitIdle, idleFrames, idleTimeout, timeout}` | Save the main camera frame to PNG (in the editor, the scene view); first waits for loading to finish, `idle: false` in the response means it did not wait long enough |
| `scene.tree {id\|path, depth, components}` | Scene object tree: id, name, flags, components, children |
| `scene.find {name, component, limit}` | Objects by exact name and/or component type (or script class) |
| `object.get {id\|path}` | Path, flags, global position and rotation, components |
| `property.list {id\|path, component}` | Properties of an object, its `Transform`, or a component, with values |
| `property.get`, `property.set {…, property, value}` | Read and write a property (writing triggers `@onChanged`, like the inspector) |
| `method.list`, `method.invoke {…, method, args}` | Methods (`@method`) and calling them |
| `object.create {name, prefab, parent, position, rotation, scale, components}` | Create an object or a prefab instance (`prefab` is a path relative to `Resources`; its transform is changed only by the parameters passed) in the scene (`parent` is the parent's path; position, rotation in degrees, and scale are `[x, y, z]` relative to the parent; `components` are type names); returns `id` and `path` |
| `object.destroy {id\|path}` | Delete an object with its children |
| `editor.select {id\|path}` | Select an object in the editor hierarchy (without `id` and `path`, clear the selection) |
| `component.add`, `component.remove {id\|path, component}` | Add a component by type name; remove the first component of that type |
| `input.key {key, action, frames, seconds}` | A virtual key (`W`, `Space`, `LShift`…): `press` (default), `down`, `up` |
| `input.mouse {button, action, frames, seconds}` | A mouse button: `left`, `right`, `middle` |
| `input.drag {dx, dy, frames}`, `input.scroll {dy}` | Mouse movement (camera look), wheel |
| `input.text {text}`, `input.release` | Typed text; release all virtual keys |
| `audio.sources {minAudible}` | What is playing now: file, object with an `AudioSource`, state, volume `gain` and the same volume with distance taken into account `audible`, time, and duration. `outputGain` is the volume at which the sound goes to the device: 0 without focus and with `--mute` |
| `audio.mute {muted}` | Turn this process's audio output off or back on |
| `editor.state`, `editor.play {gameMode}`, `editor.stop`, `editor.open {path, save}` | The editor's Play mode and opening a scene |
| `render.settings`, `render.settings.set {value, timeout}` | Graphics settings as in the settings window: `value` holds the fields to change (`{"motionVectors": true}`). They are not saved to the user file; the reply comes once they are applied, wait for the shader rebuild with `wait.idle` |
| `render.macros`, `render.macro {name, enabled}` | Shader macros, including the debug views of the editor's Options menu (`SR_DEBUG_MOTION_VECTORS`, `SR_DEFINE_WIREFRAME`); a change reloads the shaders |

In `--headless` mode there is no rendering, and `capture.screenshot` returns an error.

### Objects and values

A scene object is specified by `id` — the entity id as a string from `scene.tree`/`scene.find` (id numbers above 2^53 would be rounded
in clients that use doubles, such as JavaScript; a number is also accepted) — or by `path`: names from the root separated by `/`
(`"Player/Camera"`). Without `component`, properties and methods are taken from the object itself; `component` is a component type name,
`Transform`, or a script class name (a `Behaviour` with this class exposes its public fields and methods).

Values are plain JSON according to the type: numbers, strings, enums as strings, structs as an object of fields
(`{"x": 1, "y": 2, "z": 3}`), `Vector`/`Set` as an array, `Map` as an array of `{"key": …, "value": …}`. When writing a struct,
you can pass only some of the fields (`{"y": 0.5}`) and the rest stay unchanged; an unknown field or a value of the wrong kind
(a string for a number, a fractional number for an integer) is an error. The responses of
`property.get` and `method.invoke` also contain `raw` — the value in the engine's serialization format; to write in that
format, use the `raw` parameter instead of `value`. References to entities and resources, `Value`, and objects always use their own save format.

### Input

Virtual presses are added to real ones and work without window focus, so several windows can be driven
at once. Without focus (and always with `--no-system-input`) the system keyboard and mouse are not read: keys held
before focus was lost are released. `press` responds after the release; a timeout, cancellation, or client disconnect releases
the key. A key held with `down` stays held until `up`, `input.release`, or the connection closes. Presses are counted:
a key held twice is released after two releases.

### Editor

`editor.play` saves the scene being edited, like the Play button; `editor.open` also saves it first
(`save: false` — without saving, the changes are lost). `editor.open` accepts a scene path within the resources
(a VFS virtual path); absolute paths outside the resources are not opened; the scene is loaded on the engine thread.

## Game integration

The engine does not know the commands and states of a particular game — the game reports them through the `Automation` singleton (AngelScript):

```angelscript
// the player is standing on the ground: the test can continue
Automation::Instance().SetFlag("player.spawned");

// an event for subscribed clients
Automation::Instance().SendEvent("harvest", "{\"item\": \"log\"}");

// responses to console.execute - in the game console, every frame
Automation@ automation = Automation::Instance();
if (automation.IsEnabled()) {
    uint64 request = automation.TakeConsoleRequest();
    while (request != 0) {
        automation.RespondConsole(request, ConsoleCommands::Execute(automation.GetConsoleRequest(request)));
        request = automation.TakeConsoleRequest();
    }
}
```

Without a console request handler, `console.execute` ends with a timeout. It is best to set flags on
stable states (entered the game, loaded a level, finished an action): the test waits for them instead of guessing at pauses.

## Python

The client is `CI/Automation/srengine_automation`, standard library only:

```python
import sys
sys.path.insert(0, "C:/Work/SREngine/CI/Automation")
from srengine_automation import Engine

with Engine.Launch(project="C:/Work/Game/.srproject", scene="Game/Scenes/Main.scene",
                   commands=["host 27015"], windowRect=(0, 0, 1280, 720)) as engine:
    engine.WaitFlag("player.spawned", timeout=120)
    print(engine.Console("give log 3"))
    engine.Screenshot("C:/Temp/frame.png")
    engine.ExpectNoErrors()
```

- `Engine.Launch(...)` starts the newest built `SREngine*.exe` (or `$SRENGINE_EXE`, the `executable`/`build` parameter)
  with its own discovery file (`--automation-file`), without system input (`systemInput=True` enables it)
  and without sound (`sound=True` enables sound), waits for the file, and connects; if the connection fails, the process is terminated. `commands` are game startup commands (`+command`).
- `Engine.Attach(pid=None, mode=None)` — connect to an already running engine (for example, the user's editor).
- `ExpectNoErrors()` checks that no errors, asserts, or script errors appeared: for a launched engine, since the process
  started; for an attached one, since the connection was made.
- Leaving the `with` block and `Stop()` close only the engine launched by this object (`engine.quit`, otherwise the process
  is terminated); for an attached engine (`Attach`) they only disconnect, and its changes are rolled back by the engine.
- If no response arrives within the client timeout, the call is cancelled on the engine (`rpc.cancel`).
- Scene: `Find(name, component)`, `Tree(...)`, `Object(target)`, `Properties`, `GetProperty`/`SetProperty`, `Invoke`;
  `target` is an id (a string from `Find`/`Tree`, or a number) or a path.
- Input: `Key("W", seconds=1.5)`, `Mouse("left", seconds=2)`, `Drag(dx, dy, frames)`, `Scroll`, `Text`, `ReleaseInput`.
- Sound: `Sounds(minAudible)` — what is playing, `Mute(muted)`.
- Time and editor: `Pause`, `Resume`, `Step(steps)`, `EditorPlay`, `EditorStop`, `EditorOpen`, `EditorState`.
- Any command is `engine.Call("method", {...})`; events are `engine.Subscribe(...)`, `engine.client.WaitEvent(...)`.

Several processes (a server and clients) are several `Engine.Launch` calls with different `commands` and `windowRect`.

## Scenario tests

A scenario is a Python function with the `@scenario` decorator that receives a `Session`: the session launches the engines, runs the steps,
collects artifacts, and closes all processes at the end. A scenario fails on an exception, a timeout, or any error
or assert in the log of any of the engines (`session.allowErrors = True` disables the log check).

```python
from srengine_automation import scenario

@scenario(timeout=420, tags=["network"], project="C:/Work/Game/.srproject", scene="Game/Scenes/Main.scene")
def ItemIsShared(session):
    host = session.Launch("host", commands=["host 27015"])
    host.WaitFlag("player.spawned", timeout=180)
    client = session.Launch("client", commands=["connect 127.0.0.1 27015"])
    client.WaitFlag("player.spawned", timeout=180)

    session.Step("the host drops an item")
    host.Console("drop log")
    session.Eventually(lambda: "log" in client.Console("items"), timeout=20, message="the client does not see the item")
    session.Screenshot("client", "item")
```

- `session.Launch(name, project, scene, commands, arguments, headless)` — an engine with its log in the scenario artifacts.
- `session.Step(text)` — a step in the report and a `scenario step: …` marker in the logs of all engines.
- `session.Expect(condition, message)`, `session.Eventually(function, timeout, interval, message)` — checks;
  `Eventually` repeats the function until it returns a truthy value.
- `session.Screenshot(engine, label)` — a screenshot into the artifacts. On failure, screenshots of all engines are taken automatically.

Running:

```
python CI/Automation/run_scenarios.py <files or folders> [--filter text] [--tag name] [--list]
    [--project path/.srproject] [--build debug|release|release-monolithic | --exe path]
    [--layout offscreen|grid|headless] [--output folder]
```

Scenario files are `*_scenarios.py` and `scenarios_*.py`. By default the windows are placed to the left of all monitors (`offscreen`):
rendering and screenshots work, the screen stays free, and the user's focus and input are not affected; `grid` arranges the windows
on the screen, `headless` runs without rendering (the scene loads, but game time does not advance and scripts are not created).
The result is `report.json`, `junit.xml`, and a folder per scenario: the logs of each engine (`<engine>/srengine_*.log`,
`console.txt`), crash dumps, and screenshots. Exit code 0 means everything passed.

The engine scenarios are in `CI/Automation/scenarios` (the `headless` tag runs in CI without rendering); a game's scenarios are in its project.

## MCP

`.claude/mcp/srengine_automation_mcp.py` is an MCP server (stdio) built on the same client, connected in the repository's `.mcp.json`.
Tools: `engine_launch`, `engine_attach`, `engine_instances`, `engine_call`, `engine_console`,
`engine_wait`, `engine_screenshot` (returns an image), `engine_sounds`, `engine_log`, `engine_events`, `engine_stop`.
Instances are named (`main`, `host`, `client1`…), which makes network scenarios possible. Calls are executed
in parallel. `engine_stop` and server shutdown close only the engines the server launched; from attached
engines (`engine_attach`) the server disconnects without closing them.

## Security

The server listens only on the local address and requires a 128-bit token from the discovery file, which is accessible to
the user who launched the engine. Without the `--automation-port` option, the server is not created.

"""Scenarios of the engine itself on Resources/Engine/ModuleTests/RuntimeSmokeTest (no game project needed).
"headless" ones run in CI without rendering."""

import os
import shutil

from srengine_automation import scenario

SMOKE_SCENE = "Engine/ModuleTests/RuntimeSmokeTest/test.scene"
SMOKE_SOURCE = os.path.join(os.path.dirname(__file__), "..", "..", "..", "Resources", "Engine", "ModuleTests", "RuntimeSmokeTest")


@scenario(timeout=240, tags=["engine", "headless"], scene=SMOKE_SCENE)
def RuntimeSceneQueries(session):
    engine = session.Launch("main")
    engine.WaitFrames(30)

    session.Step("scene objects are reachable")
    names = [node["name"] for node in engine.Tree(depth=0, components=False)]
    session.Expect("Cube" in names and "Camera" in names, f"unexpected root objects {names}")

    session.Step("the output is silent")
    audio = engine.Call("audio.sources")
    session.Expect(audio["muted"] and audio["outputGain"] == 0.0, f"the user hears the test: {audio}")

    light = engine.Find(name="Directional light")[0]["id"]
    position = engine.Object(light)["position"]

    session.Step("transform property round trip")
    engine.SetProperty(light, "m_translation", {"y": position[1] + 2.0}, component="Transform")
    engine.WaitFrames(2)
    moved = engine.Object(light)["position"]
    session.Expect(abs(moved[1] - position[1] - 2.0) < 0.01, f"light did not move up by 2: {position} -> {moved}")

    session.Step("method call")
    engine.Invoke(light, "SetTranslation", [{"x": 1.0, "y": 2.0, "z": 3.0}], component="Transform")
    translation = engine.Invoke(light, "GetTranslation", component="Transform")["value"]
    session.Expect(abs(translation["x"] - 1.0) < 0.01 and abs(translation["z"] - 3.0) < 0.01, f"SetTranslation/GetTranslation gave {translation}")

    gameTime = engine.Call("time.info")["gameTime"]
    engine.WaitFrames(10)
    if engine.Call("time.info")["gameTime"] <= gameTime:
        session.Step("the game clock does not run (headless): time checks skipped")
        return

    session.Step("pause and step exactly 6 fixed steps")
    engine.Pause()
    info = engine.Call("time.info")
    before = info["gameTime"]
    engine.Step(6)
    after = engine.Call("time.info")["gameTime"]
    engine.WaitFrames(5)
    still = engine.Call("time.info")
    expected = 6 * info["fixedDeltaTime"] * info["timeScale"]
    session.Expect(abs((after - before) - expected) < 1e-4, f"time.step advanced {after - before:.5f} s instead of {expected:.5f} s")
    session.Expect(still["paused"] and abs(still["gameTime"] - after) < 1e-6, "the scene did not stay paused after time.step")
    engine.Resume()

    session.Step("virtual input does not break the scene")
    engine.Key("Space", frames=3)
    engine.Drag(50, 10, frames=5)


@scenario(timeout=240, tags=["engine", "headless"], scene=SMOKE_SCENE)
def ProtocolRobustness(session):
    """Bad requests, cancellation and the revert of a dropped connection's changes"""
    import json
    import socket

    from srengine_automation import AutomationError, Client

    engine = session.Launch("main")
    engine.WaitFrames(10)
    instance = engine.instance

    session.Step("invalid JSON gets a parse error and does not count as an engine error")
    raw = socket.create_connection(("127.0.0.1", instance["port"]), 10)
    body = b"{not json"
    raw.sendall(b"Content-Length: " + str(len(body)).encode() + b"\r\n\r\n" + body)
    reply = raw.recv(65536)
    raw.close()
    session.Expect(b"-32700" in reply, f"no parse error reply: {reply[:200]!r}")

    session.Step("a notification gets no reply, an unauthorized call is refused")
    anonymous = socket.create_connection(("127.0.0.1", instance["port"]), 10)
    for message in ({"jsonrpc": "2.0", "method": "engine.info"}, {"jsonrpc": "2.0", "id": 7, "method": "engine.info"}):
        data = json.dumps(message).encode()
        anonymous.sendall(b"Content-Length: " + str(len(data)).encode() + b"\r\n\r\n" + data)
    reply = anonymous.recv(65536)
    anonymous.close()
    session.Expect(reply.count(b"Content-Length") == 1 and b'"id":7' in reply and b"-32002" in reply, f"unexpected replies: {reply[:300]!r}")

    session.Step("unicode text goes through the log and the events")
    engine.Subscribe(log="all")
    since = engine.Mark("проверка é")
    found = engine.WaitLog("проверка é", since=since, timeout=10)
    session.Expect("проверка" in found["text"], f"the mark came back as {found['text']!r}")
    session.Expect(not engine.client.IsClosed(), "the connection closed on a log event")
    engine.Subscribe(log="none")

    session.Step("a cancelled call is answered with the cancelled error")
    second = Client(instance["port"], instance["token"])
    try:
        second.Call("wait.flag", {"name": "never.set", "timeout": 60}, timeout=1.0)
        session.Expect(False, "wait.flag returned without the flag")
    except AutomationError as error:
        session.Expect("no response" in error.message, f"unexpected error {error}")
    session.Expect(not second.IsClosed(), "the connection closed after the cancellation")

    session.Step("keys held and the pause of a dropped connection are reverted")
    second.Call("input.key", {"key": "W", "action": "down"})
    second.Call("time.pause")
    session.Expect(engine.Call("time.info")["paused"], "time.pause did not pause")
    second.Close()
    session.Eventually(lambda: not engine.Call("time.info")["paused"], timeout=10, message="the pause of the dropped connection stayed")

    session.Step("ids are strings and find their objects")
    light = engine.Find(name="Directional light")[0]["id"]
    session.Expect(isinstance(light, str), f"id is not a string: {light!r}")
    session.Expect(engine.Object(light)["name"] == "Directional light", "the object was not found by its string id")

    session.Step("values of a wrong kind and malformed raw values are refused without engine errors")
    for params in ({"value": {"y": "high"}}, {"value": {"w": 1.0}}, {"raw": {"fields": 5}}):
        request = {"id": light, "component": "Transform", "property": "m_translation"}
        request.update(params)
        try:
            engine.Call("property.set", request)
            if "value" in params:
                session.Expect(False, f"property.set accepted {params}")
        except AutomationError:
            pass

    session.Step("time.step fails fast when the scene does not simulate")
    try:
        result = engine.Step(1, timeout=20)
        session.Expect(result["steps"] == 1, f"unexpected step result {result}")
    except AutomationError as error:
        session.Expect("does not simulate" in error.message, f"unexpected step error {error}")
    engine.Resume()

    session.Step("speed changed by two connections returns to the original after both close")
    original = engine.Call("time.info")["speed"]
    first = Client(instance["port"], instance["token"])
    second = Client(instance["port"], instance["token"])
    first.Call("time.speed", {"value": 2.0})
    second.Call("time.speed", {"value": 3.0})
    first.Close()
    engine.WaitFrames(3)
    session.Expect(abs(engine.Call("time.info")["speed"] - 3.0) < 1e-6, "the speed changed while another connection still holds it")
    second.Close()
    session.Eventually(lambda: abs(engine.Call("time.info")["speed"] - original) < 1e-6, timeout=10, message="the speed did not return")


@scenario(timeout=240, tags=["engine", "editor"])
def EditorPlayStop(session):
    """Play and Stop of the editor on a copy of the smoke scene in the engine cache"""
    cache = os.path.join(os.environ.get("LOCALAPPDATA", os.path.expanduser("~")), "SpaRcle-Studio", "SREngine", "AppCache", "Tests", "Automation")
    shutil.rmtree(cache, ignore_errors=True)
    shutil.copytree(SMOKE_SOURCE, cache)

    engine = session.Launch("editor")
    engine.WaitFrames(30)
    session.Expect(engine.EditorState()["hasEditor"], "the process has no editor")

    session.Step("open the scene")
    engine.EditorOpen("Resources/Cache/Tests/Automation/test.scene")
    session.Eventually(lambda: engine.EditorState()["scene"].endswith("Tests/Automation/test.scene"), timeout=30, message="scene was not opened")

    session.Step("play")
    engine.EditorPlay()
    engine.WaitFrames(30)
    session.Expect(engine.EditorState()["playing"], "the scene is not playing")
    session.Screenshot("editor", "playing")

    session.Step("stop")
    engine.EditorStop()
    session.Eventually(lambda: not engine.EditorState()["playing"], timeout=30, message="the scene did not stop")
    session.Eventually(lambda: engine.EditorState()["scene"].endswith("Tests/Automation/test.scene"), timeout=30, message="the edited scene did not return")

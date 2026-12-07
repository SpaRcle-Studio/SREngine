"""Remote control of SREngine processes through the engine Automation server (--automation-port).

    from srengine_automation import Engine

    with Engine.Launch(project="C:/Work/Game/.srproject", scene="Game/Scenes/Main.scene") as engine:
        engine.WaitFlag("player.spawned", timeout=120)
        print(engine.Console("help"))
        engine.Screenshot("C:/Temp/frame.png")
        engine.ExpectNoErrors()
"""

from .client import AutomationError, Client
from .discovery import FindInstance, GetDiscoveryDirectory, ListInstances
from .engine import Engine, FindExecutable
from .scenario import SCENARIOS, ScenarioFailure, Session, scenario

__all__ = [
    "AutomationError",
    "Client",
    "Engine",
    "FindExecutable",
    "FindInstance",
    "GetDiscoveryDirectory",
    "ListInstances",
    "SCENARIOS",
    "ScenarioFailure",
    "Session",
    "scenario",
]

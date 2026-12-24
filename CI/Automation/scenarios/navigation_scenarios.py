"""Navigation mesh on a dynamic terrain (Resources/Engine/ModuleTests/Navigation): tiles around the observer, rebuild after
a static wall moves and after the terrain is dug. The terrain is generated on the GPU, so the scenario needs rendering."""

from srengine_automation import scenario

NAVIGATION_SCENE = "Engine/ModuleTests/Navigation/test.scene"

AGENT = 0
START = {"x": -15.0, "y": 10.0, "z": 0.0}
TARGET = {"x": 15.0, "y": 10.0, "z": 0.0}
STRAIGHT = 30.0


def Vector(x, y, z):
    return {"x": x, "y": y, "z": z}


@scenario(timeout=300, tags=["engine", "navigation"], scene=NAVIGATION_SCENE)
def NavigationDynamicTerrain(session):
    engine = session.Launch("main")
    engine.WaitFrames(30)

    terrain = engine.Find(name="Terrain")[0]["id"]
    wall = engine.Find(name="Wall")[0]["id"]

    def Settled():
        tiles = engine.GetProperty(terrain, "m_tilesCount", component="NavigationSystem")
        dirty = engine.GetProperty(terrain, "m_dirtyTilesCount", component="NavigationSystem")
        pending = engine.GetProperty(terrain, "m_pendingBuildsCount", component="NavigationSystem")
        return tiles > 0 and dirty == 0 and pending == 0

    def PathLength():
        return engine.Invoke(terrain, "GetPathLength", [AGENT, START, TARGET], component="NavigationSystem")["value"]

    def IsComplete():
        return engine.Invoke(terrain, "IsPathComplete", [AGENT, START, TARGET], component="NavigationSystem")["value"]

    session.Step("tiles are built around the observer")
    session.Eventually(IsComplete, timeout=90, message="no complete path over the loaded terrain")
    session.Eventually(Settled, timeout=60, message="navigation tiles did not settle")
    length = PathLength()
    session.Expect(IsComplete() and abs(length - STRAIGHT) < 1.5, f"straight path over flat ground has length {length:.2f}")
    session.Screenshot("main", "flat")

    session.Step("a static wall placed on the way makes the path go around it")
    engine.SetProperty(wall, "m_translation", Vector(0.0, 11.0, 0.0), component="Transform")
    length = session.Eventually(lambda: (lambda value: value if value > 36.0 else None)(PathLength()), timeout=30,
                                message="path did not go around the wall")
    session.Expect(IsComplete(), f"path around the wall is not complete, length {length:.2f}")
    session.Screenshot("main", "wall")

    session.Step("the wall moved away frees the straight path")
    engine.SetProperty(wall, "m_translation", Vector(0.0, 11.0, 80.0), component="Transform")
    session.Eventually(lambda: abs(PathLength() - STRAIGHT) < 1.5, timeout=30, message="path did not become straight again")

    session.Step("a trench dug across the way makes the path go around it")
    deformation = {
        "position": Vector(0.0, 10.0, 0.0),
        "strength": 12.0,
        "shape": "Box",
        "size": Vector(1.5, 5.0, 14.0),
        "isAdditive": False,
    }
    engine.Invoke(terrain, "AddDeformation", [deformation], component="Terrain")
    length = session.Eventually(lambda: (lambda value: value if value > 36.0 else None)(PathLength()), timeout=60,
                                message="path did not go around the trench")
    session.Eventually(Settled, timeout=60, message="navigation tiles did not settle after digging")
    session.Screenshot("main", "trench")

    engine.ExpectNoErrors()

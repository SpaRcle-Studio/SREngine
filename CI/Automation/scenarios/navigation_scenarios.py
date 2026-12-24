"""Navigation mesh on a dynamic terrain (Resources/Engine/ModuleTests/Navigation): tiles around the observer, rebuild after
a static wall moves and after the terrain is dug; on a planet - regions re-anchored under the moving observer and a path
through a tunnel; agents walking past a player, around a wall and a trench placed on their way, passing each other in a
corridor, choosing the mode by path cost and walking on the planet. The terrain is generated on the GPU, so the scenarios
need rendering."""

import math

from srengine_automation import scenario

NAVIGATION_SCENE = "Engine/ModuleTests/Navigation/test.scene"
SPHERE_SCENE = "Engine/ModuleTests/Navigation/sphere.scene"

PLANET_RADIUS = 200.0
CAMERA_HEIGHT = 20.0
RIDGE_ANGLE = 20.0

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


def SurfacePoint(angle, height, z=0.0):
    """Point of the great circle from +Y to +X at angle degrees, height above the planet surface, shifted by z along the axis."""
    radians = math.radians(angle)
    radius = math.sqrt(max((PLANET_RADIUS + height) ** 2 - z * z, 0.0))
    return Vector(radius * math.sin(radians), radius * math.cos(radians), z)


def ArcLength(fromAngle, toAngle):
    return PLANET_RADIUS * math.radians(abs(toAngle - fromAngle))


@scenario(timeout=420, tags=["engine", "navigation"], scene=SPHERE_SCENE)
def NavigationSphere(session):
    engine = session.Launch("main")
    engine.WaitFrames(30)

    terrain = engine.Find(name="Terrain")[0]["id"]
    camera = engine.Find(name="Camera")[0]["id"]

    def Property(name):
        return engine.GetProperty(terrain, name, component="NavigationSystem")

    def Settled():
        return (Property("m_tilesCount") > 0 and Property("m_dirtyTilesCount") == 0 and Property("m_pendingBuildsCount") == 0
                and not Property("m_isReanchoring"))

    def PathLength(fromAngle, toAngle):
        return engine.Invoke(terrain, "GetPathLength", [AGENT, SurfacePoint(fromAngle, 0.8), SurfacePoint(toAngle, 0.8)],
                             component="NavigationSystem")["value"]

    def IsComplete(fromAngle, toAngle):
        return engine.Invoke(terrain, "IsPathComplete", [AGENT, SurfacePoint(fromAngle, 0.8), SurfacePoint(toAngle, 0.8)],
                             component="NavigationSystem")["value"]

    def MoveCamera(angle):
        engine.SetProperty(camera, "m_translation", SurfacePoint(angle, CAMERA_HEIGHT), component="Transform")
        engine.SetProperty(camera, "m_rotation", Vector(90.0, 0.0, -angle), component="Transform")

    session.Step("tiles are built around the pole")
    session.Eventually(lambda: IsComplete(-5.0, 5.0), timeout=120, message="no complete path over the planet")
    session.Eventually(Settled, timeout=90, message="navigation tiles did not settle")
    length = PathLength(-5.0, 5.0)
    expected = ArcLength(-5.0, 5.0)
    session.Expect(expected - 1.0 < length < expected * 1.08, f"path over the pole has length {length:.2f}, arc {expected:.2f}")
    session.Screenshot("main", "pole")

    session.Step("the mesh is re-anchored under the moving observer, the path near it does not break")
    angle = 0.0
    for nextAngle in (4.0, 8.0, 12.0, 16.0):
        reanchors = Property("m_reanchorsCount")
        MoveCamera(nextAngle)

        def Moved():
            session.Expect(IsComplete(angle - 4.0, angle + 4.0), f"path near {angle} degrees broke while the mesh was rebuilt")
            return Property("m_reanchorsCount") > reanchors and Settled()

        session.Eventually(Moved, timeout=90, message=f"mesh was not re-anchored at {nextAngle} degrees")
        angle = nextAngle

        length = PathLength(angle - 5.0, angle + 5.0)
        expected = ArcLength(angle - 5.0, angle + 5.0)
        session.Expect(IsComplete(angle - 5.0, angle + 5.0) and expected - 1.0 < length < expected * 1.08,
                       f"path at {angle} degrees has length {length:.2f}, arc {expected:.2f}")

    session.Screenshot("main", "moved")

    session.Step("the path across the ridge goes through the tunnel")
    MoveCamera(RIDGE_ANGLE)
    session.Eventually(lambda: Property("m_reanchorsCount") >= 5 and Settled(), timeout=90, message="mesh was not re-anchored at the ridge")
    fromAngle = RIDGE_ANGLE - 5.0
    toAngle = RIDGE_ANGLE + 5.0
    length = PathLength(fromAngle, toAngle)
    expected = ArcLength(fromAngle, toAngle)
    session.Expect(IsComplete(fromAngle, toAngle) and expected - 1.0 < length < expected * 1.15,
                   f"path through the tunnel has length {length:.2f}, arc {expected:.2f}")

    shift = 10.0
    shiftedFrom = SurfacePoint(fromAngle, 0.8, shift)
    shiftedTo = SurfacePoint(toAngle, 0.8, shift)
    shifted = engine.Invoke(terrain, "GetPathLength", [AGENT, shiftedFrom, shiftedTo], component="NavigationSystem")["value"]
    detour = 2.0 * math.hypot(expected / 2.0, shift)
    session.Expect(engine.Invoke(terrain, "IsPathComplete", [AGENT, shiftedFrom, shiftedTo], component="NavigationSystem")["value"]
                   and expected + 3.0 < shifted < detour * 1.15,
                   f"path beside the tunnel has length {shifted:.2f}, through the tunnel {detour:.2f}")
    session.Screenshot("main", "ridge")

    engine.ExpectNoErrors()


AGENTS_SCENE = "Engine/ModuleTests/Navigation/agents.scene"
AGENT_STATUSES = ["Idle", "Moving", "Arrived", "Partial", "NoPath", "WaitingForNavMesh", "Unavailable"]


def Distance2D(a, b):
    return math.hypot(a["x"] - b["x"], a["z"] - b["z"])


class Agents:
    def __init__(self, engine):
        self.engine = engine

    def Id(self, name):
        return self.engine.Find(name=name)[0]["id"]

    def Status(self, agent):
        status = self.engine.GetProperty(agent, "m_status", component="NavAgent")
        return AGENT_STATUSES[status] if isinstance(status, int) else status

    def Mode(self, agent):
        return self.engine.GetProperty(agent, "m_currentMode", component="NavAgent")

    def Position(self, agent):
        return self.engine.GetProperty(agent, "m_translation", component="Transform")

    def SetDestination(self, agent, position):
        self.engine.Invoke(agent, "SetDestination", [position], component="NavAgent")


@scenario(timeout=420, tags=["engine", "navigation"], scene=AGENTS_SCENE)
def NavigationAgents(session):
    engine = session.Launch("main")
    engine.WaitFrames(30)
    agents = Agents(engine)

    terrain = agents.Id("Terrain")
    agent = agents.Id("Agent")
    player = agents.Id("Player")
    wall = agents.Id("Wall")

    west = Vector(-12.0, 10.0, 8.0)
    east = Vector(12.0, 10.0, 8.0)

    session.Step("tiles are built around the agents")
    session.Eventually(lambda: engine.Invoke(terrain, "IsPathComplete", [AGENT, west, east], component="NavigationSystem")["value"],
                       timeout=90, message="no complete path for the agent")

    def Walk(target, message, onTick=None, timeout=40):
        track = {"player": 1e9, "deviation": 0.0}
        agents.SetDestination(agent, target)

        def Arrived():
            position = agents.Position(agent)
            track["player"] = min(track["player"], Distance2D(position, agents.Position(player)))
            track["deviation"] = max(track["deviation"], abs(position["z"] - 8.0))
            if onTick:
                onTick(position)
            return agents.Status(agent) == "Arrived"

        session.Eventually(Arrived, timeout=timeout, message=message)
        position = agents.Position(agent)
        session.Expect(Distance2D(position, target) < 0.6, f"{message}: agent stopped at ({position['x']:.2f}, {position['z']:.2f})")
        return track

    session.Step("the agent walks past the standing player")
    track = Walk(east, "agent did not arrive past the player")
    session.Expect(track["player"] > 0.4 + 0.5 - 0.15, f"agent ran into the player, distance {track['player']:.2f}")
    session.Screenshot("main", "past_player")

    session.Step("a wall placed in front of the walking agent makes it go around")
    placed = {"value": False}

    def PlaceWall(position):
        if not placed["value"] and position["x"] < 6.0:
            engine.SetProperty(wall, "m_translation", Vector(-4.0, 11.0, 8.0), component="Transform")
            placed["value"] = True

    track = Walk(west, "agent did not arrive around the wall", PlaceWall)
    session.Expect(placed["value"] and track["deviation"] > 5.0, f"agent did not go around the wall, deviation {track['deviation']:.2f}")
    session.Screenshot("main", "wall")
    engine.SetProperty(wall, "m_translation", Vector(0.0, 11.0, 80.0), component="Transform")

    session.Step("a trench dug in front of the walking agent makes it go around")
    dug = {"value": False}

    def Dig(position):
        if not dug["value"] and position["x"] > -6.0:
            deformation = {"position": Vector(4.0, 10.0, 8.0), "strength": 12.0, "shape": "Box", "size": Vector(1.5, 5.0, 6.0), "isAdditive": False}
            engine.Invoke(terrain, "AddDeformation", [deformation], component="Terrain")
            dug["value"] = True

    track = Walk(east, "agent did not arrive around the trench", Dig)
    session.Expect(dug["value"] and track["deviation"] > 2.0, f"agent did not go around the trench, deviation {track['deviation']:.2f}")
    session.Screenshot("main", "trench")

    session.Step("agents of different size pass each other in the corridor")
    small = agents.Id("SmallAgent")
    large = agents.Id("LargeAgent")
    smallTarget = Vector(14.0, 10.0, 20.0)
    largeTarget = Vector(-14.0, 10.6, 20.0)
    agents.SetDestination(small, smallTarget)
    agents.SetDestination(large, largeTarget)
    session.Eventually(lambda: agents.Status(small) == "Arrived" and agents.Status(large) == "Arrived", timeout=60,
                       message="agents did not pass each other in the corridor")
    session.Expect(Distance2D(agents.Position(small), smallTarget) < 0.6 and Distance2D(agents.Position(large), largeTarget) < 0.6,
                   "agents stopped away from their targets")
    session.Screenshot("main", "corridor")

    session.Step("the agent picks the cheapest mode: fast large in the open, slow small through the narrow door")
    modes = agents.Id("ModesAgent")
    openTarget = Vector(-22.0, 10.0, -10.0)
    agents.SetDestination(modes, openTarget)
    session.Eventually(lambda: agents.Status(modes) == "Arrived", timeout=30, message="modes agent did not arrive in the open")
    session.Expect(agents.Mode(modes) == 0, f"modes agent walks in mode {agents.Mode(modes)} in the open instead of the fast one")

    fenceTarget = Vector(0.0, 10.0, -20.0)
    agents.SetDestination(modes, fenceTarget)
    session.Eventually(lambda: agents.Status(modes) == "Arrived", timeout=60, message="modes agent did not get through the door")
    session.Expect(agents.Mode(modes) == 1 and Distance2D(agents.Position(modes), fenceTarget) < 0.6,
                   f"modes agent is in mode {agents.Mode(modes)} inside the fence")
    session.Screenshot("main", "modes")

    engine.ExpectNoErrors()


@scenario(timeout=300, tags=["engine", "navigation"], scene=SPHERE_SCENE)
def NavigationSphereAgent(session):
    engine = session.Launch("main")
    engine.WaitFrames(30)
    agents = Agents(engine)

    terrain = agents.Id("Terrain")
    agent = agents.Id("Agent")
    target = SurfacePoint(6.0, 0.8)

    session.Step("tiles are built around the pole")
    session.Eventually(lambda: engine.Invoke(terrain, "IsPathComplete", [AGENT, SurfacePoint(0.0, 0.8), target],
                                             component="NavigationSystem")["value"], timeout=120, message="no complete path over the planet")

    session.Step("the agent walks along the curved surface with the up direction of the planet")
    agents.SetDestination(agent, target)
    session.Eventually(lambda: agents.Status(agent) == "Arrived", timeout=40, message="agent did not arrive on the planet")

    position = agents.Position(agent)
    up = engine.Invoke(agent, "GetUpDirection", [], component="CharacterController")["value"]
    radius = math.sqrt(position["x"] ** 2 + position["y"] ** 2 + position["z"] ** 2)
    radial = [position["x"] / radius, position["y"] / radius, position["z"] / radius]
    alignment = radial[0] * up["x"] + radial[1] * up["y"] + radial[2] * up["z"]
    session.Expect(math.dist([position["x"], position["y"], position["z"]], [target["x"], target["y"], target["z"]]) < 1.5,
                   f"agent stopped at ({position['x']:.2f}, {position['y']:.2f}, {position['z']:.2f})")
    session.Expect(alignment > 0.999, f"controller up is not radial: dot {alignment:.4f}")
    grounded = engine.Invoke(agent, "IsGrounded", [], component="CharacterController")["value"]
    session.Expect(grounded and abs(radius - PLANET_RADIUS) < 1.5, f"agent is not standing on the planet: grounded {grounded}, radius {radius:.2f}")
    session.Screenshot("main", "agent")

    engine.ExpectNoErrors()

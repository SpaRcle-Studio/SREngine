import json
import os
import sys


def GetTempDirectory():
    """The same folder as SR_PLATFORM_NS::GetTempDirectory in the engine"""
    if sys.platform == "win32":
        import ctypes
        buffer = ctypes.create_unicode_buffer(261)
        length = ctypes.windll.kernel32.GetTempPathW(261, buffer)
        return buffer.value if 0 < length <= 260 else "C:/Windows/Temp"
    return os.environ.get("TMPDIR") or "/tmp"


def GetDiscoveryDirectory():
    """Every engine with --automation-port and without --automation-file writes <pid>.json here"""
    return os.path.join(GetTempDirectory(), "SREngine-Automation")


def IsProcessAlive(pid):
    if sys.platform == "win32":
        import ctypes
        processQueryLimitedInformation = 0x1000
        stillActive = 259
        kernel = ctypes.windll.kernel32
        handle = kernel.OpenProcess(processQueryLimitedInformation, False, pid)
        if not handle:
            return False
        try:
            code = ctypes.c_ulong()
            return bool(kernel.GetExitCodeProcess(handle, ctypes.byref(code))) and code.value == stillActive
        finally:
            kernel.CloseHandle(handle)

    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


def ReadDiscoveryFile(path):
    try:
        with open(path, "r", encoding="utf-8") as file:
            return json.load(file)
    except (OSError, ValueError):
        return None


def ListInstances():
    """Running engines with automation, newest first. Files of dead processes (crash) are removed"""
    directory = GetDiscoveryDirectory()
    if not os.path.isdir(directory):
        return []

    instances = []
    for name in os.listdir(directory):
        # <pid>.json of engines started by hand, launch-<id>.json of Engine.Launch; the pid is inside
        if not name.endswith(".json"):
            continue

        path = os.path.join(directory, name)
        instance = ReadDiscoveryFile(path)
        if not instance or not IsProcessAlive(instance.get("pid", 0)):
            try:
                os.remove(path)
            except OSError:
                pass
            continue

        instance["modified"] = os.path.getmtime(path)
        instances.append(instance)

    instances.sort(key=lambda instance: instance["modified"], reverse=True)
    return instances


def FindInstance(pid=None, mode=None):
    """Instance by pid, otherwise the newest one (of the given mode: "editor" or "game")"""
    for instance in ListInstances():
        if pid is not None and instance.get("pid") != pid:
            continue
        if mode is not None and instance.get("mode") != mode:
            continue
        return instance
    return None

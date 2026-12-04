#
# Created by Monika on 04.12.2026.
#
# Resolves the build directory the user currently works with: the CMake profile of the run configuration
# selected in CLion (.idea/workspace.xml), otherwise the first enabled CLion profile, otherwise the debug directory.

import os
import subprocess
import xml.etree.ElementTree as ElementTree

ROOT_DIRECTORY = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DEFAULT_BUILD_DIRECTORIES = {
    "debug": "cmake-build-debug-visual-studio",
    "release": "cmake-build-release-visual-studio",
    "release-monolithic": "cmake-build-release-monolithic",
}

WORKSPACE_PATH = os.path.join(ROOT_DIRECTORY, ".idea", "workspace.xml")

BUILD_PROCESS_NAMES = ("ninja.exe", "cmake.exe", "msbuild.exe", "cl.exe", "link.exe")


def HasCache(directory):
    return os.path.isfile(os.path.join(directory, "CMakeCache.txt"))


def ResolveDirectory(directory):
    directory = directory.replace("$PROJECT_DIR$", ROOT_DIRECTORY)
    return os.path.normpath(os.path.join(ROOT_DIRECTORY, directory))


def ReadClionProfiles(root):
    profiles = []
    for component in root.iter("component"):
        if component.get("name") != "CMakeSettings":
            continue

        for configuration in component.iter("configuration"):
            name = configuration.get("PROFILE_NAME")
            if not name:
                continue

            directory = configuration.get("GENERATION_DIR") or f"cmake-build-{name.lower()}"
            profiles.append({
                "name": name,
                "directory": ResolveDirectory(directory),
                "enabled": configuration.get("ENABLED", "true") != "false",
            })

    return profiles


def ReadSelectedProfileName(root):
    for component in root.iter("component"):
        if component.get("name") != "RunManager":
            continue

        selected = component.get("selected") or ""
        selectedName = selected.split(".", 1)[1] if selected.startswith("CMake Application.") else None

        fallbackProfile = None
        for configuration in component.findall("configuration"):
            if configuration.get("type") != "CMakeRunConfiguration":
                continue

            if selectedName and configuration.get("name") == selectedName:
                return configuration.get("CONFIG_NAME")

            if configuration.get("TARGET_NAME") == "SREngine" and fallbackProfile is None:
                fallbackProfile = configuration.get("CONFIG_NAME")

        return fallbackProfile

    return None


def FindUserBuildDirectory():
    """Returns (absolute build directory, description of where it came from)."""
    if os.path.isfile(WORKSPACE_PATH):
        try:
            root = ElementTree.parse(WORKSPACE_PATH).getroot()
        except ElementTree.ParseError:
            root = None

        if root is not None:
            profiles = ReadClionProfiles(root)
            selectedName = ReadSelectedProfileName(root)

            for profile in profiles:
                if profile["name"] == selectedName and HasCache(profile["directory"]):
                    return profile["directory"], f"CLion profile '{profile['name']}' of the selected run configuration"

            for profile in profiles:
                if profile["enabled"] and HasCache(profile["directory"]):
                    return profile["directory"], f"first enabled CLion profile '{profile['name']}'"

    return os.path.join(ROOT_DIRECTORY, DEFAULT_BUILD_DIRECTORIES["debug"]), "default debug directory"


def GetBuildDirectory(config, directory):
    if directory:
        return os.path.join(ROOT_DIRECTORY, directory), "--dir"

    if config == "auto":
        return FindUserBuildDirectory()

    return os.path.join(ROOT_DIRECTORY, DEFAULT_BUILD_DIRECTORIES[config]), f"--config {config}"


def FindRunningBuildProcesses():
    if os.name != "nt":
        return []

    result = subprocess.run(["tasklist", "/FO", "CSV", "/NH"], capture_output=True)
    names = set()
    for line in result.stdout.decode("utf-8", errors="replace").splitlines():
        name = line.split(",", 1)[0].strip('"').lower()
        if name in BUILD_PROCESS_NAMES:
            names.add(name)

    return sorted(names)

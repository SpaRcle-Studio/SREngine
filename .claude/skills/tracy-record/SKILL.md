---
name: tracy-record
description: Record a Tracy capture of SREngine without the user — launches the game through Automation, drives a repeatable route with virtual input and saves a .tracy file, also before/after captures of a change. Use to measure an optimization, to get a capture when the user gave none, or when the user asks to record/profile. Analysis of the capture is the tracy skill.
argument-hint: "[name] [project and scene] [route or what to measure]"
---

Arguments: `$ARGUMENTS`.

The user allowed recording through this script. Do not run `tracy-profiler` or `tracy-capture` directly.

## 1. Record

Build first (`/build`) if sources changed. From the repo root, foreground with `timeout: 600000` (a capture takes about a minute):
```
python .claude/scripts/tracy_record.py <name> --project C:/Work/SREngineProjects/Voidworks/.srproject --scene Voidworks/Scenes/Planet.scene --command "host 27658" --ready-flag player.spawned [--settle 15] [--route "<steps>"] [--size 1280x720] [--show]
```
- Result: `%TEMP%\srengine-tracy\captures\<name>.tracy`, `<name>.png` (last frame), `<name>_logs\`. The same name overwrites. The executable is the one of the user's current configuration; `--config` only if asked.
- `--startup S` records from the launch of the engine for S seconds plus the route: loading of resources and scenes is not in a usual capture.
- `--render-settings '{"antiAliasing": "TAA"}'` applies graphics settings through Automation before settling (not saved to the user file, reverted on exit) — for comparing render modes without editing the user settings.
- The script uses its own Tracy port, so a running engine or profiler of the user is not touched, but it loads the machine: if the user has the engine open, say that the numbers are noisy.
- Route steps (`wait`, `turn`, `look`, `hold`, `release`, `key`, `console`, `python`) are described at the top of the script. `python FILE` runs a file with `engine` in scope (objects, components, method calls through Automation); its time is not in the estimated capture length, so add a `wait` after it. The default route stands, turns around and runs: standing shows the cost of updates, turning — of command buffer rebuilds. Another situation (buildings, items, weather) — game console commands before or inside the route.
- `WARNING: ... the capture ended before it` — the capture does not cover the route, record again.
- GPU zones need `<VulkanTracy Value="true"/>` in `Resources/Engine/Configs/Features.xml`: ask the user before changing it, restore it afterwards.

## 2. Check that the capture measures the right thing

Before reading the numbers look at `<name>.png` and at the call counts in the report: zones of the measured situation must be there (for camera movement — `SetDirty <- UpdateFrustumCulling`, `Build render` in most frames). A capture of a standing camera looks normal but says nothing about rebuilds.

## 3. Before/after

- Record "before" BEFORE editing the code, with the same route, twice: the difference between the two is the noise. After the change record twice too and compare with `/tracy --compare`. A delta within the noise is not a result.
- If the code is already changed, "before" needs a temporary revert of own changes only:
  1. in the scratchpad: `git diff --binary` of own files (separately for submodules, `Engine/libs/Graphics` is one), a tar of these files and their `sha256sum`;
  2. `git apply -R`, build, record;
  3. unpack the tar, check every hash, `touch` the files, build again.
  Never use `git stash`/`checkout`/`reset` for this, and stop if a file also has changes of the user.
- Files included into `Engine/libs/Graphics/cxx/Graphics.cxx` (`VulkanPipeline.cpp`, ...) are rebuilt only after a `touch` of `Graphics.cxx` — in both directions.

## 4. Limits

- Frame time is capped by the frame limiter: compare zones (ms/frame, ms/call), not FPS.
- Hitches of a real play session and situations that cannot be scripted still need a capture from the user.

Report: what was recorded (route, configuration, frames), noise, paths of the captures; analysis — by the `tracy` skill.

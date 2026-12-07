---
name: scenario
description: Run SREngine Automation scenario tests (engine CI/Automation/scenarios or a game's Tests/Scenarios) — launches engines, drives them through the Automation server, writes report.json/junit.xml with logs and screenshots. Use to verify gameplay or engine behaviour end to end after a build, and whenever the user asks to run scenarios.
argument-hint: "[path to scenarios] [--filter text] [--tag name] [--layout offscreen|grid|headless]"
---

Arguments: `$ARGUMENTS` (default: the engine scenarios `CI/Automation/scenarios`).

1. Build first (`/build`) if engine sources changed: scenarios run the newest built `SREngine*.exe` (`--build`/`--exe` to choose).
2. Run from the repo root in the background (`run_in_background`), output into the scratchpad:
   ```
   python CI/Automation/run_scenarios.py <files or directories> [--filter text] [--tag name] [--layout offscreen|grid|headless] --output <scratchpad>/scenarios_<name>
   ```
   - Default layout `offscreen` puts windows outside the screen: rendering and screenshots work, the user's screen is free. `grid` only when the user wants to watch; `headless` has no rendering (no screenshots, scripts and the game clock may not run).
   - `--list` prints the scenarios without running them.
   - Game scenarios live in the game project, e.g. `C:/Work/SREngineProjects/Voidworks/Tests/Scenarios`.
3. Read the summary lines; for a failure open `<output>/report.json` (message, traceback, steps) and its artifacts: `<scenario>/<engine>/srengine_*.log` (grep around the step marks `scenario step:`), `console.txt`, failure screenshots (`*_failure.png`, `*_timeout.png` — view them), crash dumps `SREngine-crash-<pid>.dmp` (`/crash-dump`).
4. A scenario fails on any error or assert in an engine log unless it sets `session.allowErrors = True`: an unrelated error there is still a finding to report.
5. Writing scenarios: `@scenario(timeout, tags, project, scene)` functions taking a `Session` (`Launch`, `Step`, `Expect`, `Eventually`, `Screenshot`); engine methods are in `CI/Automation/srengine_automation/engine.py`. Wait on game flags (`WaitFlag`) or polled state (`Eventually`), never on fixed sleeps. Details — `.claude/docs/Automation.md`.
6. Report: command, passed/failed, causes of failures with the log lines or screenshots, artifact path.

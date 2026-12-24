---
name: run
description: Run the built SREngine executable of the user's current configuration (the profile selected in CLion, usually Debug) — unit tests in headless mode by default, or with given arguments. Use after a successful build when the change affects runtime behaviour covered by tests, and whenever the user asks to run tests or the engine.
argument-hint: "[auto|debug|release|release-monolithic] [tests | -- <engine arguments>]"
---

Arguments: `$ARGUMENTS` (default: `auto` — the user's current configuration, unit tests).

1. Run only through the script, from the repo root, in the background (`run_in_background`):
   ```
   python .claude/scripts/run.py [--config auto|debug|release|release-monolithic] [--timeout <seconds>] [-- <engine arguments>]
   ```
   - `--config auto` (default) picks the same build directory as `/build`; pass another configuration only if the user asked for it.
   - Without engine arguments it runs `--unit-tests --headless`, the same as CI (`.github/workflows/WindowsTestsCI.yml`): exit code 0 = success.
   - Engine CLI (`Utils/Common/CLIManager.h`): flags `--unit-tests`, `--continue-after-tests`, `--headless`, `--validation`, `--error-warn-as-assert`, `--disable-editor`, `--no-gpu-assist`; options `--resources <dir>`, `--log-dir <dir>`, `--run-scene <scene>` (path from `Resources`), `--window-rect x,y,width,height` (main window geometry; the saved user geometry is neither applied nor overwritten); the first non-option argument is a project file.
   - Run the editor with a window (`--editor`) only if the user asked for exactly that; it does not exit by itself — use a short `--timeout` or tell the user to close it.
   - Do not run the exe directly or with your own scripts: the timeout and the log summary are in the script.
2. If sources changed after the last build, build first (`/build`), otherwise the tests check old code.
3. When it finishes, read the summary in the task output. Details: `<build dir>/claude-run.log` and the engine log — the newest `%LOCALAPPDATA%\SpaRcle-Studio\SREngine\Logs\srengine_*.log` — grep around the errors or use `/log`, do not read them whole.
4. Success for tests, as in CI: exit code 0, `TestManager::RunAll() : all tests finished!`, `EngineRuntimeSmokeTest::Run() : launcher initialized successfully.` and `Debugger has been stopped with no errors and warnings!`. The last check, `TestManager::CheckLogIsClean()`, fails the run if anything wrote an error or a warning to the log, even when every test passed: fix the cause, do not lower the log level. A negative test that expects errors (invalid input must be rejected) wraps the call in `SR_UTILS_NS::DebugExpectedErrorsScope`: errors and warnings of that thread are written as `[Log] [Expected]` and not counted.
   A new test class (`ITestController`) runs only if it is listed in `Resources/Engine/ModuleTests/TestManagerAsset.sras` (the file uses CRLF line endings): check that `running test '<Name>'` is in the log.
5. Report: command, exit code, test results (success/error/skipped), failed tests with the cause. Fix failures caused by changes of this session; report the others with the likely cause.

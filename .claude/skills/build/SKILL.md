---
name: build
description: Build SREngine in the user's current configuration (the profile selected in CLion, usually Debug) — CMake reconfigure with codegen, then the engine build — and fix errors caused by own changes. Use after changing C++ code, reflection tags or CMake files to verify the changes, and whenever the user asks to build.
argument-hint: "[auto|debug|release|release-monolithic] [--target <target>|all] [--no-configure|--force-configure] [--clean-pch]"
---

Arguments: `$ARGUMENTS` (default: `auto` — the user's current configuration, target `SREngine`, with configure).

1. Run the build only through the script, from the repo root, in the background (`run_in_background`) — it takes minutes:
   ```
   python .claude/scripts/build.py [--config auto|debug|release|release-monolithic] [--dir <build dir>] [--target <target>|all] [--no-configure|--force-configure] [--keep-going] [--clean-pch]
   ```
   - `--config auto` (default) takes the build directory of the CMake profile of the run configuration selected in CLion (`.idea/workspace.xml`), otherwise the first enabled profile, otherwise `cmake-build-debug-visual-studio`. Pass another configuration only if the user asked for it: building a directory the user does not use wastes minutes and does not verify what they run.
   - The script reconfigures CMake (this runs `CI/scripts/codegen.py`) and runs `cmake --build` of an existing build directory inside the MSVC environment. Reconfigure is skipped automatically when, since its last configure, no engine file was added or removed and no header, `srinc.json`, codegen config or `CI/scripts` file changed; CMake file changes make ninja reconfigure by itself. `--force-configure` runs it anyway.
   - Build directories: `debug` → `cmake-build-debug-visual-studio`, `release` → `cmake-build-release-visual-studio` (modular), `release-monolithic` → `cmake-build-release-monolithic` (single exe, writes a linker `.map` next to it in `Bin/`). Any other existing directory — `--dir`.
   - Do not compile single files, call `cl`/`ninja`/`cmake` directly or write your own build scripts: codegen and dependencies are skipped that way.
   - Target `SREngine` is the engine executable with all its modules. Use `all` only if asked: it also builds script modules from `Resources/CMakeLists.txt`, which the editor regenerates at runtime and which may be stale.
   - Exit code 3 means another build (ninja/cmake/cl) is already running, usually from the IDE: do not retry in a loop, tell the user and continue when they say so.
2. When it finishes, read the summary in the task output; open `<build dir>/claude-build.log` only around the reported errors (grep, not the whole file). Compiler messages may be in Russian (no English language pack) — the script decodes them from the OEM code page.
3. Stale precompiled headers: errors like `C2039`/`C3861`/`C2511` ("is not a member", "identifier not found") for declarations that do exist in the headers, or `C1083` on `cmake_pch.cxx.pch`, mean the PCH was not rebuilt (often in a build directory that was not used for a while). The script prints a hint; rerun with `--no-configure --clean-pch`. Never delete only `.pch` by hand: it is a byproduct of `cmake_pch.cxx.obj`, ninja will not regenerate it.
4. Errors caused by changes of this session — fix them and rebuild. Errors in code you did not touch — do not fix, report them with `file:line` and the likely cause.
5. Report: build directory, configuration, OK/FAILED, what was fixed, what remains.

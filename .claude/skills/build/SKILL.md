---
name: build
description: Build SREngine ONLY when the user explicitly asks to build/compile the engine in this message (e.g. "собери движок", "build debug") — CMake reconfigure with codegen, then the engine build — and fix errors caused by own changes. Never use it on your own initiative to verify changes.
argument-hint: "[debug|release|release-monolithic] [--target <target>|all] [--no-configure] [--clean-pch]"
---

The user explicitly asked to build. Arguments: `$ARGUMENTS` (default: `debug`, target `SREngine`, with configure).

1. Run the build only through the script, from the repo root, in the background (`run_in_background`) — it takes minutes:
   ```
   python .claude/scripts/build.py --config <debug|release|release-monolithic> [--dir <build dir>] [--target <target>|all] [--no-configure] [--keep-going] [--clean-pch]
   ```
   - The script reconfigures CMake (this runs `CI/scripts/codegen.py`) and runs `cmake --build` of an existing build directory inside the MSVC environment.
   - Build directories: `debug` → `cmake-build-debug-visual-studio`, `release` → `cmake-build-release-visual-studio` (modular), `release-monolithic` → `cmake-build-release-monolithic` (single exe, writes a linker `.map` next to it in `Bin/`). Any other existing directory — `--dir`.
   - Do not compile single files, call `cl`/`ninja`/`cmake` directly or write your own build scripts: codegen and dependencies are skipped that way.
   - Skip configure (`--no-configure`) only if the user asked for it or when rebuilding after your own fixes without new `cpp`/reflection/CMake changes.
   - Target `SREngine` is the engine executable with all its modules. Use `all` only if asked: it also builds script modules from `Resources/CMakeLists.txt`, which the editor regenerates at runtime and which may be stale.
2. When it finishes, read the summary in the task output; open `<build dir>/claude-build.log` only around the reported errors (grep, not the whole file). Compiler messages may be in Russian (no English language pack) — the script decodes them from the OEM code page.
3. Stale precompiled headers: errors like `C2039`/`C3861`/`C2511` ("is not a member", "identifier not found") for declarations that do exist in the headers, or `C1083` on `cmake_pch.cxx.pch`, mean the PCH was not rebuilt (often in a build directory that was not used for a while). The script prints a hint; rerun with `--no-configure --clean-pch`. Never delete only `.pch` by hand: it is a byproduct of `cmake_pch.cxx.obj`, ninja will not regenerate it.
4. Errors caused by changes of this session — fix them and rebuild (with `--no-configure` if no `cpp`/reflection/CMake changes). Errors in code you did not touch — do not fix, report them with `file:line` and the likely cause.
5. Report: build directory, configuration, OK/FAILED, what was fixed, what remains.

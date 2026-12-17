---
name: crash-dump
description: Analyze a Windows crash dump (.dmp) of SREngine — exception, faulting thread, call stack mapped to engine functions through .map/.pdb — and find the cause in the code. Use when the engine crashed or hung on exit and a dump exists, or the user gives a .dmp file.
argument-hint: "[<dump.dmp>] [--binary <crashed exe>] [--map <file.map>] [--symbols <pdb dir>]"
---

The user wants a crash analyzed. Arguments: `$ARGUMENTS`.

The script (and the `cdb.exe` it may start) only reads the dump. If the dump is not enough, reproduce the crash with `/run` or a scenario (`/scenario`); ask the user for a reproduction only when it cannot be scripted.

## 1. Where the dumps are

- `%LOCALAPPDATA%\SpaRcle-Studio\SREngine\Logs\SREngine-crash-<pid>.dmp` — written by the engine handler (`SRCustomExceptionHandler` / vectored handler for heap corruption in `PlatformWindows.cpp`) next to the logs; the log of the same process is `srengine_<date>_<time>_<pid>.log` with the same `<pid>`, and it ends with a `[Crash]` block.
- `%LOCALAPPDATA%\CrashDumps\<exe>.<pid>.dmp` — written by Windows Error Reporting when the engine handler did not run (very early or fail-fast crashes, old builds).
- `%TEMP%\SREngine-crash-<pid>.dmp` — engine handler before the logger was initialized.

Without arguments the script takes the newest of them. Check that the dump time matches the crash the user means (compare with the end of the `srengine_*_<pid>.log` of that pid).

## 2. Run

From the repo root, foreground, `timeout: 300000`:
```
python -I .claude/scripts/crash_dump.py [<dump.dmp>] [--binary <crashed exe>] [--map <file.map>] [--symbols <pdb dir>] [--all-threads]
```
Prints the exception (code, thread name, module+offset), a stack scan of the faulting thread and with `--all-threads` the current instruction of every thread. If a matching `.pdb` exists (engine binaries are usually linked without `/DEBUG`, so normally there is none) it also prints the real `cdb` stack.

Symbolization of engine modules (`SREngine*.exe`, `Utils.dll`, `Graphics.dll`, ...):
- exact — a `.map` whose `Timestamp` equals the module timestamp in the dump: next to the crashed binary, in `cmake-build-*/Bin`, or `--map`;
- `~` guess — no exact map: machine code around each address of the crashed binary is searched in a binary that has a map (newest `cmake-build-*/Bin/SREngine*.exe` + `.map`). Works when both are built from close sources; `votes 1` is weak, consecutive frames that form a plausible call chain are what counts. A guess needs the crashed binary on disk (`--binary` if it was moved).
- A `.map` is produced by the `release-monolithic` build (`/build release-monolithic`). CI builds (`SR_CI_BUILD`, `dev` channel, exported/repacked by the editor) have no map and no pdb — use the guess mode.

## 3. Reading the result

- The stack scan is heuristic: it lists values on the stack that point into code right after a call instruction. Old frames and stale return addresses can appear; read it bottom-up (`mainCRTStartup` → ... → top) and keep frames that form a chain. Unmatched engine frames between matched ones are usually inlined wrappers.
- `0xC0000374 HEAP_CORRUPTION` — the stack shows the free/alloc that noticed the damage, not the write that caused it. Look at the owner of the freed memory: double free, use of an object after `delete`, uninitialized pointer members (`= default` constructor of a union/raw pointer), copies that share an owning raw pointer, and data races (a singleton or container used from the Engine/render thread and the main thread without a lock).
- `0xC0000005 ACCESS_VIOLATION` — read/write address near 0 is a null member access; a high garbage address is a dangling or uninitialized pointer.
- `0xC0000409` — fail-fast: `abort`, `std::terminate`, stack cookie, `__fastfail`.
- A crash on exit: compare the order in `ShutdownApplication()` (`Engine/src/Engine/EntryPoint.cpp`) and `SingletonManager::DestroyAll()` — the logger is stopped after singletons are destroyed, so before the engine flush-on-crash lines could be missing from the log.
- Map the functions to code with Grep, read the owner class, then fix like any other bug (minimal change, rules of CLAUDE.md) and verify it by repeating the scenario (`/run`, `/scenario`); if it cannot be scripted, say that the fix is not verified until the user reproduces it.

## 4. Report

Dump path and time, exception and thread, the reconstructed chain (mark guesses), the cause in code with `file:line`, the fix or what is still needed (a matching `.map`/`.pdb`, a dump from a newer build).

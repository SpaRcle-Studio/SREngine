---
name: log
description: Analyze the last SREngine run log (errors, warnings, crashes) and return only the relevant findings. Use when the engine misbehaved or a run failed and the cause is not in the script output; for one known message use grep.
argument-hint: "[what to look for, e.g. terrain, shader name, crash]"
context: fork
agent: log-analyst
---

Analyze the log of the last SREngine run: the newest `%LOCALAPPDATA%\SpaRcle-Studio\SREngine\Logs\srengine_<date>_<time>_<pid>.log` (one file per process run; not the one in the build `Bin`).

Focus: $ARGUMENTS (if empty: all errors, asserts, crashes and repeated warnings).

---
name: automation-notes
description: Non-obvious constraints of SREngine Automation (command server, Python client, MCP server, scenario tests). Use before changing Automation code, adding commands or writing scenarios.
user-invocable: false
paths:
  - Engine/**/Engine/Automation/**
  - CI/Automation/**
  - .claude/mcp/**
  - "**/Tests/Scenarios/**"
---

Before editing, read [.claude/docs/Automation.md](../../docs/Automation.md) in full. Running scenarios — the `scenario` skill.

New non-obvious findings go into `.claude/docs/Automation.md`, not here, following the notes rules in CLAUDE.md.

---
name: render-notes
description: Non-obvious constraints of SREngine rendering (RenderQueue, buffers, srptech pipeline, G-buffer, low-res passes, particles, post effects). Use before changing Graphics render code, passes or pipelines.
user-invocable: false
paths:
  - Engine/libs/Graphics/**/Pass/**
  - Engine/libs/Graphics/**/Pipeline/**
  - Engine/libs/Graphics/**/Render/**
  - Engine/libs/Graphics/**/PostProcess/**
  - Engine/libs/Graphics/**/Particles/**
  - "**/*.srptech"
---

Before editing, read [.claude/docs/Render.md](../../docs/Render.md) in full. Sky, atmosphere, clouds, fog, lights or world shape — [.claude/docs/Sky.md](../../docs/Sky.md).

New non-obvious findings go into these files, not here, following the notes rules in CLAUDE.md.

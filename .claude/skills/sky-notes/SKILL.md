---
name: sky-notes
description: Non-obvious constraints of SREngine world shape, floating origin, sky, atmosphere, volumetric clouds and fog, lights and celestial bodies. Use before changing this code or its shaders.
user-invocable: false
paths:
  - Engine/libs/Utils/**/World/**
  - Engine/libs/Graphics/**/Lighting/**
  - Engine/libs/Graphics/**/Clouds/**
  - Engine/libs/Graphics/**/Fog/**
  - Engine/libs/Graphics/**/SkyBodies*
  - Resources/Engine/Shaders/Common/atmosphere*
  - Resources/Engine/Shaders/Common/clouds*
  - Resources/Engine/Shaders/Common/fog*
  - Resources/Engine/Shaders/Common/world-shape*
  - Resources/Engine/Shaders/Volumetrics/**
  - Resources/Engine/Shaders/skybox*
---

Before editing, read [.claude/docs/Sky.md](../../docs/Sky.md) in full. Passes, G-buffer and low-res buffers — [.claude/docs/Render.md](../../docs/Render.md); shader pitfalls — [.claude/docs/Shaders.md](../../docs/Shaders.md).

New non-obvious findings go into these files, not here, following the notes rules in CLAUDE.md.

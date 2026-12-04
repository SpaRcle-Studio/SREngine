---
name: terrain-notes
description: Non-obvious constraints of SREngine terrain (LOD octree chunks, marching cubes, deformations) and its surface (grass, scatter). Use before changing terrain, grass or scatter code or shaders.
user-invocable: false
paths:
  - Engine/**/World/Terrain*
  - Resources/Engine/Shaders/MarchingCubes/**
  - Resources/Engine/Shaders/terrain*
  - Resources/Engine/Shaders/Common/terrain*
  - Resources/Engine/Prefabs/Terrain.prefab
---

Before editing, read [.claude/docs/Terrain.md](../../docs/Terrain.md) in full. Grass or scatter (`TerrainGrass*`, `TerrainScatter*`, grass shaders) — also [.claude/docs/TerrainSurface.md](../../docs/TerrainSurface.md). Shader changes also need [.claude/docs/Shaders.md](../../docs/Shaders.md).

New non-obvious findings go into these files, not here, following the notes rules in CLAUDE.md.

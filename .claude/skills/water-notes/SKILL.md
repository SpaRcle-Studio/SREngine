---
name: water-notes
description: Non-obvious constraints of SREngine water (WaterSystem, flooding, simulation, finite lakes, block meshes, buoyancy, splashes, water surface and underwater shaders). Use before changing water code or shaders.
user-invocable: false
paths:
  - Engine/**/World/Water*
  - Engine/**/Tests/WaterTests*
  - Resources/Engine/Shaders/Water/**
  - Resources/Engine/Shaders/Common/water*
---

The notes are [.claude/docs/Water.md](../../docs/Water.md). The file is large: list its sections (`grep -n '^## '`), then before editing read in full «Данные» and every section the change touches:

- filling, lakes — «Заливка», «Водоёмы конечного объёма»;
- simulation, worker thread, saves — «Симуляция», «Хранение и сохранение»;
- block meshes — «Меш блоков симуляции», «Поверхность»;
- flow, buoyancy, splashes, drops — «Течение, тела и брызги»;
- density queries — «Запросы плотности»;
- surface and underwater shaders — «Поверхность», «Под водой», and [.claude/docs/Shaders.md](../../docs/Shaders.md).

A change across several of these areas needs the whole file. Terrain density and edits — [.claude/docs/Terrain.md](../../docs/Terrain.md).

New non-obvious findings go into `.claude/docs/Water.md`, not here, following the notes rules in CLAUDE.md.

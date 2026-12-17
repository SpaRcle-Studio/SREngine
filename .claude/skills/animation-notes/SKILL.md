---
name: animation-notes
description: Non-obvious constraints of SREngine animations (Animator, animation graph, state machine, clips, poses, retarget, animator editor). Use before changing animation code.
user-invocable: false
paths:
  - Engine/libs/Graphics/**/Animations/**
  - Engine/libs/Utils/**/Animations/**
  - Engine/**/AnimationEditor/**
  - Engine/**/FluxEditor/AnimatorStateMachine*
  - "**/*.animator"
  - "**/*.animation"
---

The notes are [.claude/docs/Animation.md](../../docs/Animation.md). The file is large: list its sections (`grep -n '^## '`), then before editing read in full «Определение и экземпляр» and every section the change touches:

- pose graph, nodes, parameters — «Граф позы», «Параметры», «Источники: файл или встроенные данные»;
- state machine, transitions — «Стейт-машина»;
- clips, keys, events, root motion — both «Клипы» sections, for the editor window also «Окно Animation (редактор клипа)»;
- poses — «Поза», «Граф позы»; retarget, skeletons — «Клипы», «Поза».

A change across several of these areas needs the whole file. The graph editor and compiler are shared with Flux — [.claude/docs/Flux.md](../../docs/Flux.md).

New non-obvious findings go into this file, not here, following the notes rules in CLAUDE.md.

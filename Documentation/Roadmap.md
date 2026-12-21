# SpaRcle Engine Roadmap

SpaRcle Engine grows in two directions at once: as the foundation for our own games and as an engine other developers
can build their games with. Every release moves both forward.

*Updated: December 2026, after the 1.0.0 release.*

[Русская версия](Roadmap.ru.md)

=== "Plan"
    ## How we plan

    - **A minor release every 2–3 months**: 1.1, 1.2, 1.3 and so on. Patch releases (1.1.1) only fix bugs.
    - **2–3 themes per release**: one comes from the needs of a game in development, another makes the engine easier to
      use for other developers, plus fixes.
    - **A release is never delayed for a feature.** Whatever is not ready by the release date moves to the next one.
    - **Only the next two releases are planned in detail.** Everything further out is a direction and may change.
    - Changes that break the scripting API or project files are listed in the changelog of the release that makes them.

    ## 1.1 — First Steps (Q1 2027)

    - **Documentation for new users**: installation, the first project, the first scene and the first script, step by
      step.
    - **Scripting reference**: an AngelScript API reference generated from the engine's reflection, so it always matches
      the build.
    - **Project template**: a new project starts with a playable scene, a camera, a character and UI.
    - **AI navigation**: pathfinding and movement of AI agents on procedural and spherical terrain, network ownership of
      AI-controlled characters.
    - **HDR output**.

    ## 1.2 — Seasons (Q2 2027)

    - **Winter world**: snow cover on terrain and objects, ice on water, seasonal states of grass and plants.
    - **Weather settings** for volumetric clouds and fog.
    - **Networked water**: water simulation in multiplayer games.
    - **Sample projects**: terrain, UI, animation and a multiplayer game in small working samples.
    - **Flux documentation**: a visual scripting guide and a node reference.

    ## Later in 2027 (direction)

    - **Mechanisms**: joints and constraints in physics, vehicles move from experimental to supported.
    - **Scripting API stability**: a version for the scripting API, deprecation warnings at least one minor release
      before removal.
    - **Content tools**: custom terrain materials, texture atlas packing, keyframe animation and its editor.
    - **Multithreaded rendering**.
    - **Editor usability**: a pass over the most common workflows based on user feedback.

    ## Long-term directions

    - An editor built on the engine's own UI system instead of Dear ImGui.
    - C++ plugins and static linking of C++ scripts.
    - Light probes, area lights and shadow map caching for local lights.
    - A dedicated server.
    - Platforms: Flatpak, Meta Quest VR.
    - Not planned in the near future: macOS, iOS, consoles, DirectX and Metal.

=== "Status"
    ??? engine "Engine"
        - [X] ECS and scenes
            * [X] EntityRef
            * [X] Prefabs with overrides
        - [X] Resource management
            * [X] Assets
            * [X] Resource hot reload
            * [X] Asynchronous and deferred resource loading
            * [ ] Asset libraries
        - [X] Virtual file system, packages and mods
        - [X] Save system
        - [X] Asset import
            * [X] Textures (PNG, JPG), compression to BC, ASTC, ETC2 and EAC
            * [X] 3D models (OBJ, FBX, BLEND)
            * [X] Audio (WAV, OGG, MP3, FLAC)
            * [X] Fonts (TTF)
        - [X] Code generation and reflection
        - [X] Serialization (text SRA, binary format, JSON)
        - [X] Localization
        - [X] Networking
            * [X] UDP transport with packet loss and latency simulation
            * [X] Property and physics replication
            * [X] HTTP and HTTPS client
            * [ ] Dedicated server
        - [ ] Loading screen

    ??? editor "Editor"
        - [X] ImGui-based editor (temporary)
        - [X] Project creation
        - [X] Game export
        - [X] Undo and redo
        - [X] Animator graph editor
        - [X] Flux graph editor
        - [X] Particle curve editor
        - [ ] Keyframe animation editor
        - [ ] Editor on the engine's own UI system

    ??? scripting "Scripting"
        * [X] AngelScript
            * [X] API generated from reflection
            * [X] Coroutines
            * [X] Debugger (DAP)
        * [X] Flux visual scripting
        * [X] Engine C++ API
        * [X] C++ scripts as dynamic modules with hot reload
        * [ ] Static linking of C++ (in progress)
        * [ ] C++ plugins
        * [ ] Standardized C++ script compiler (ABI compatibility issues)

    ??? renderer "Renderer"
        - [X] Graphics APIs
            * [X] Vulkan
            * [X] WebGPU
            * [ ] DirectX (not planned in the near future)
            * [ ] Metal (not planned in the near future)
            * [ ] OpenGL (deprecated API)
            * [ ] WebGL (deprecated API)

        - [X] Animation
            * [X] Skeletal animation
            * [X] Animation graph, state machine and blend spaces
            * [X] Inverse kinematics
            * [X] Animation retargeting
            * [X] Cloth and hair bones
            * [ ] Keyframe animation

        - [X] Shaders
            * [X] SpaRcle Shader Language (SRSL)
            * [X] Preprocessor and includes
            * [X] Vertex, fragment and compute shaders
            * [X] Shader variants and macros
            * [X] Shader hot reload and caching
            * [X] SSBO
            * [X] WGSL and GLSL output
            * [ ] Tessellation and geometry shaders

        - [X] UI
            * [X] Text rendering
                * [X] TTF fonts and color emoji
                * [X] SDF / MSDF / MTSDF
                * [X] Kerning and text styles
            * [X] Sprite slicing (9-slice)
            * [X] Windows and widgets
                * [X] Layout system
                * [X] Buttons
                * [X] Sliders
                * [X] Scroll areas
                * [X] Input fields
                * [X] Toggles and radio buttons
                * [ ] Docking

        - [X] Features
            * [X] Skybox and procedural sky
            * [X] Custom render pipeline and passes
            * [X] Post-processing
            * [X] MSAA and FXAA
            * [X] Multi-camera and render-to-texture
            * [X] Buffering
            * [X] Frustum culling, depth pre-pass and indirect drawing
            * [X] Instancing and mesh batching
            * [X] Bloom
            * [X] SSAO
            * [X] SSR
            * [X] Auto exposure
            * [X] Graphics settings
            * [X] Volumetric fog
            * [X] Volumetric clouds
            * [X] Particle system
            * [X] Metallic-roughness shading
            * [ ] HDR output (in progress)
            * [ ] Multithreaded rendering (in progress)
            * [X] Lighting
                * [X] Cascaded shadow maps
                * [X] Directional light
                * [X] Point light
                * [X] Spot light
                * [X] Point and spot light shadows
                * [ ] Area light
                * [ ] Light probes

    ??? renderer "World"
        - [X] Procedural marching-cubes terrain with levels of detail
        - [X] Runtime terrain deformation
        - [X] Grass and surface objects on terrain
        - [X] Spherical worlds and origin shifting
        - [X] Water simulation
        - [X] Celestial bodies, day and night cycle, seasons
        - [X] World wind
        - [ ] Snow and ice
        - [ ] Custom terrain materials (in progress)

    ??? physics "Physics"
        - [X] Basic collision detection
        - [X] Rigid bodies
        - [X] Physics materials
        - [X] Physics debug visualization
        - [X] Raycasts with filters
        - [X] Character controller
        - [ ] Vehicles (experimental)
        - [ ] Joints
        - [ ] Soft bodies
        - [ ] Cloth simulation
        - [ ] Multithreading

    ??? audio "Audio"
        - [X] OpenAL backend
        - [X] Audio sources
        - [X] Listener
        - [X] Spatial audio
        - [X] Streaming playback
        - [X] Mixer
        - [ ] Audio effects (reverb, echo and so on)
        - [ ] 3D sound occlusion
        - [ ] EFX support

    ??? android "Platforms"
        --8<-- "Documentation/Platforms.md"

=== "In progress"
    ## What we are working on now
    - HDR output
    - Weather settings for volumetric clouds and fog
    - Custom terrain materials
    - Multithreaded rendering
    - Texture atlas packing

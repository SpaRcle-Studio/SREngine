<p align="center">
 <h1 align="center">SpaRcle Engine</h1>
  <p align="center">
    <img alt="Project Status: Active – The project is under active delopment!." src="https://www.repostatus.org/badges/latest/active.svg" />
    <img alt="CodeFactor." src="https://www.codefactor.io/repository/github/sparcle-studio/srengine/badge/dev" />
    <img alt="GitHub Contributors." src="https://img.shields.io/github/contributors/SpaRcle-Studio/SREngine" />
    <img alt="Issues." src="https://img.shields.io/github/issues/SpaRcle-Studio/SREngine?color=0088ff" />
    <img alt="Commit Activity." src="https://img.shields.io/github/commit-activity/m/SpaRcle-Studio/SREngine/dev" />
    <a href="https://discord.gg/NHuhNwFtYQ"><img alt="Discord server." src="https://img.shields.io/discord/768652124204433429?logo=discord&link=https%3A%2F%2Fdiscord.gg%2FqAr7Grz3RD" /></a>
    <a href="https://opencollective.com/sparcle-studio"><img alt="Open Colletive." src="https://opencollective.com/sparcle-studio/tiers/badge.svg" /></a>
    <a href="https://github.com/SpaRcle-Studio/SREngine/actions/workflows/MainCI.yml?query=branch%3Adev"><img alt="Build status." src="https://github.com/SpaRcle-Studio/SREngine/actions/workflows/MainCI.yml/badge.svg?branch=dev" /></a>
  </p>

SpaRcle Engine is an ongoing game engine developed in C++. 
It aims to establish a strong base for game creation and is currently in the early stages of development, emphasizing the creation of a versatile and efficient architecture.
</p>

## Screenshots

<img width="100%" alt="Procedural terrain with grass, forests and lakes" src="https://raw.githubusercontent.com/SpaRcle-Studio/Screenshots/master/Site/12.jpg">

<table>
  <tr>
    <td width="50%"><img width="100%" alt="Night lighting, particles and water" src="https://raw.githubusercontent.com/SpaRcle-Studio/Screenshots/master/Site/8.jpg"></td>
    <td width="50%"><img width="100%" alt="Spherical world with atmosphere and volumetric clouds" src="https://raw.githubusercontent.com/SpaRcle-Studio/Screenshots/master/Site/7.jpg"></td>
  </tr>
  <tr>
    <td width="50%"><img width="100%" alt="Procedural sky and auto exposure" src="https://raw.githubusercontent.com/SpaRcle-Studio/Screenshots/master/Site/10.jpg"></td>
    <td width="50%"><img width="100%" alt="Local lights with shadows" src="https://raw.githubusercontent.com/SpaRcle-Studio/Screenshots/master/Site/9.jpg"></td>
  </tr>
  <tr>
    <td width="50%"><img width="100%" alt="Character with hair physics in the editor" src="https://raw.githubusercontent.com/SpaRcle-Studio/Screenshots/master/Site/13.jpg"></td>
    <td width="50%"><img width="100%" alt="Particle system in the editor" src="https://raw.githubusercontent.com/SpaRcle-Studio/Screenshots/master/Site/11.jpg"></td>
  </tr>
</table>

<p align="center"><a href="https://github.com/SpaRcle-Studio/Screenshots/tree/master/Site">More screenshots</a></p>

## Supported compilers
- [x] MSVC (stable)
- [x] GCC (stable)
- [x] Clang (Stable)
- [ ] MinGW
- [ ] Cygwin

## Supported platforms
- [x] Windows 10/11
- [x] Android
- [X] Emscripten (WebGPU)
- [x] Linux Wayland
- [ ] Linux X11 (partial)
- [ ] iOS - not planned in near future
- [ ] MacOS - not planned in near future
- [ ] Consoles - not planned in near future

## Branches 
 * master - branch for releases
 * dev - active development branch 
 * features/* - branches for new features
 * tmp/* - temporary branches for dangerous experiments
 * release/* - branches for release candidates

## How to build?
See documentation

## [Documentation](https://docs.sparcles.dev/) 

## Features
  * Custom shader language with reflection and cross-compilation.
  * Modular render graph with fully customizable pipeline.
  * Vulkan-based renderer optimized for performance.
  * Multi-camera rendering with support for multiple viewports and render targets.
  * C++ hot-reload scripting with state preservation.
  * Compile-time metadata & reflection system.
  * Single-file ~80 MB executable that deploys only to its own directory and requires no installation.

## Used libraries
  * [ImGUI](https://github.com/ocornut/imgui)
  * [EvoVulkan](https://github.com/Monika0000/EvoVulkan)
  * [Assimp](https://github.com/assimp/assimp)
  * [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator)
  * [stb](https://github.com/nothings/stb)
  * [glm](https://github.com/g-truc/glm)
  * [Bullet3](https://github.com/bulletphysics/bullet3)
  * [PhysX](https://github.com/NVIDIAGameWorks/PhysX)
  * [Box2D](https://github.com/erincatto/box2d)
  * [json](https://github.com/nlohmann/json)
  * and more...

## FAQ
 <details>
 <summary> Why SpaRcle Engine? </summary>
  
    It's a lightweight and simple Unity-like game engine that maximizes cross-platform 
    compatibility and utilizes fast and efficient C++ for scripting. 
    
    The engine offers the flexibility to customize the graphics pipeline 
    according to specific requirements.

    The ability to create endless procedurally generated worlds is provided 
    wtih a system that divides the world into regions and chunks.
 </details>

# Projet Activity
![Alt](https://repobeats.axiom.co/api/embed/24674dc2bf31b829129e321ca033722c57b8ce04.svg "Repobeats analytics image")

## Star History 📈

<a href="https://star-history.com/#SpaRcle-Studio/SREngine&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=SpaRcle-Studio/SREngine&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=SpaRcle-Studio/SREngine&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=SpaRcle-Studio/SREngine&type=Date" />
 </picture>
</a>




## Contributors 
<a href="https://github.com/SpaRcle-Studio/SREngine/graphs/contributors">
 <img src="https://contrib.rocks/image?repo=SpaRcle-Studio/SREngine" />
</a>

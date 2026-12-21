---
title: "SRSL — SpaRcle Shader Language"
description: "SREngine's own shader language: stages, pipeline settings, material properties, and compilation to GLSL and WGSL."
---

SRSL is SREngine's own shader language. Its syntax is based on GLSL (the same types, built-in functions, and operators),
but a single `.srsl` file describes **all stages** of a shader, the pipeline settings, and the material properties at once.
The engine translates SRSL to GLSL (Vulkan) and WGSL (WebGPU).

## Where things live

| What | Path |
|---|---|
| Engine shaders | `Resources/Engine/Shaders/` |
| Shared include files | `Resources/Engine/Shaders/Common/` |
| Editor shaders | `Resources/Editor/Shaders/` |
| Compiler implementation | `Engine/libs/Graphics/src/Graphics/SRSL/`, `Engine/libs/Graphics/inc/Graphics/SRSL/` |
| Compilation entry point | `SRSLShader::Load()` — [Shader.cpp](https://github.com/SpaRcle-Studio/SRRender/blob/dev/src/Graphics/SRSL/Shader.cpp) |
| Built-in variables (uniforms, samplers, push constants, outputs) | [ShaderVariables.cpp](https://github.com/SpaRcle-Studio/SRRender/blob/dev/src/Graphics/SRSL/ShaderVariables.cpp) |
| `ShaderType` enums | [ShaderProperties.h](https://github.com/SpaRcle-Studio/SRRender/blob/dev/inc/Graphics/Loaders/ShaderProperties.h) |
| Pipeline enums, engine macro names | [ShaderUtils.h](https://github.com/SpaRcle-Studio/SRRender/blob/dev/inc/Graphics/Pipeline/ShaderUtils.h) |
| Vertex attribute names | `VertexAttributeToName()` — [Vertices.cpp](https://github.com/SpaRcle-Studio/SRCommon/blob/dev/src/Utils/Common/Vertices.cpp) |
| Code generators | [GLSLCodeGenerator.cpp](https://github.com/SpaRcle-Studio/SRRender/blob/dev/src/Graphics/SRSL/GLSLCodeGenerator.cpp), [WGSLCodeGenerator.cpp](https://github.com/SpaRcle-Studio/SRRender/blob/dev/src/Graphics/SRSL/WGSLCodeGenerator.cpp) |
| Generated code (cache) | `<Cache>/Shaders/<shader path>/<macro hash>/shader.{vert,frag,comp}` |

## Compilation pipeline

```
.srsl → Lexer → PreProcessor (#include, #define, #if...) → LexicalAnalyzer (AST)
      → RefAnalyzer (what is actually used) → SRSLShader::Prepare()
        (settings, uniform blocks, samplers, bindings, stages)
      → GLSLCodeGenerator / WGSLCodeGenerator → cache on disk
```

Important consequences:

- **Unused code is stripped.** `RefAnalyzer` builds a usage graph starting from the entry points. Uniforms, samplers,
  SSBOs, and `[[shared]]` variables that are unreachable from `vertex()/fragment()/compute()` end up in no block,
  no binding, and no material property. This is why shaders contain lines such as
  `float unused_var = SUN_INTENSITY;` — they force the variable to count as "used".
- **A shader is compiled separately for each set of macros** (`ShaderParams`). A single `.srsl` produces many variants
  (with or without a skeleton, shadow pass, color pass, and so on).
- Bindings are assigned automatically: uniform blocks first, then SSBO blocks, then samplers. Within a group, the order
  is determined by the name hash (`Map` over `StringAtom`), not by alphabetical or declaration order. Bindings are never specified manually.

## File structure

```glsl
// 1. Pipeline settings (global "declarations" of the form <Key> <Value>;)
ShaderType Spatial;
PolygonMode Fill;
CullMode Back;
DepthCompare LessOrEqual;
PrimitiveTopology TriangleList;
BlendEnabled false;
DepthWrite true;
DepthTest true;

// 2. Resources: uniforms, samplers, SSBOs, constants, structs
[[uniform], [public]] vec4 color = vec4(1.0);
[[uniform], [public]] sampler2D diffuse;

// 3. Variables passed between stages
[[shared]] vec2 uv;

// 4. Regular functions (as in GLSL)
float luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// 5. Entry points
void vertex() {
    uv = UV;
    OUT_POSITION = PROJECTION_MATRIX * VIEW_MATRIX * MODEL_MATRIX * vec4(VERTEX, 1.0);
}

void fragment() {
    COLOR = texture(diffuse, uv) * color;
}
```

The order of top-level declarations does not matter: entry points, functions, and resources can appear anywhere in the file.

### Entry points

| Function | Stage | Cache extension |
|---|---|---|
| `void vertex()` | Vertex | `.vert` |
| `void fragment()` | Fragment | `.frag` |
| `[[THREADS(x, y, z)]] void compute()` | Compute | `.comp` |

A stage exists only if the corresponding function is declared. `compute()` **must** have the
`[[THREADS(x, y, z)]]` decorator with three non-zero arguments — this is the workgroup `local_size`.

## Pipeline settings

Written at the top level as `Key Value;`. They are parsed in `SRSLShader::PrepareSettings()`.
They can be wrapped in `#ifdef`.

| Key | Values | Required |
|---|---|---|
| `ShaderType` | `Spatial`, `SpatialCustom`, `Skinned`, `PostProcessing`, `Skybox`, `Simple`, `Canvas`, `Particles`, `Compute`, `Line`, `Custom`, `RayTrace` | **yes** (otherwise an error) |
| `PolygonMode` | `Fill`, `Line`, `Point` | no |
| `CullMode` | `None`, `Front`, `Back`, `FrontAndBack` | no |
| `DepthCompare` | `Never`, `Less`, `Equal`, `LessOrEqual`, `Greater`, `NotEqual`, `GreaterOrEqual`, `Always` | no |
| `PrimitiveTopology` | `PointList`, `LineList`, `LineStrip`, `TriangleList`, `TriangleStrip`, `TriangleFan`, `...WithAdjacency`, `PathList` | no |
| `BlendEnabled` | `true` / `false` | no |
| `AlphaCoverage` | `true` / `false` | no |
| `DepthWrite` | `true` / `false` | no |
| `DepthTest` | `true` / `false` | no |

Purpose of the main `ShaderType` values:

- `Spatial` — static meshes; `Skinned` — meshes with a skeleton; `SpatialCustom` — spatial, vertices only.
- `PostProcessing` — a fullscreen pass (no geometry, vertices are generated from `VERTEX_INDEX`).
- `Skybox`, `Canvas` (2D UI), `Particles`, `Line` (a line with a start and an end), `Compute`.
- `Custom` — everything is configured manually.

## Types

- Scalars: `bool`, `int`, `uint`, `float`
- Vectors: `vec2..4`, `ivec2..4`, `uvec2..4`, `bvec2..4`
- Matrices: `mat2`, `mat3`, `mat4`
- Samplers: `sampler1D`, `sampler2D`, `sampler2DArray`, `sampler2DMS`, `sampler3D`, `samplerCube`,
  `sampler1DShadow`, `sampler2DShadow`
- Arrays: the size is written **on the type**: `mat4[4] m;`, `float[256] buf;`.
  The size is a number or a `[[const]]` constant: `vec4[COUNT] values;`.
  An unsized array `T[]` is allowed only for SSBOs and for a local variable with an initializer (`int[] e = table[i];`).
  Inside functions, the GLSL style is also allowed: `float a[4] = { ... };`
- Structs: `struct Name { vec3 a; float b; };` — can be used in SSBOs and in code, but not in a uniform block.

Fields of uniform blocks and push constants: scalars, vectors, `mat4`, and arrays of `vec3`/`vec4`/`ivec3`/`ivec4`/`mat4`.
`float[N]`, `vec2[N]`, `mat2`, `mat3`, and structs in a uniform block are a load error: the CPU layout
(`Memory::ShaderUBOBlock`) does not match std140 for them. `bool` takes 4 bytes but is not allowed in a uniform block in WGSL —
use `int` for WebGPU.

A top-level variable without decorators (`float g = TIME * 2.0;`) is a mutable global variable:
each shader invocation gets its own copy, and the initializer runs at the start of every entry point that uses it.

## Decorators

Syntax: `[[dec1], [dec2(arg)]]` before a declaration. A single decorator: `[[dec]]`.

### Top-level variables

| Decorator | Meaning |
|---|---|
| `[[uniform]]` | A field of the `BLOCK` uniform block (per-object data). For a sampler — a texture. |
| `[[uniform(NAME)]]` | A field of the uniform block named `NAME`: only `BLOCK` or `SHARED` (a data block shared by all objects, holding per-frame/camera data). Other names are an error: no CPU buffer is created for them. |
| `[[public]]` | The property is visible in the material (editor, `.mat` files). Without it, the variable is set only from engine code. |
| `[[const], [uniform]]` | A push constant (fast per-draw data, with a shared size limit of about 128 bytes). |
| `[[const]]` | A compile-time constant (`const` in GLSL). A value is required. |
| `[[shared]]` | A variable passed from vertex to fragment (varying). Written in `vertex()`, read in `fragment()`. |
| `[[shared(workgroup)]]` | Workgroup shared memory in compute (`shared` in GLSL). An initializer is not allowed. |
| `[[ssbo(NAME)]]` | A field of the storage buffer `NAME`. Several variables with the same `NAME` form a single buffer; the generator places an unsized array last. A buffer that the shader never writes to is declared read-only. |
| `[[readonly]]`, `[[writeonly]]`, `[[coherent]]`, `[[volatile]]`, `[[restrict]]` | SSBO block modifiers. `coherent`/`volatile`/`restrict` on any field apply to the whole block; fields with different access make the block read/write. |
| `[[attachment(N)]]` | The sampler is a framebuffer attachment (set by the render passes). |

### Functions

| Decorator | Meaning |
|---|---|
| `[[THREADS(x, y, z)]]` | Workgroup size for `compute()`. Required. |

### Default values

Uniforms with an initializer get a default value for the material:

```glsl
[[uniform], [public]] float intensity = 1.0;
[[uniform], [public]] vec3 tint = vec3(1.0, 0.5, 0.2);   // vec2/vec3/ivec3/vec4 or a scalar
[[uniform], [public]] vec4 c = vec4(1.0);                  // a single argument fills all components
[[uniform], [public]] sampler2D tex = "Engine/Textures/white.png"; // default texture path
```

Only literals are supported, including negative ones (`float`, `int`, `vec2`, `vec3`, `ivec3`, `vec4`, a string for a sampler) — expressions are not evaluated.

## Built-in variables

They do not need to be declared — just use them. The engine adds them to the appropriate block and fills them in.
The current list is in [ShaderVariables.cpp](https://github.com/SpaRcle-Studio/SRRender/blob/dev/src/Graphics/SRSL/ShaderVariables.cpp).

### `SHARED` uniform block (frame data)

| Name | Type |
|---|---|
| `VIEW_MATRIX`, `INVERSE_VIEW_MATRIX`, `VIEW_NO_TRANSLATE_MATRIX` | `mat4` |
| `PROJECTION_MATRIX`, `INVERSE_PROJECTION_MATRIX`, `PROJECTION_NO_FOV_MATRIX` | `mat4` |
| `ORTHOGONAL_MATRIX`, `PIXEL_ORTHOGONAL_MATRIX`, `LIGHT_SPACE_MATRIX` | `mat4` |
| `TIME`, `CAMERA_NEAR`, `CAMERA_FAR` | `float` |
| `SUN_INTENSITY`, `SHADOW_STRENGTH`, `AMBIENT_INTENSITY` | `float` |
| `RENDER_PASS_TYPE` | `int` |
| `RESOLUTION`, `ASPECT` | `vec2` |
| `CASCADE_LIGHT_SPACE_MATRICES` | `mat4[4]` |
| `CASCADE_RADII`, `CASCADE_SPLITS` | `vec4` |
| `CASCADE_CENTERS` | `vec3[4]` |
| `DIRECTIONAL_LIGHT_DIRECTION`, `VIEW_POSITION`, `VIEW_DIRECTION` | `vec3` |
| `SUN_COLOR`, `SKY_COLOR`, `GROUND_COLOR` | `vec3` |

### `BLOCK` uniform block (object data)

| Name | Type |
|---|---|
| `MODEL_MATRIX`, `MODEL_NO_SCALE_MATRIX` | `mat4` |
| `SKELETON_MATRICES_{128,256,384}`, `SKELETON_MATRIX_OFFSETS_{128,256,384}` | `mat4[N]` |
| `HALF_SIZE_NEAR_PLANE`, `TEXT_ATLAS_SIZE`, `UI_SCALE`, `UI_PIVOT` | `vec2` |
| `LINE_START_POINT`, `LINE_END_POINT` | `vec3` |
| `LINE_COLOR`, `RGBA_VALUE`, `SLICED_TEXTURE_BORDER`, `SLICED_WINDOW_BORDER`, `NDC_RECT` | `vec4` |
| `SSAO_SAMPLES` | `vec4[64]` |
| `TEXT_RECT_X`, `TEXT_RECT_Y`, `TEXT_RECT_WIDTH`, `TEXT_RECT_HEIGHT`, `SPRITE_FILL_AMOUNT` | `float` |
| `FILL_CENTER`, `SPRITE_MODE`, `SPRITE_FILL_ORIGIN`, `SPRITE_FILL_METHOD`, `SPRITE_FILL_CLOCKWISE` | `int` |

### Push constants

| Name | Type |
|---|---|
| `PC_SHADOW_CASCADE_INDEX`, `PC_COLOR_BUFFER_MODE`, `COMPUTE_STAGE` | `int` |
| `PC_COLOR_BUFFER_VALUE` | `vec3` |

### Samplers

| Name | Type |
|---|---|
| `SKYBOX_DIFFUSE` | `samplerCube` |
| `TEXT_ATLAS_TEXTURE`, `SSAO_NOISE` | `sampler2D` |

### Vertex attributes (vertex input, also available in fragment by default)

The set of attributes is defined **by the mesh, not the shader** (`ShaderParams::VertexLayoutDescriptions`). The names are:

`VERTEX` (position), `NORMAL`, `TANGENT` (`vec4`, `w` is the bitangent sign), `UV`, `UV1..UV7`, `COLOR0..COLOR7`,
`BLEND_INDICES`, `BLEND_WEIGHTS`, `BLEND_INDICES2`, `BLEND_WEIGHTS2`, `MATERIAL_INDICES`, `MATERIAL_WEIGHTS`,
`MATERIAL_ID0..7`, `BLEND_FACTOR`, `POSITION0`, `POSITION1`, `CUSTOM0..CUSTOM7`.

Attributes are passed from vertex to fragment automatically. If you assign a new value to them in `vertex()`
(for example, `VERTEX = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;`), `fragment()` receives the modified value —
this is how `VERTEX` becomes the world position in the fragment shader.

### Special stage variables

| Stage | Name | Type | Description |
|---|---|---|---|
| vertex | `OUT_POSITION` | `vec4` | Output position in clip space (`gl_Position`). If not set, `vec4(VERTEX, 1.0)` is used. |
| vertex | `VERTEX_INDEX` | `int` | Vertex index (`gl_VertexIndex`). |
| fragment | `COLOR` | `vec4` | Alias of the main output `COLOR_INDEX_0`. |
| fragment | `COLOR_INDEX_0..8` | `vec4` | Outputs to attachments (MRT). |
| fragment | `FRAG_COORD` | `vec4` | `gl_FragCoord`. |
| compute | `GLOBAL_INVOCATION_ID`, `WORK_GROUP_ID`, `NUM_WORK_GROUPS`, `LOCAL_INVOCATION_ID` | `uvec3` | |
| compute | `LOCAL_INVOCATION_INDEX` | `uint` | |

GLSL built-ins (`gl_FragCoord`, `gl_InstanceIndex`, `gl_GlobalInvocationID`, `gl_Layer`, `barrier()` ...)
also work, but SRSL names are preferable for portability to WebGPU.

The `COLOR_INDEX_N` output becomes a real `layout(location = N) out` only if the macro
`USE_COLOR_INDEX_N` is defined (the render pass sets it according to the number of framebuffer attachments). Otherwise, writes to it
are emulated with a local variable and simply discarded — so a shader can write to `COLOR_INDEX_1..3`
safely with any framebuffer.

### Special pass hooks

| Function | When it is called |
|---|---|
| `void fragment_color_buffer_discard()` | At the end of `fragment()` in the color-buffer pass (`SR_DEFINE_COLOR_PASS`, picking objects with the mouse). Usually contains `discard;` so that the object cannot be picked. |
| `void fragment_depth_buffer_discard()` | At the end of `fragment()` in the cascaded shadow pass (`SR_DEFINE_CASCADED_SHADOW_MAP_PASS`). For example, for alpha-tested shadows. |

## Preprocessor

| Directive | Description |
|---|---|
| `#include <Path/To/file.srsl>` | The path is **in angle brackets only** and relative to `Resources/`: `#include <Engine/Shaders/Common/utils.srsl>`. The text is inserted in place of the directive, so an include can also be used inside a function (see `*.inl.srsl`). |
| `#define NAME` | Define a macro. A `#define` cannot be given a value — only "defined / not defined". Takes effect only in the active branch of an `#if`. |
| `#undef NAME` | Remove a macro. Takes effect only in the active branch of an `#if`. |
| `#ifdef NAME` / `#ifndef NAME` | |
| `#if <expression>` / `#elif <expression>` | An integer expression: `defined(NAME)`, macro names (an undefined one is `0`, one without a value is `1`, one with a value from the engine is that number), numbers (including hex), `true`/`false`, `!`, `-`, `~`, `+ - * / %`, `<< >>`, `& \| ^`, comparisons, `&&`, `\|\|`, parentheses. An expression that cannot be evaluated is an error. |
| `#else`, `#endif` | An unclosed `#if` at the end of the file is an error. |

There are no other directives (no `#pragma`, `#version`, or macros with value substitution) — an unknown directive
in an active branch is an error.

### Macros set by the engine

| Macro | Source / meaning |
|---|---|
| `HAS_SKELETON` | The mesh has a skeleton |
| `HAS_NORMAL`, `HAS_ROUGHNESS`, `HAS_ORM`, `HAS_SSS`, `HAS_EMISSION`, `HAS_DETAIL_WEIGHT`, `HAS_ALPHA_MASK` | Material: the corresponding texture is set |
| `HAS_ALPHA` | The material is transparent / alpha-tested |
| `DISABLE_BLENDING` | Material |
| `SR_DEFINE_COLOR_PASS` | Color-buffer pass (picking) |
| `SR_DEFINE_CASCADED_SHADOW_MAP_PASS` | Cascaded shadow render pass |
| `SR_DEFINE_USE_CASCADED_SHADOW_MAP` | Main pass with shadows |
| `SR_DEFINE_DEBUG_CASCADED_SHADOW_MAP_PASS`, `SR_DEFINE_DEBUG_NORMALS`, `SR_DEFINE_WIREFRAME` | Debug |
| `CASCADES_INSTANCING`, `CASCADES_FRUSTUM_CULLING` | Shadow pass variants |
| `USE_COLOR_INDEX_0..8` | Actual number of framebuffer outputs |

The engine macro names are the `SHADER_MACRO_*` constants in [ShaderUtils.h](https://github.com/SpaRcle-Studio/SRRender/blob/dev/inc/Graphics/Pipeline/ShaderUtils.h).

## Relationship with materials

`[[uniform], [public]]` variables and samplers become material properties (`MaterialData`,
[MaterialData.h](https://github.com/SpaRcle-Studio/SRRender/blob/dev/inc/Graphics/Material/MaterialData.h)). Materials (`.mat`) are stored
in the SRA format (`SRASerializer`, [SRASerialization.h](https://github.com/SpaRcle-Studio/SRCommon/blob/dev/inc/Utils/Serialization/SRASerialization.h))
and are serialized through reflection; they are usually not written by hand — a material is created and edited in the editor.

What you need to know on the shader side:

- `defaultShader.shaderPath` — the path to the `.srsl` (relative to `Resources/`).
- `defaultShader.uniforms` / `defaultShader.samplers` — property values: `id` (= the variable name in the shader),
  `type` (`ShaderVarType`: `Float`, `Int`, `Vec2`, `Vec3`, `Vec4`, `Sampler2D`, ...) and `value`
  (for a sampler — the texture path).
- A value equal to the shader's default value is not saved.
- `shaderDefines` — macros that the material passes to the shader (`HAS_NORMAL`, `HAS_ORM`, `HAS_ALPHA`, ...).
  In the editor they are set by the flags of the `Params` group (`hasNormals`, `hasORM`, `hasAlpha`, ...).
  Changing the macros rebuilds the shader variant.

A `.mat` fragment (abridged):

```
sra format
0-r:Root
	1-o:asset
		2-v:type
			3-s:FileMaterialResource
		2-o:ptr
			3-o:data
				4-v:type
					5-s:MaterialData
				4-o:ptr
					5-a:shaderDefines
						6-k:item
							7-v:first
								8-s:HAS_NORMAL
							7-v:second
								8-s:
					5-o:defaultShader
						6-v:shaderPath
							7-s:Engine/Shaders/standard.srsl
						6-a:uniforms
							7-k:i
								8-o:d
									9-v:id
										10-s:color
									9-v:type
										10-s:Vec4
									9-o:value
										10-v:x
											11-f:1
										...
						6-a:samplers
							7-k:i
								8-o:d
									9-v:id
										10-s:diffuse
									9-v:type
										10-s:Sampler2D
									9-v:value
										10-s:Engine/Textures/default_improved.png
```

A property that is not used by any entry point in a given shader variant will not appear in the material.

## Examples

### A standard mesh with overridable functions

`standard.srsl` includes `Common/standard-header.srsl` (pipeline settings, bone SSBO) and
`Common/standard-vertex.srsl` (`vertex()` + `[[shared]] mat3 TBN`). It is extended through hook macros:

- `SR_STANDARD_VERTEX_POSITION_FUNC` — `vertex()` will call your `vec3 CalculateVertexPosition()` instead of using `VERTEX`;
- `STANDARD_SHADER_CUSTOM_FRAGMENT` — you must define `fragment_uv()`, `fragment_diffuse(vec2)`, and `fragment_normal(vec2)` yourself.

Example (abridged `grass.srsl`):

```glsl
[[uniform], [public]] sampler2D windMask;

void fragment_depth_buffer_discard() {
    if ((texture(diffuse, UV) * color).a <= alphaThreshold) {
        discard;
    }
}

#define SR_STANDARD_VERTEX_POSITION_FUNC

vec3 CalculateVertexPosition() {
    return VERTEX + NORMAL * sin(TIME * 0.0005) * 0.1;
}

#include <Engine/Shaders/standard.srsl>

CullMode None;   // a setting after the include overrides the value from standard-header
```

Functions and variables can be used before they are declared in the file (`diffuse` and `color` are declared in `standard.srsl`
further down). If a pipeline setting appears several times, the last one wins.

### A fullscreen post-processing effect

```glsl
ShaderType PostProcessing;
PolygonMode Fill;
CullMode Back;
DepthCompare LessOrEqual;
PrimitiveTopology TriangleList;
BlendEnabled false;
DepthWrite false;
DepthTest false;

[[uniform]] sampler2D colorMap;
[[public], [uniform(SHARED)]] float vignetteIntensity = 0.5;

[[shared]] vec2 uv;

void vertex() {
    uv = vec2(float((VERTEX_INDEX << 1) & 2), float(VERTEX_INDEX & 2));
    OUT_POSITION = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}

void fragment() {
    COLOR = texture(colorMap, uv);
}
```

### Compute with an SSBO and shared memory

```glsl
ShaderType Compute;

[[uniform]] sampler2D hdrTexture;
[[uniform]] vec2 resolution;
[[ssbo(reductionOut)]] float[] reductionOut;
[[shared(workgroup)]] float[256] shSum;

[[THREADS(16, 16, 1)]]
void compute() {
    uint tid = gl_LocalInvocationIndex;
    ...
    barrier();
    ...
}
```

### An SSBO with structs and instancing

```glsl
struct SynapseRenderData {
    vec3 from;
    vec3 to;
    vec4 startColor;
    vec4 endColor;
};

[[ssbo(synapses)]] uint synapsesCount;
[[ssbo(synapses)]] SynapseRenderData[] synapses;

[[shared]] vec4 startColor;

void vertex() {
    startColor = synapses[gl_InstanceIndex].startColor;
    ...
}
```

## Tests

The generators keep the external entry point `GenerateStages()`, while the state of a single call lives in
`CodeGen/GLSLGenerator.h` and `CodeGen/WGSLGenerator.h`. The implementation is split into stages,
resources, and AST printing; for WGSL, expressions, type inference, and the helper-function library are separated out.
`CodeGen/Common.h` contains the AST node dispatcher, the writing of common expressions, and the type description cache.
The order of locations, bindings, and declarations is determined by the backend implementation.

The temporary type cache and the local-type restore records use a monotonic arena that lives for a single call.
The result strings own their memory and remain valid after the next generation.
When adding new expression transformations, append the code to the existing buffer.

The generator functions, including recursive AST printing, type inference, the cache, and scope restoration,
are covered by `SR_TRACY_ZONE`. The zones are active when `SR_TRACY_ENABLE` is enabled.
Formatting is done through `FormatTo` into the output buffer; reusable fragments
can be copied by offsets through `CodeGenDetail::AppendRange`, which accounts for buffer reallocation.

The regression examples in `Resources/Engine/ModuleTests/SRSL/Regression/` check nested loops,
a single declaration of a function shared between stages, type scopes, the packed vertex format,
and early return from an entry point, as well as matrix helper functions, struct field access,
and passing sampler parameters to helper functions.
The controller checks diagnostics and the repeatability of generation,
and saves the results of these examples to `<Cache>/Tests/SRSL/Regression/`.

The translator's module tests are `Resources/Engine/ModuleTests/SRSL/*.srsl`. The `SRSLTest` test
([SRSLTest.h](https://github.com/SpaRcle-Studio/SREngine/blob/dev/Engine/inc/Engine/Tests/SRSLTest.h)) generates GLSL and WGSL for each file, writes the result to
`<Cache>/Tests/SRSL/Result/`, and compares it with `Engine/ModuleTests/SRSL/Expected/`. These files are good minimal examples
of individual language features (arrays, SSBOs, loops, workgroup memory, and so on). In addition, the test:

- checks that the shaders from `ModuleTests/SRSL/Invalid/` (recursion, `if` without braces, unsupported uniform types, and so on)
  fail to load;
- checks that the fragment shader inputs match the vertex shader outputs by location and type;
- dumps the GLSL and WGSL of all shaders in `Engine/Shaders` and `Editor/Shaders` (the Default, Lit, ShadowPass, and ColorPass variants)
  to `<Cache>/Tests/SRSL/Shaders/`. Shaders that need a hook from the including file are checked through wrappers
  from `ModuleTests/SRSL/Hooks/`.

The generated code is validated by `python .claude/scripts/validate_shaders.py`: GLSL with `glslangValidator` from the Vulkan SDK,
WGSL with Tint (the `webgpu` npm package, installed into `.venv/wgsl-validator` on first run).

## Pitfalls

- `ShaderType` is required — without it the shader will not load.
- A variable is declared but not used from an entry point → it is absent from the generated code and from the material.
  If a property "disappeared" from the material, check whether it is reachable from `vertex()/fragment()` with the current macros.
- The array size is written on the type (`vec4[64] x`), not on the name, for top-level declarations.
- Only `#include <...>` is supported; quotes `"..."` are not. The path is relative to `Resources/`.
- `#define` does not set a macro value; only macros set by the engine can have values.
- Uniform blocks are aligned to 16 bytes and the fields inside are sorted by size — do not rely on declaration order.
- `[[readonly]]` and `[[writeonly]]` together on an SSBO produce a warning and are ignored.
- The following are rejected as load errors: recursion (forbidden by both GLSL and WGSL), a repeated definition of a function with the same
  signature or of a `[[const]]` constant, `if`/`else` without braces, `compute()` without `[[THREADS]]`.
- A shader must compile to both GLSL and WGSL. The WGSL generator expands implicit `int`/`uint`/`float` conversions, writes to part of a
  vector (`v.xy = ...`), `++` inside an expression, and function overloads on its own, but only
  where the type of the expression can be inferred — an explicit `float(x)` is more reliable.
- In WGSL, `texture()` in `vertex()`/`compute()` and in functions called by the vertex stage reads mip level zero:
  derivatives for mip selection exist only in the fragment stage.
- Do not edit files in the `Shaders/` cache — they are regenerated from `.srsl`.

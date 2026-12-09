/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Skybox

struct SHARED_t {
	// (64 bytes) private
	PROJECTION_MATRIX : mat4x4<f32>,
	// (64 bytes) private
	VIEW_NO_TRANSLATE_MATRIX : mat4x4<f32>,
};
@group(0) @binding(0) var<uniform> SHARED : SHARED_t;

@group(1) @binding(0) var SKYBOX_DIFFUSE : texture_cube<f32>;
@group(1) @binding(1) var SKYBOX_DIFFUSE_sampler : sampler;


struct VertexInput {
	@location(0) VERTEX_INPUT : vec3<f32>,
};

struct VertexOutput {
	@builtin(position) position : vec4<f32>,
	@location(0) VERTEX : vec3<f32>,
};

var<private> VERTEX : vec3<f32>;

var<private> OUT_POSITION : vec4<f32>;
var<private> COLOR_INDEX_1 : vec4<f32>;
var<private> COLOR_INDEX_2 : vec4<f32>;
var<private> COLOR_INDEX_3 : vec4<f32>;

var<private> COLOR : vec4<f32>;

@vertex
fn vertex(input : VertexInput) -> VertexOutput {
    var vsOut : VertexOutput;
    VERTEX = input.VERTEX_INPUT;
    OUT_POSITION = ((SHARED.PROJECTION_MATRIX * SHARED.VIEW_NO_TRANSLATE_MATRIX) * vec4<f32>(VERTEX, 1.0)).xyww;
    vsOut.position = OUT_POSITION;
    vsOut.VERTEX = VERTEX;
    return vsOut;
}

@fragment
fn fragment(fsIn : VertexOutput)  {
    VERTEX = fsIn.VERTEX;
    var COLOR_INDEX_0 : vec4<f32>; /// location 0
    COLOR = textureSample(SKYBOX_DIFFUSE, SKYBOX_DIFFUSE_sampler, VERTEX);
    COLOR_INDEX_1 = vec4<f32>(0.0);
    COLOR_INDEX_2 = vec4<f32>(0.0);
    COLOR_INDEX_3 = vec4<f32>(0.0);
    COLOR_INDEX_0 = COLOR;
}


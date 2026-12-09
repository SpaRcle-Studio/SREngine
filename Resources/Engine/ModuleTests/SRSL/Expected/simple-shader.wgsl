/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Spatial

struct SHARED_t {
	// (64 bytes) private
	PROJECTION_MATRIX : mat4x4<f32>,
	// (64 bytes) private
	VIEW_MATRIX : mat4x4<f32>,
	// (12 bytes) private
	VIEW_DIRECTION : vec3<f32>,
	// (4 bytes) private
	TIME : f32,
};
@group(0) @binding(0) var<uniform> SHARED : SHARED_t;

struct BLOCK_t {
	// (64 bytes) private
	MODEL_MATRIX : mat4x4<f32>,
	// (12 bytes) public
	BubbleColor : vec3<f32>,
	// (4 bytes) public
	NoiseSampleSize : f32,
	// (4 bytes) public
	AnimationSpeed : f32,
	// (4 bytes) public
	HeightMultiplier : f32,
};
@group(0) @binding(1) var<uniform> BLOCK : BLOCK_t;

@group(1) @binding(0) var NoiseTex : texture_2d<f32>;
@group(1) @binding(1) var NoiseTex_sampler : sampler;


struct VertexInput {
	@location(0) VERTEX_INPUT : vec3<f32>,
	@location(1) NORMAL_INPUT : vec3<f32>,
};

struct VertexOutput {
	@builtin(position) position : vec4<f32>,
	@location(0) VERTEX : vec3<f32>,
	@location(1) NORMAL : vec3<f32>,
};

var<private> VERTEX : vec3<f32>;
var<private> NORMAL : vec3<f32>;

var<private> OUT_POSITION : vec4<f32>;
var<private> COLOR_INDEX_1 : vec4<f32>;
var<private> COLOR_INDEX_2 : vec4<f32>;

var<private> COLOR : vec4<f32>;

var<private> FRAG_COORD : vec4<f32>;

@vertex
fn vertex(input : VertexInput) -> VertexOutput {
    var vsOut : VertexOutput;
    VERTEX = input.VERTEX_INPUT;
    NORMAL = input.NORMAL_INPUT;
    var height : f32 = textureSampleLevel(NoiseTex, NoiseTex_sampler, ((VERTEX.xz * (BLOCK.NoiseSampleSize / 100.0)) + (vec2<f32>(SHARED.TIME) * (BLOCK.AnimationSpeed / 1000.0))), 0.0).r;
    VERTEX = (VERTEX + ((VERTEX * height) * BLOCK.HeightMultiplier));
    VERTEX = (BLOCK.MODEL_MATRIX * vec4<f32>(VERTEX, 1.0)).xyz;
    OUT_POSITION = ((SHARED.PROJECTION_MATRIX * SHARED.VIEW_MATRIX) * vec4<f32>(VERTEX, 1.0));
    vsOut.position = OUT_POSITION;
    vsOut.VERTEX = VERTEX;
    vsOut.NORMAL = NORMAL;
    return vsOut;
}

fn Fresnel(_sr_arg_viewDirection : vec3<f32>, _sr_arg_normal : vec3<f32>) -> f32 {
    var viewDirection : vec3<f32> = _sr_arg_viewDirection;
    var normal : vec3<f32> = _sr_arg_normal;

    return pow((1.0 - clamp(dot(normalize(viewDirection), normalize(normal)), 0.0, 1.0)), 3.0);

}

@fragment
fn fragment(fsIn : VertexOutput)  {
    FRAG_COORD = fsIn.position;

    VERTEX = fsIn.VERTEX;
    NORMAL = fsIn.NORMAL;
    var COLOR_INDEX_0 : vec4<f32>; /// location 0
    var viewDirectionWorld : vec3<f32> = (SHARED.VIEW_MATRIX * vec4<f32>(SHARED.VIEW_DIRECTION, 0)).xyz;
    var normalWorld : vec3<f32> = (SHARED.VIEW_MATRIX * vec4<f32>(NORMAL, 0.0)).xyz;
    COLOR = vec4<f32>(BLOCK.BubbleColor, Fresnel(viewDirectionWorld, normalWorld));
    COLOR_INDEX_1 = (vec4<f32>(FRAG_COORD.z) * f32(max(0, (COLOR.a - 0.8))));
    COLOR_INDEX_2 = vec4<f32>(VERTEX, 1.0);
    COLOR_INDEX_0 = COLOR;
}


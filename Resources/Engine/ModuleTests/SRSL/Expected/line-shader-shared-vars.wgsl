/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Line

struct SHARED_t {
	// (64 bytes) private
	PROJECTION_MATRIX : mat4x4<f32>,
	// (64 bytes) private
	VIEW_MATRIX : mat4x4<f32>,
};
@group(0) @binding(0) var<uniform> SHARED : SHARED_t;

struct StorageBuffer_lines {
	points : array<vec3<f32>>,
};
@group(0) @binding(1) var<storage, read> lines : StorageBuffer_lines;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
	@location(0) _s_lineColor : vec4<f32>,
};

var<private> lineColor : vec4<f32>;

var<private> OUT_POSITION : vec4<f32>;
var<private> VERTEX_INDEX : i32;
var<private> INSTANCE_INDEX : i32;

var<private> COLOR : vec4<f32>;

@vertex
fn vertex(@builtin(vertex_index) vertexIndex : u32, @builtin(instance_index) instanceIndex : u32) -> VertexOutput {
    var vsOut : VertexOutput;
    VERTEX_INDEX = i32(vertexIndex);
    INSTANCE_INDEX = i32(instanceIndex);
    var idx : u32 = ((u32(INSTANCE_INDEX) * 2u) + u32(VERTEX_INDEX));
    var p : vec3<f32> = lines.points[idx];
    lineColor = vec4<f32>(abs(p), 1.0);
    OUT_POSITION = ((SHARED.PROJECTION_MATRIX * SHARED.VIEW_MATRIX) * vec4<f32>(p, 1.0));
    vsOut.position = OUT_POSITION;
    vsOut._s_lineColor = lineColor;
    return vsOut;
}

@fragment
fn fragment(fsIn : VertexOutput)  {
    lineColor = fsIn._s_lineColor;
    var COLOR_INDEX_0 : vec4<f32>; /// location 0
    COLOR = lineColor;
    COLOR_INDEX_0 = COLOR;
}


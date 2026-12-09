/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct BLOCK_t {
	// (8 bytes) private
	resolution : vec2<f32>,
};
@group(0) @binding(0) var<uniform> BLOCK : BLOCK_t;

struct StorageBuffer_outv {
	outv : array<vec4<f32>>,
};
@group(0) @binding(1) var<storage, read_write> outv : StorageBuffer_outv;

@group(1) @binding(0) var inputTex : texture_2d<f32>;
@group(1) @binding(1) var inputTex_sampler : sampler;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

var<private> GLOBAL_INVOCATION_ID : vec3<u32>;

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    GLOBAL_INVOCATION_ID = global_id;
    var gid : vec2<i32> = vec2<i32>(GLOBAL_INVOCATION_ID.xy);
    var uv : vec2<f32> = ((vec2<f32>(gid) + 0.5) / max(vec2<f32>(1.0), BLOCK.resolution));
    var rgb : vec3<f32> = textureSampleLevel(inputTex, inputTex_sampler, uv, 0.0).rgb;
    var lum : f32 = max(dot(rgb, vec3<f32>(0.2126, 0.7152, 0.0722)), 1e-6);
    outv.outv[0] = vec4<f32>(rgb, 1.0);
    outv.outv[1] = vec4<f32>(lum, lum, lum, 1.0);
    outv.outv[2] = (textureSampleLevel(inputTex, inputTex_sampler, uv, 0.0).rgba * vec4<f32>(lum));
}

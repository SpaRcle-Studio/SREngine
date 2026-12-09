/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct SHARED_t {
	// (256 bytes) private
	CASCADE_LIGHT_SPACE_MATRICES : array<mat4x4<f32>, 4>,
};
@group(0) @binding(0) var<uniform> SHARED : SHARED_t;

struct StorageBuffer_cascades {
	CASCADE : array<i32>,
};
@group(0) @binding(1) var<storage, read> cascades : StorageBuffer_cascades;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var cascadeIndex : i32 = 0;
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[cascadeIndex] * vec4<f32>(0.0));
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[cascadeIndex] * vec4<f32>(1));
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[cascadeIndex] * vec4<f32>(1, 2, 3, 4));
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[(cascadeIndex + 1)] * vec4<f32>(0.0));
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[(cascadeIndex + 1)] * vec4<f32>(1));
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[(cascadeIndex + 1)] * vec4<f32>(1, 2, 3, 4));
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[((cascadeIndex + cascades.CASCADE[(3 * 2)]) + 1)] * vec4<f32>(1, 2, 3, 4));
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[(((cascadeIndex + cascades.CASCADE[(3 * 2)]) + 1) + cascades.CASCADE[2])] * vec4<f32>(1, 2, 3, 4));
    _ = (SHARED.CASCADE_LIGHT_SPACE_MATRICES[(((cascadeIndex + cascades.CASCADE[(3 * 2)]) + 1) + cascades.CASCADE[(2 + 3)])] * vec4<f32>(1, 2, 3, 4));
}

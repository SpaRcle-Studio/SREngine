/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_bones {
	bones : array<mat4x4<f32>>,
};
@group(0) @binding(0) var<storage, read> bones : StorageBuffer_bones;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    _ = bones.bones[0];
}

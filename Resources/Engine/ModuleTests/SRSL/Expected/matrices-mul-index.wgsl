/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct BLOCK_t {
	// (64 bytes) private
	M : mat4x4<f32>,
};
@group(0) @binding(0) var<uniform> BLOCK : BLOCK_t;

struct StorageBuffer_outv {
	outv : array<vec4<f32>>,
};
@group(0) @binding(1) var<storage, read_write> outv : StorageBuffer_outv;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var v : vec4<f32> = vec4<f32>(1.0, 2.0, 3.0, 1.0);
    var r : vec4<f32> = (BLOCK.M * v);
    var m00 : f32 = BLOCK.M[0][0];
    var m13 : f32 = BLOCK.M[1][3];
    var m30 : f32 = BLOCK.M[3][0];
    outv.outv[0] = r;
    outv.outv[1] = vec4<f32>(m00, m13, m30, 1.0);
}

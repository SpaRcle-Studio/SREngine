/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct BLOCK_t {
	// (64 bytes) private
	values : array<vec4<f32>, 4>,
};
@group(0) @binding(0) var<uniform> BLOCK : BLOCK_t;

struct StorageBuffer_outv {
	outv : array<f32>,
};
@group(0) @binding(1) var<storage, read_write> outv : StorageBuffer_outv;


const COUNT : i32 = 4;

struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var sum : f32 = 0.0;
    for (var i : i32 = 0; (i < COUNT); i += 1) {
        sum = (sum + BLOCK.values[i].x);
    }
    outv.outv[0] = sum;
}

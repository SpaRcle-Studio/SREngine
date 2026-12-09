/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_outv {
	outv : array<f32>,
};
@group(0) @binding(0) var<storage, read_write> outv : StorageBuffer_outv;


const BASE : f32 = 2.0;
const DERIVED : f32 = (BASE * 3.0);
const ENABLED : bool = true;
const WEIGHTS : array<f32, 3> = array<f32, 3>(0.25, 0.5, 0.25);

struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var sum : f32 = 0.0;
    for (var i : i32 = 0; (i < 3); i += 1) {
        sum = (sum + WEIGHTS[i]);
    }
    if (ENABLED) {
        sum = (sum * DERIVED);
    }
    outv.outv[0] = sum;
}

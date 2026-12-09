/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_outv {
	outv : array<i32>,
};
@group(0) @binding(0) var<storage, read_write> outv : StorageBuffer_outv;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var a : i32 = 123;
    var b : i32 = 10;
    var q : i32 = (a / b);
    var r : i32 = (a % b);
    var c : i32 = (-123);
    var q2 : i32 = (c / b);
    var r2 : i32 = (c % b);
    outv.outv[0] = q;
    outv.outv[1] = r;
    outv.outv[2] = q2;
    outv.outv[3] = r2;
}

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
    var a : array<i32, 4> = array<i32, 4>(1, 2, 3, 4);
    var b : array<array<i32, 2>, 2> = array<array<i32, 2>, 2>(array<i32, 2>(10, 11), array<i32, 2>(20, 21));
    var c : array<array<f32, 3>, 2> = array<array<f32, 3>, 2>(array<f32, 3>(0.1, 0.2, 0.3), array<f32, 3>(1.1, 1.2, 1.3));
    var idx : i32 = ((a[0] + a[3]) - 3);
    var v0 : i32 = a[idx];
    var v1 : i32 = (b[0][1] + b[1][0]);
    var v2 : i32 = i32((c[1][2] * 10.0));
    outv.outv[0] = v0;
    outv.outv[1] = v1;
    outv.outv[2] = v2;
}

/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_outv {
	outv : array<i32>,
};
@group(0) @binding(0) var<storage, read_write> outv : StorageBuffer_outv;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

fn Sum(_sr_arg_a : i32, _sr_arg_b : i32) -> i32 {
    var a : i32 = _sr_arg_a;
    var b : i32 = _sr_arg_b;

    return (a + b);

}

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var i : i32 = 0;
    let _sr_increment0 = i;
    i += 1;
    var j : i32 = Sum(_sr_increment0, 2);
    let _sr_increment1 = i;
    i += 1;
    var k : i32 = (_sr_increment1 + (j * 3));
    i -= 1;
    outv.outv[0] = i;
    outv.outv[1] = j;
    outv.outv[2] = k;
}

/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_outv {
	outv : array<i32>,
};
@group(0) @binding(0) var<storage, read_write> outv : StorageBuffer_outv;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

fn F(_sr_arg_x : i32) -> i32 {
    var x : i32 = _sr_arg_x;

    return ((x * 2) + 1);

}

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var a : i32 = 2;
    var b : i32 = 3;
    var c : i32 = 4;
    var r0 : i32 = (a + (b * c));
    var r1 : i32 = ((a + b) * c);
    var r2 : i32 = (F(a) + (F(b) * F(c)));
    var r3 : i32 = ((a << 1u) + ((b >> 1u) * (c & 3)));
    var r4 : i32 = select((b - c), (b + c), (a == 2));
    outv.outv[0] = r0;
    outv.outv[1] = r1;
    outv.outv[2] = r2;
    outv.outv[3] = r3;
    outv.outv[4] = r4;
}

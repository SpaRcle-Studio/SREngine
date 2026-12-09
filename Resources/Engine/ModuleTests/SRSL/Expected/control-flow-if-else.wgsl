/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var a : i32 = 10;
    var b : i32 = 20;
    var c : i32 = 0;
    if ((a < b)) {
        c = 1;
    }
    else {
        c = 2;
    }
    if ((((a == 10) && (b == 20)) && (c == 1))) {
        c = (c + 100);
    }
    else if (((a != 10) || (b != 20))) {
        c = (c + 200);
    }
    else {
        c = (c + 300);
    }
    var ok : bool = ((c > 0) && (!(c < 0)));
    ok = (ok || (a == b));
}

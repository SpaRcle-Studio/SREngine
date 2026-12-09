/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_outv {
	outv : array<f32>,
};
@group(0) @binding(0) var<storage, read_write> outv : StorageBuffer_outv;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

/// Вспомогательные функции: в WGSL нет аналогов этих встроенных функций GLSL
fn sr_mat3_diag(s : f32) -> mat3x3<f32> {
	return mat3x3<f32>(vec3<f32>(s, 0.0, 0.0), vec3<f32>(0.0, s, 0.0), vec3<f32>(0.0, 0.0, s));
}

fn Sample(_sr_arg_x : f32) -> vec4<f32> {
    var x : f32 = _sr_arg_x;

    return vec4<f32>(x, (x * 2.0), (x * 3.0), 1.0);

}

fn IsGreaterOrEqual(_sr_arg_a : f32, _sr_arg_b : f32) -> bool {
    var a : f32 = _sr_arg_a;
    var b : f32 = _sr_arg_b;

    return (a >= b);

}

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var a : f32 = 2.0;
    var b : f32 = 1.0;
    var c : f32 = select(4.0, 3.0, (a >= b));
    var lessEqual : bool = (a <= b);
    var greaterEqual : bool = IsGreaterOrEqual(a, b);
    var d : f32 = (1.0 - (Sample(a).x * b));
    var e : vec3<f32> = (vec3<f32>(a) + Sample(b).xyz);
    a = (a * Sample(b).y);
    var m : mat3x3<f32> = sr_mat3_diag(f32(1.0));
    var f : f32 = (a + transpose(m)[0].x);
    var g : vec3<f32> = (m * vec3<f32>(a, b, c)).xyz;
    var h : f32 = ((vec3<f32>(a, b, c) * 2.0).y + 1.0);
    var k : f32 = select(select(3.0, 2.0, (b > 0.5)), 1.0, (a > 1.0));
    var l : f32 = (a - (-b));
    var n : f32 = (a + b);
    outv.outv[0] = c;
    outv.outv[1] = select(0.0, 1.0, lessEqual);
    outv.outv[2] = select(0.0, 1.0, greaterEqual);
    outv.outv[3] = d;
    outv.outv[4] = ((e.x + e.y) + e.z);
    outv.outv[5] = f;
    outv.outv[6] = (g.x + h);
    outv.outv[7] = ((k + l) + n);
}

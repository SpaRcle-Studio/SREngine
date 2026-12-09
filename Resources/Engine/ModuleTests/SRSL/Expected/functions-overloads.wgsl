/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct BLOCK_t {
	// (8 bytes) private
	scaleVector : vec2<f32>,
	// (4 bytes) private
	scaleScalar : f32,
};
@group(0) @binding(0) var<uniform> BLOCK : BLOCK_t;

struct StorageBuffer_outv {
	outv : array<f32>,
};
@group(0) @binding(1) var<storage, read_write> outv : StorageBuffer_outv;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

fn Scale(_sr_arg_value : f32) -> f32 {
    var value : f32 = _sr_arg_value;

    return (value * BLOCK.scaleScalar);

}

fn Scale_sr_overload1(_sr_arg_value : vec2<f32>) -> vec2<f32> {
    var value : vec2<f32> = _sr_arg_value;

    return (value * BLOCK.scaleVector);

}

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var scaled : vec2<f32> = Scale_sr_overload1(vec2<f32>(1.0, 2.0));
    outv.outv[0] = ((Scale(3.0) + scaled.x) + scaled.y);
}

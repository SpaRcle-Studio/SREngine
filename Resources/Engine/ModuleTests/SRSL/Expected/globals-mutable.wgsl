/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct BLOCK_t {
	// (4 bytes) private
	scale : f32,
};
@group(0) @binding(0) var<uniform> BLOCK : BLOCK_t;

struct StorageBuffer_outv {
	outv : array<f32>,
};
@group(0) @binding(1) var<storage, read_write> outv : StorageBuffer_outv;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

var<private> GLOBAL_INVOCATION_ID : vec3<u32>;
var<private> accumulated : f32;
var<private> counter : i32;

fn GetIndex() -> u32 {
    return GLOBAL_INVOCATION_ID.x;

}

fn Accumulate(_sr_arg_value : f32) {
    var value : f32 = _sr_arg_value;

    accumulated = (accumulated + value);
    counter = (counter + 1);
}

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    GLOBAL_INVOCATION_ID = global_id;
    accumulated = (BLOCK.scale * 2.0);
    counter = 0;
    Accumulate(1.0);
    Accumulate(f32(GetIndex()));
    outv.outv[0] = (accumulated + f32(counter));
}

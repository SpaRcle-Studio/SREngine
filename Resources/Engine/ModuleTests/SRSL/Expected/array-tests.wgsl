/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct BLOCK_t {
	// (16 bytes) private
	NDC_RECT : vec4<f32>,
};
@group(0) @binding(0) var<uniform> BLOCK : BLOCK_t;


const case_1_1 : i32 = 123456;
const array_case_1 : array<i32, 1> = array<i32, 1>(10);
const array_case_2 : array<array<i32, 16>, 1> = array<array<i32, 16>, 1>(array<i32, 16>(1, 2, 10, (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1), (-1)));

struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

fn IsMaskIncludedSubMask(_sr_arg_mask : i32, _sr_arg_subMask : i32) -> bool {
    var mask : i32 = _sr_arg_mask;
    var subMask : i32 = _sr_arg_subMask;

    _ = ((subMask & mask) != subMask);
    _ = (subMask != (subMask & mask));
    _ = (subMask == (subMask & mask));
    _ = ((subMask & mask) == subMask);
    return ((subMask & mask) == subMask);

}

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var sprite_vertices : array<vec2<f32>, 4> = array<vec2<f32>, 4>((BLOCK.NDC_RECT.xy + (vec2<f32>(0.0, 0.0) * BLOCK.NDC_RECT.zw)), (BLOCK.NDC_RECT.xy + (vec2<f32>(0.0, 1.0) * BLOCK.NDC_RECT.zw)), (BLOCK.NDC_RECT.xy + (vec2<f32>(1.0, 0.0) * BLOCK.NDC_RECT.zw)), (BLOCK.NDC_RECT.xy + (vec2<f32>(1.0, 1.0) * BLOCK.NDC_RECT.zw)));
    var value : bool = IsMaskIncludedSubMask(3, 1);
    var case_1_2 : i32 = 1111;
    case_1_2 = (case_1_2 + 123);
    case_1_2 = (case_1_2 + array_case_1[0]);
    case_1_2 = (case_1_2 + array_case_2[0][0]);
    case_1_2 = (case_1_2 + case_1_1);
    case_1_2 = (case_1_2 + ((case_1_1 + array_case_1[0]) + array_case_2[0][0]));
    var case_1 : i32 = ((array_case_1[0] + case_1_1) + case_1_2);
    var case_2 : i32 = array_case_2[0][0];
    var case_3 : i32 = 10;
    var case_4 : array<i32, 1> = array<i32, 1>(123);
    var case_5 : array<i32, 3> = array<i32, 3>(0x10, 0x20, 0x32);
    var case_6 : array<array<i32, 3>, 2> = array<array<i32, 3>, 2>(array<i32, 3>(0x10, 0x20, 0x32), array<i32, 3>(0x40, 0x50, 0x60));
    var case_7 : array<array<f32, 3>, 2> = array<array<f32, 3>, 2>(array<f32, 3>(0.1, 0.2, 0.3), array<f32, 3>(0.4, 0.5, 0.6));
    var case_8 : array<f32, 1> = array<f32, 1>(0.1);
}

/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct BLOCK_t {
	// (4 bytes) private
	elementCount : u32,
};
@group(0) @binding(0) var<uniform> BLOCK : BLOCK_t;

struct StorageBuffer_src {
	src : array<f32>,
};
@group(0) @binding(1) var<storage, read> src : StorageBuffer_src;

struct StorageBuffer_dst {
	dst : array<f32>,
};
@group(0) @binding(2) var<storage, read_write> dst : StorageBuffer_dst;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

var<private> GLOBAL_INVOCATION_ID : vec3<u32>;
var<private> WORK_GROUP_ID : vec3<u32>;
var<private> LOCAL_INVOCATION_INDEX : u32;

var<workgroup> shData : array<f32, 64>;
@compute @workgroup_size(64, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    GLOBAL_INVOCATION_ID = global_id;
    WORK_GROUP_ID = workgroup_id;
    LOCAL_INVOCATION_INDEX = local_index;
    var gid : u32 = GLOBAL_INVOCATION_ID.x;
    var tid : u32 = LOCAL_INVOCATION_INDEX;
    shData[tid] = select(0.0, src.src[gid], (gid < BLOCK.elementCount));
    workgroupBarrier();
    for (var s : u32 = 32u; (s > 0u); s = (s >> 1u)) {
        if ((tid < s)) {
            shData[tid] = (shData[tid] + shData[(tid + s)]);
        }
        workgroupBarrier();
    }
    if ((tid == 0u)) {
        dst.dst[WORK_GROUP_ID.x] = shData[0];
    }
}

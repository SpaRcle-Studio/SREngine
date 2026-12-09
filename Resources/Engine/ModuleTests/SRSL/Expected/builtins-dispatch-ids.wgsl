/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_outv {
	outv : array<vec4<u32>>,
};
@group(0) @binding(0) var<storage, read_write> outv : StorageBuffer_outv;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

var<private> GLOBAL_INVOCATION_ID : vec3<u32>;
var<private> WORK_GROUP_ID : vec3<u32>;
var<private> NUM_WORK_GROUPS : vec3<u32>;
var<private> LOCAL_INVOCATION_ID : vec3<u32>;

@compute @workgroup_size(4, 2, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    GLOBAL_INVOCATION_ID = global_id;
    WORK_GROUP_ID = workgroup_id;
    NUM_WORK_GROUPS = num_workgroups;
    LOCAL_INVOCATION_ID = local_id;
    var gid : vec3<u32> = GLOBAL_INVOCATION_ID;
    var lid : vec3<u32> = LOCAL_INVOCATION_ID;
    var wid : vec3<u32> = WORK_GROUP_ID;
    outv.outv[0] = vec4<u32>(gid, 1u);
    outv.outv[1] = vec4<u32>(lid, 1u);
    outv.outv[2] = vec4<u32>(wid, 1u);
    outv.outv[3] = vec4<u32>(NUM_WORK_GROUPS, 1u);
}

/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_outData {
	outData : array<i32>,
};
@group(0) @binding(0) var<storage, read_write> outData : StorageBuffer_outData;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    var i : i32 = 0;
    var acc : i32 = 0;
    loop {
        if (!((i < 10))) { break; }
        acc = (acc + i);
        i = (i + 1);
    }
    var j : i32 = 10;
    loop {
        if (!((j > 0))) { break; }
        acc = (acc - 1);
        j = (j - 1);
    }
    outData.outData[0] = i;
    outData.outData[1] = acc;
}

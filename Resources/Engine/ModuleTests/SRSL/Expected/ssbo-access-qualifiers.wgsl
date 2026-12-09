/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader type: Compute

struct StorageBuffer_inputBlock {
	inputScale : f32,
	inputValues : array<f32>,
};
@group(0) @binding(0) var<storage, read> inputBlock : StorageBuffer_inputBlock;

struct StorageBuffer_mixedBlock {
	mixedScale : f32,
	mixedInput : array<f32>,
};
@group(0) @binding(1) var<storage, read_write> mixedBlock : StorageBuffer_mixedBlock;

struct StorageBuffer_outputBlock {
	outputValues : array<f32>,
};
@group(0) @binding(2) var<storage, read_write> outputBlock : StorageBuffer_outputBlock;


struct VertexOutput {
	@builtin(position) position : vec4<f32>,
};

@compute @workgroup_size(1, 1, 1)
fn compute(@builtin(global_invocation_id) global_id : vec3<u32>, @builtin(workgroup_id) workgroup_id : vec3<u32>, @builtin(num_workgroups) num_workgroups : vec3<u32>, @builtin(local_invocation_id) local_id : vec3<u32>, @builtin(local_invocation_index) local_index : u32)  {
    mixedBlock.mixedScale = (mixedBlock.mixedInput[0] * 2.0);
    outputBlock.outputValues[0] = ((inputBlock.inputValues[0] * inputBlock.inputScale) + mixedBlock.mixedScale);
}

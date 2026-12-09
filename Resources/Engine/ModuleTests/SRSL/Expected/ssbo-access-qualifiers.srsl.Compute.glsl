/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

layout (set = 0, binding = 0) readonly coherent buffer StorageBuffer_inputBlock {
	float inputScale;
	float inputValues[];
};
layout (set = 0, binding = 1) buffer StorageBuffer_mixedBlock {
	float mixedInput[];
	float mixedScale;
};
layout (set = 0, binding = 2) buffer StorageBuffer_outputBlock {
	float outputValues[];
};

void main() {
    mixedScale = (mixedInput[0] * 2.0);
    outputValues[0] = ((inputValues[0] * inputScale) + mixedScale);
}
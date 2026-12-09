/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:
///		SR_TEST_ACTIVE_DEFINE = 

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

layout (set = 0, binding = 0) buffer StorageBuffer_outv {
	int outv[];
};

void main() {
    outv[0] = 1;
    outv[1] = 2;
    outv[2] = 3;
    outv[3] = 4;
}
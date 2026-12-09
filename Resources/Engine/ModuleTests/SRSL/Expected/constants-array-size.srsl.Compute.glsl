/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

const int COUNT = 4;


layout (std140, binding = 0) uniform BLOCK {
	// (64 bytes) private
	vec4 values[4];
};
layout (set = 0, binding = 1) buffer StorageBuffer_outv {
	float outv[];
};

void main() {
    float sum = 0.0;
    for (int i = 0; (i < COUNT); ++i) {
        (sum += values[i].x);
    }
    outv[0] = sum;
}
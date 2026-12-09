/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

layout (std140, binding = 0) uniform BLOCK {
	// (8 bytes) private
	vec2 scaleVector;
	// (4 bytes) private
	float scaleScalar;
};
layout (set = 0, binding = 1) buffer StorageBuffer_outv {
	float outv[];
};

float Scale(float value);
vec2 Scale(vec2 value);

float Scale(float value) {
    return (value * scaleScalar);

}

vec2 Scale(vec2 value) {
    return (value * scaleVector);

}

void main() {
    vec2 scaled = Scale(vec2(1.0, 2.0));
    outv[0] = ((Scale(3.0) + scaled.x) + scaled.y);
}
/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Vertex
/// Shader type: Line
/// Shader macros:

#version 450

layout (location = 0) out vec4 lineColor;
int VERTEX_INDEX;

layout (std140, binding = 0) uniform SHARED {
	// (64 bytes) private
	mat4 PROJECTION_MATRIX;
	// (64 bytes) private
	mat4 VIEW_MATRIX;
};
layout (set = 0, binding = 1) readonly buffer StorageBuffer_lines {
	vec3 points[];
};

vec4 OUT_POSITION;

void main() {
    VERTEX_INDEX = gl_VertexIndex;

    uint idx = ((gl_InstanceIndex * 2u) + uint(VERTEX_INDEX));
    vec3 p = points[idx];
    lineColor = vec4(abs(p), 1.0);
    OUT_POSITION = ((PROJECTION_MATRIX * VIEW_MATRIX) * vec4(p, 1.0));

    gl_Position = OUT_POSITION;
}
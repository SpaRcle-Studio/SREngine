/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Vertex
/// Shader type: Spatial
/// Shader macros:

#version 450

layout (location = 0) in vec3 VERTEX_INPUT;
layout (location = 1) in vec3 NORMAL_INPUT;
layout (location = 2) in vec2 UV_INPUT;

layout (location = 0) out vec2 vUv;
vec3 VERTEX;
vec3 NORMAL;
vec2 UV;

layout (std140, binding = 0) uniform SHARED {
	// (64 bytes) private
	mat4 PROJECTION_MATRIX;
	// (64 bytes) private
	mat4 VIEW_MATRIX;
};
layout (std140, binding = 1) uniform BLOCK {
	// (64 bytes) private
	mat4 MODEL_MATRIX;
	// (16 bytes) public
	vec4 TintColor;
};

vec4 OUT_POSITION;

void main() {
    VERTEX = VERTEX_INPUT;
    NORMAL = NORMAL_INPUT;
    UV = UV_INPUT;

    vUv = UV;
    vec3 p = VERTEX;
    (p += (NORMAL * 0.01));
    VERTEX = (MODEL_MATRIX * vec4(p, 1.0)).xyz;
    OUT_POSITION = ((PROJECTION_MATRIX * VIEW_MATRIX) * vec4(VERTEX, 1.0));

    gl_Position = OUT_POSITION;
}
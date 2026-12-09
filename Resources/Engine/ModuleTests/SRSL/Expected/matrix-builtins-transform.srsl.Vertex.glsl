/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Vertex
/// Shader type: Spatial
/// Shader macros:

#version 450

layout (location = 0) in vec3 VERTEX_INPUT;
layout (location = 1) in vec3 NORMAL_INPUT;

layout (location = 0) out vec3 NORMAL;
vec3 VERTEX;

layout (std140, binding = 0) uniform SHARED {
	// (64 bytes) private
	mat4 PROJECTION_MATRIX;
	// (64 bytes) private
	mat4 VIEW_MATRIX;
};
layout (std140, binding = 1) uniform BLOCK {
	// (64 bytes) private
	mat4 MODEL_MATRIX;
	// (4 bytes) public
	float Scale;
};

vec4 OUT_POSITION;

void main() {
    VERTEX = VERTEX_INPUT;
    NORMAL = NORMAL_INPUT;

    vec3 p = (VERTEX * Scale);
    vec4 world = (MODEL_MATRIX * vec4(p, 1.0));
    vec4 view = (VIEW_MATRIX * world);
    OUT_POSITION = (PROJECTION_MATRIX * view);
    VERTEX = world.xyz;

    gl_Position = OUT_POSITION;
}
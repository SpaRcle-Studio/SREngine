/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Vertex
/// Shader type: Skybox
/// Shader macros:

#version 450

layout (location = 0) in vec3 VERTEX_INPUT;

layout (location = 0) out vec3 VERTEX;

layout (std140, binding = 0) uniform SHARED {
	// (64 bytes) private
	mat4 PROJECTION_MATRIX;
	// (64 bytes) private
	mat4 VIEW_NO_TRANSLATE_MATRIX;
};

vec4 OUT_POSITION;

void main() {
    VERTEX = VERTEX_INPUT;

    OUT_POSITION = ((PROJECTION_MATRIX * VIEW_NO_TRANSLATE_MATRIX) * vec4(VERTEX, 1.0)).xyww;

    gl_Position = OUT_POSITION;
}
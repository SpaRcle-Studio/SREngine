/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Fragment
/// Shader type: Line
/// Shader macros:

#version 450

layout (location = 0) in vec4 lineColor;

vec4 COLOR;

vec4 COLOR_INDEX_0; /// emulate location 0

void main() {
    COLOR = lineColor;

    COLOR_INDEX_0 = COLOR;
}
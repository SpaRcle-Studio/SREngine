/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

layout (std140, binding = 0) uniform BLOCK {
	// (4 bytes) private
	float scale;
};
layout (set = 0, binding = 1) buffer StorageBuffer_outv {
	float outv[];
};

float accumulated;
int counter;

uvec3 GLOBAL_INVOCATION_ID;

uint GetIndex();
void Accumulate(float value);

uint GetIndex() {
    return GLOBAL_INVOCATION_ID.x;

}

void Accumulate(float value) {
    (accumulated += value);
    (counter += 1);
}

void main() {
    GLOBAL_INVOCATION_ID = gl_GlobalInvocationID;
    accumulated = (scale * 2.0);

    counter = 0;
    Accumulate(1.0);
    Accumulate(float(GetIndex()));
    outv[0] = (accumulated + float(counter));
}
/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

const float BASE = 2.0;

const float DERIVED = (BASE * 3.0);

const bool ENABLED = true;

const float[3] WEIGHTS = { 
        0.25,
        0.5,
        0.25
    };


layout (set = 0, binding = 0) buffer StorageBuffer_outv {
	float outv[];
};

void main() {
    float sum = 0.0;
    for (int i = 0; (i < 3); ++i) {
        (sum += WEIGHTS[i]);
    }
    if (ENABLED) {
        (sum *= DERIVED);
    }
    outv[0] = sum;
}
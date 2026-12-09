/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

layout (set = 0, binding = 0) buffer StorageBuffer_outv {
	int outv[];
};

int Sum(int a, int b);

int Sum(int a, int b) {
    return (a + b);

}

void main() {
    int i = 0;
    int j = Sum(i++, 2);
    int k = (i++ + (j * 3));
    i--;
    outv[0] = i;
    outv[1] = j;
    outv[2] = k;
}
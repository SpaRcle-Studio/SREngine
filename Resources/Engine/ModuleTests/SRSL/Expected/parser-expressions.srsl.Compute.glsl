/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

layout (set = 0, binding = 0) buffer StorageBuffer_outv {
	float outv[];
};

vec4 Sample(float x);
bool IsGreaterOrEqual(float a, float b);

vec4 Sample(float x) {
    return vec4(x, (x * 2.0), (x * 3.0), 1.0);

}

bool IsGreaterOrEqual(float a, float b) {
    return (a >= b);

}

void main() {
    float a = 2.0;
    float b = 1.0;
    float c = ((a >= b) ? 3.0 : 4.0);
    bool lessEqual = (a <= b);
    bool greaterEqual = IsGreaterOrEqual(a, b);
    float d = (1.0 - (Sample(a).x * b));
    vec3 e = (vec3(a) + Sample(b).xyz);
    (a *= Sample(b).y);
    mat3 m = mat3(1.0);
    float f = (a + transpose(m)[0].x);
    vec3 g = (m * vec3(a, b, c)).xyz;
    float h = ((vec3(a, b, c) * 2.0).y + 1.0);
    float k = ((a > 1.0) ? 1.0 : ((b > 0.5) ? 2.0 : 3.0));
    float l = (a - (-b));
    float n = (a + b);
    outv[0] = c;
    outv[1] = (lessEqual ? 1.0 : 0.0);
    outv[2] = (greaterEqual ? 1.0 : 0.0);
    outv[3] = d;
    outv[4] = ((e.x + e.y) + e.z);
    outv[5] = f;
    outv[6] = (g.x + h);
    outv[7] = ((k + l) + n);
}
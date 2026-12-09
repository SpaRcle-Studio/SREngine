/// [WARNING: THIS FILE WAS CREATED BY SRSL CODE GENERATION]

/// Shader stage: Compute
/// Shader type: Compute
/// Shader macros:

#version 450

layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;

layout (set = 0, binding = 0) buffer StorageBuffer_outv {
	int outv[];
};

int ClampInt(int v, int lo, int hi);
int Fib(int n);

int ClampInt(int v, int lo, int hi) {
    if ((v < lo)) {
        return lo;

    }
    if ((v > hi)) {
        return hi;

    }
    return v;

}

int Fib(int n) {
    if ((n <= 1)) {
        return n;

    }
    int previous = 0;
    int current = 1;
    for (int i = 2; (i <= n); ++i) {
        int next = (previous + current);
        previous = current;
        current = next;
    }
    return current;

}

void main() {
    int a = ClampInt((-10), 0, 5);
    int b = ClampInt(123, 0, 5);
    int c = ClampInt(3, 0, 5);
    int f = Fib(7);
    outv[0] = a;
    outv[1] = b;
    outv[2] = c;
    outv[3] = f;
}
#include "Perlin.h"
#include <math.h>
#include <random>
#include <numeric>

void initPerlin(unsigned int seed, int* permArray) {
    int p[256];
    std::iota(p, p + 256, 0);

    std::mt19937 gen(seed);
    for (int i = 255; i > 0; i--) {
        std::uniform_int_distribution<int> dist(0, i);
        int swapIndex = dist(gen);
        int temp = p[i];
        p[i] = p[swapIndex];
        p[swapIndex] = temp;
    }

    for (int i = 0; i < 512; i++) {
        permArray[i] = p[i & 255];
    }
}

float fade(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
float PerlinLerp(float t, float a, float b) { return a + t * (b - a); }
float grad(int hash, float x, float y, float z) {
    int h = hash & 15;
    float u = h < 8 ? x : y, v = h < 4 ? y : h == 12 || h == 14 ? x : z;
    return ((h & 1) == 0 ? u : -u) + ((h & 2) == 0 ? v : -v);
}
float perlin(float x, float y, float z, const int* perm) {
    float fx = floorf(x), fy = floorf(y), fz = floorf(z);
    int X = (int)fx & 255, Y = (int)fy & 255, Z = (int)fz & 255;
    x -= fx; y -= fy; z -= fz;
    float u = fade(x), v = fade(y), w = fade(z);
    int A = perm[X] + Y, AA = perm[A] + Z, AB = perm[A + 1] + Z;
    int B = perm[X + 1] + Y, BA = perm[B] + Z, BB = perm[B + 1] + Z;
    return PerlinLerp(w, PerlinLerp(v, PerlinLerp(u, grad(perm[AA], x, y, z),
        grad(perm[BA], x - 1, y, z)),
        PerlinLerp(u, grad(perm[AB], x, y - 1, z),
            grad(perm[BB], x - 1, y - 1, z))),
        PerlinLerp(v, PerlinLerp(u, grad(perm[AA + 1], x, y, z - 1),
            grad(perm[BA + 1], x - 1, y, z - 1)),
            PerlinLerp(u, grad(perm[AB + 1], x, y - 1, z - 1),
                grad(perm[BB + 1], x - 1, y - 1, z - 1))));
}

static constexpr float GRAD3[16][3] = {
    { 1.0f,  1.0f,  0.0f}, {-1.0f,  1.0f,  0.0f}, { 1.0f, -1.0f,  0.0f}, {-1.0f, -1.0f,  0.0f},
    { 1.0f,  0.0f,  1.0f}, {-1.0f,  0.0f,  1.0f}, { 1.0f,  0.0f, -1.0f}, {-1.0f,  0.0f, -1.0f},
    { 0.0f,  1.0f,  1.0f}, { 0.0f, -1.0f,  1.0f}, { 0.0f,  1.0f, -1.0f}, { 0.0f, -1.0f, -1.0f},
    { 1.0f,  1.0f,  0.0f}, { 0.0f, -1.0f,  1.0f}, {-1.0f,  1.0f,  0.0f}, { 0.0f, -1.0f, -1.0f}
};

void perlinGrad2D(float x, float y, float z, const int* perm, float& outDx, float& outDy) {
    const float flX = floorf(x), flY = floorf(y), flZ = floorf(z);
    const int X = (int)flX & 255, Y = (int)flY & 255, Z = (int)flZ & 255;
    const float fx = x - flX, fy = y - flY, fz = z - flZ;

    const float u = fade(fx), v = fade(fy), w = fade(fz);
    const float du = 30.0f * fx * fx * (fx * (fx - 2.0f) + 1.0f);
    const float dv = 30.0f * fy * fy * (fy * (fy - 2.0f) + 1.0f);

    const int A = perm[X] + Y, AA = perm[A] + Z, AB = perm[A + 1] + Z;
    const int B = perm[X + 1] + Y, BA = perm[B] + Z, BB = perm[B + 1] + Z;

    const float* g000 = GRAD3[perm[AA]     & 15];
    const float* g100 = GRAD3[perm[BA]     & 15];
    const float* g010 = GRAD3[perm[AB]     & 15];
    const float* g110 = GRAD3[perm[BB]     & 15];
    const float* g001 = GRAD3[perm[AA + 1] & 15];
    const float* g101 = GRAD3[perm[BA + 1] & 15];
    const float* g011 = GRAD3[perm[AB + 1] & 15];
    const float* g111 = GRAD3[perm[BB + 1] & 15];

    const float fx1 = fx - 1.0f, fy1 = fy - 1.0f, fz1 = fz - 1.0f;
    const float n000 = g000[0] * fx  + g000[1] * fy  + g000[2] * fz;
    const float n100 = g100[0] * fx1 + g100[1] * fy  + g100[2] * fz;
    const float n010 = g010[0] * fx  + g010[1] * fy1 + g010[2] * fz;
    const float n110 = g110[0] * fx1 + g110[1] * fy1 + g110[2] * fz;
    const float n001 = g001[0] * fx  + g001[1] * fy  + g001[2] * fz1;
    const float n101 = g101[0] * fx1 + g101[1] * fy  + g101[2] * fz1;
    const float n011 = g011[0] * fx  + g011[1] * fy1 + g011[2] * fz1;
    const float n111 = g111[0] * fx1 + g111[1] * fy1 + g111[2] * fz1;

    const float gxLerp = PerlinLerp(w,
        PerlinLerp(v, PerlinLerp(u, g000[0], g100[0]), PerlinLerp(u, g010[0], g110[0])),
        PerlinLerp(v, PerlinLerp(u, g001[0], g101[0]), PerlinLerp(u, g011[0], g111[0])));
    const float gyLerp = PerlinLerp(w,
        PerlinLerp(v, PerlinLerp(u, g000[1], g100[1]), PerlinLerp(u, g010[1], g110[1])),
        PerlinLerp(v, PerlinLerp(u, g001[1], g101[1]), PerlinLerp(u, g011[1], g111[1])));

    outDx = gxLerp + du * PerlinLerp(w, PerlinLerp(v, n100 - n000, n110 - n010), PerlinLerp(v, n101 - n001, n111 - n011));
    outDy = gyLerp + dv * PerlinLerp(w, PerlinLerp(u, n010 - n000, n110 - n100), PerlinLerp(u, n011 - n001, n111 - n101));
}

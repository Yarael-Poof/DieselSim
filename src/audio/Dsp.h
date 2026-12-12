#pragma once
// Small, allocation-free DSP building blocks for real-time synthesis.

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ds::dsp {

constexpr float kTwoPi = 6.283185307179586f;

struct Noise
{
    uint32_t s = 0x9E3779B9u;
    explicit Noise(uint32_t seed = 0x9E3779B9u) : s(seed | 1u) {}
    float next() // white, -1..1
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return (float) (int32_t) s * (1.0f / 2147483648.0f);
    }
    float uni() { return 0.5f * (next() + 1.0f); } // 0..1
};

struct OnePole
{
    float a = 1.0f, z = 0.0f;
    void setCutoff(float fc, float fs) { a = 1.0f - std::exp(-kTwoPi * fc / fs); }
    float lp(float x) { z += a * (x - z); return z; }
    float hp(float x) { return x - lp(x); }
};

// RBJ cookbook biquad, transposed direct form II.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void setBandpass(float f, float q, float fs) // 0 dB peak gain
    {
        const float w = kTwoPi * clampF(f, fs) / fs, al = std::sin(w) / (2.0f * q), a0 = 1.0f + al;
        b0 = al / a0; b1 = 0; b2 = -al / a0; a1 = -2.0f * std::cos(w) / a0; a2 = (1.0f - al) / a0;
    }
    void setLowpass(float f, float q, float fs)
    {
        const float w = kTwoPi * clampF(f, fs) / fs, al = std::sin(w) / (2.0f * q), c = std::cos(w), a0 = 1.0f + al;
        b0 = (1.0f - c) * 0.5f / a0; b1 = (1.0f - c) / a0; b2 = b0; a1 = -2.0f * c / a0; a2 = (1.0f - al) / a0;
    }
    void setHighpass(float f, float q, float fs)
    {
        const float w = kTwoPi * clampF(f, fs) / fs, al = std::sin(w) / (2.0f * q), c = std::cos(w), a0 = 1.0f + al;
        b0 = (1.0f + c) * 0.5f / a0; b1 = -(1.0f + c) / a0; b2 = b0; a1 = -2.0f * c / a0; a2 = (1.0f - al) / a0;
    }
    float process(float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    static float clampF(float f, float fs) { return f < 10.0f ? 10.0f : (f > 0.45f * fs ? 0.45f * fs : f); }
};

// Two-pole resonator. An impulse of 1 produces a decaying sine of peak ~1.
struct Resonator
{
    float c1 = 0, c2 = 0, g = 0, y1 = 0, y2 = 0;
    void set(float f, float t60, float fs)
    {
        const float r = std::exp(-6.9078f / (t60 * fs));
        const float w = kTwoPi * Biquad::clampF(f, fs) / fs;
        c1 = 2.0f * r * std::cos(w);
        c2 = -r * r;
        g = std::sin(w);
    }
    float process(float x)
    {
        const float y = g * x + c1 * y1 + c2 * y2;
        y2 = y1; y1 = y;
        return y;
    }
};

// A bank of resonant modes: the "body" of a metal part struck by an excitation.
template <int N>
struct ModalBank
{
    std::array<Resonator, N> modes;
    std::array<float, N> gains {};
    void set(const float (&freqs)[N], const float (&t60s)[N], const float (&g)[N], float fs, float freqScale = 1.0f)
    {
        for (int i = 0; i < N; ++i) { modes[(size_t) i].set(freqs[i] * freqScale, t60s[i], fs); gains[(size_t) i] = g[i]; }
    }
    float process(float x)
    {
        float y = 0;
        for (int i = 0; i < N; ++i) y += gains[(size_t) i] * modes[(size_t) i].process(x);
        return y;
    }
};

struct DelayLine
{
    std::vector<float> buf;
    int mask = 0, w = 0;
    void init(int maxSamples)
    {
        int n = 1;
        while (n < maxSamples) n <<= 1;
        buf.assign((size_t) n, 0.0f);
        mask = n - 1;
        w = 0;
    }
    void write(float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }
    float read(float delay) const // fractional, delay >= 1
    {
        const float rp = (float) w - delay;
        const int i = (int) std::floor(rp);
        const float f = rp - (float) i;
        const float a = buf[(size_t) (i & mask)], b = buf[(size_t) ((i + 1) & mask)];
        return a + (b - a) * f;
    }
};

struct DcBlocker
{
    float x1 = 0, y1 = 0, r = 0.9991f;
    // -3 dB corner. Keep it well below the lowest firing frequency (~25 Hz at idle).
    void setCutoff(float fc, float fs) { r = std::exp(-kTwoPi * fc / fs); }
    float process(float x) { const float y = x - x1 + r * y1; x1 = x; y1 = y; return y; }
};

inline float softClip(float x) // smooth, |y| < 1
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

inline float fastSin(float phase01) { return std::sin(kTwoPi * phase01); }

} // namespace ds::dsp

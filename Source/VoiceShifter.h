#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>

// Phase vocoder: pitch shift + independent formant shift (cepstral envelope).
// Latency = N samples. One instance per channel.
class VoiceShifter
{
public:
    static constexpr int order   = 11;
    static constexpr int N       = 1 << order;   // 2048
    static constexpr int H       = N / 4;        // hop
    static constexpr int half    = N / 2;
    static constexpr int overlap = N / H;
    static constexpr float twoPi = 6.28318530718f;
    static constexpr float pi    = 3.14159265359f;

    VoiceShifter() : fft (order)
    {
        for (int i = 0; i < N; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (twoPi * (float) i / (float) N);
        reset();
    }

    void prepare (double sr)
    {
        sampleRate = sr;
        lifter     = juce::jmax (8, (int) (sr / 500.0));   // envelope smoothness
        breathBin  = juce::jlimit (1, half - 1, (int) (1500.0 * N / sr));
        reset();
    }

    void reset()
    {
        inFifo.fill (0); outFifo.fill (0); acc.fill (0);
        lastPhase.fill (0); sumPhase.fill (0);
        rover = N - H;
    }

    // tone: -1 (rough) ... +1 (soft)
    void setParams (float pitchRatioIn, float formantRatioIn, float toneIn)
    {
        pitchRatio   = pitchRatioIn;
        formantRatio = formantRatioIn;
        tone         = toneIn;
    }

    float process (float in)
    {
        inFifo[(size_t) rover] = in;
        const float out = outFifo[(size_t) (rover - (N - H))];
        ++rover;
        if (rover >= N)
        {
            rover = N - H;
            processFrame();
        }
        return out;
    }

private:
    void mirror()
    {
        for (int k = 1; k < half; ++k)
        {
            ws[(size_t) (2 * (N - k))]     =  ws[(size_t) (2 * k)];
            ws[(size_t) (2 * (N - k) + 1)] = -ws[(size_t) (2 * k + 1)];
        }
    }

    float rand01s() // -1..1
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (rng & 0xFFFFFF) / (float) 0x7FFFFF - 1.0f;
    }

    void processFrame()
    {
        // ---- analysis ----
        for (int k = 0; k < N; ++k)
            ws[(size_t) k] = inFifo[(size_t) k] * window[(size_t) k];
        for (int k = N; k < 2 * N; ++k)
            ws[(size_t) k] = 0.0f;

        fft.performRealOnlyForwardTransform (ws.data(), true);

        const float expct = twoPi * (float) H / (float) N;

        for (int k = 0; k <= half; ++k)
        {
            const float re = ws[(size_t) (2 * k)];
            const float im = ws[(size_t) (2 * k + 1)];
            const float mag = std::sqrt (re * re + im * im);
            const float ph  = std::atan2 (im, re);

            float d = ph - lastPhase[(size_t) k] - (float) k * expct;
            lastPhase[(size_t) k] = ph;
            d -= twoPi * std::round (d / twoPi);

            anaFreq[(size_t) k] = (float) k + d * (float) overlap / twoPi;
            anaMag[(size_t) k]  = mag;
            logMag[(size_t) k]  = std::log (mag + 1e-7f);
        }

        // ---- spectral envelope via cepstrum ----
        for (int k = 0; k <= half; ++k)
        {
            ws[(size_t) (2 * k)]     = logMag[(size_t) k];
            ws[(size_t) (2 * k + 1)] = 0.0f;
        }
        mirror();
        fft.performRealOnlyInverseTransform (ws.data());

        for (int n = lifter + 1; n < N - lifter; ++n)
            ws[(size_t) n] = 0.0f;
        for (int n = N; n < 2 * N; ++n)
            ws[(size_t) n] = 0.0f;

        fft.performRealOnlyForwardTransform (ws.data(), true);
        for (int k = 0; k <= half; ++k)
            env[(size_t) k] = std::exp (ws[(size_t) (2 * k)]);

        // ---- pitch shift of the "flattened" spectrum ----
        for (int j = 0; j <= half; ++j)
        {
            synFine[(size_t) j] = 0.0f;
            synFreq[(size_t) j] = (float) j;
        }
        for (int k = 0; k <= half; ++k)
        {
            const int idx = (int) ((float) k * pitchRatio + 0.5f);
            if (idx >= 0 && idx <= half)
            {
                synFine[(size_t) idx] += anaMag[(size_t) k] / (env[(size_t) k] + 1e-7f);
                synFreq[(size_t) idx]  = anaFreq[(size_t) k] * pitchRatio;
            }
        }

        // ---- new envelope (formant shift) + tone, then synthesis ----
        const float soft   = juce::jmax (0.0f, tone);
        const float breath = 0.7f * soft;

        for (int j = 0; j <= half; ++j)
        {
            const float src = (float) j / formantRatio;
            const int   i0  = (int) src;
            float e;
            if (i0 >= half) e = env[(size_t) half];
            else
            {
                const float fr = src - (float) i0;
                e = env[(size_t) i0] * (1.0f - fr) + env[(size_t) (i0 + 1)] * fr;
            }

            const float x    = (float) j / (float) half;
            const float tilt = std::pow (10.0f, -6.0f * tone * x / 20.0f); // soft: darker, rough: brighter
            const float mag  = synFine[(size_t) j] * e * tilt;

            const float dev = synFreq[(size_t) j] - (float) j;
            sumPhase[(size_t) j] += dev * twoPi / (float) overlap + (float) j * expct;
            sumPhase[(size_t) j] -= twoPi * std::round (sumPhase[(size_t) j] / twoPi);

            float ph = sumPhase[(size_t) j];
            if (breath > 0.0f && j >= breathBin)
                ph += breath * pi * rand01s();   // random phase on highs = breathy

            ws[(size_t) (2 * j)]     = mag * std::cos (ph);
            ws[(size_t) (2 * j + 1)] = mag * std::sin (ph);
        }
        ws[1] = 0.0f;
        ws[(size_t) (2 * half + 1)] = 0.0f;
        mirror();
        fft.performRealOnlyInverseTransform (ws.data());

        // ---- overlap-add (Hann^2, overlap 4 => sum 1.5) ----
        const float scale = 1.0f / 1.5f;
        for (int k = 0; k < N; ++k)
            acc[(size_t) k] += window[(size_t) k] * ws[(size_t) k] * scale;

        for (int k = 0; k < H; ++k)
            outFifo[(size_t) k] = acc[(size_t) k];

        std::memmove (acc.data(), acc.data() + H, (size_t) N * sizeof (float));
        std::memmove (inFifo.data(), inFifo.data() + H, (size_t) (N - H) * sizeof (float));
    }

    juce::dsp::FFT fft;
    double sampleRate = 44100.0;
    int lifter = 88, breathBin = 70, rover = N - H;
    float pitchRatio = 1.0f, formantRatio = 1.0f, tone = 0.0f;
    uint32_t rng = 22222u;

    std::array<float, N>     window {}, inFifo {}, logMag_unused {};
    std::array<float, H>     outFifo {};
    std::array<float, 2 * N> ws {}, acc {};
    std::array<float, half + 1> lastPhase {}, sumPhase {}, anaFreq {}, anaMag {},
                                logMag {}, env {}, synFine {}, synFreq {};
};

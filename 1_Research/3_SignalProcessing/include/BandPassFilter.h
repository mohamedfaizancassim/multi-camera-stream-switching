// voice_bandpass.h
//
// A simple, cheap bandpass filter tuned for human speech, built from
// cascaded biquad sections (RBJ Audio EQ Cookbook coefficients).
//
// Usage with miniaudio:
//
//     VoiceBandpass filter;
//     filter.init(device.sampleRate, 100.0f, 4000.0f, 1.5f, /*stages=*/2);
//
//     // inside your data_callback, after you receive pInput as float32:
//     float* samples = (float*)pInput;
//     for (ma_uint32 i = 0; i < frameCount * channels; i++) {
//         samples[i] = filter.process(samples[i], channelIndex);
//     }
//
// Notes on choosing cutoffs:
//   - 300 Hz - 3400 Hz  -> "telephone" voice band, very intelligible,
//                          aggressively strips rumble and hiss. Good if
//                          you only care about speech clarity.
//   - 80/100 Hz - 8000 Hz -> fuller, more natural voice, still removes
//                          low rumble (AC hum, desk thumps, plosive pops)
//                          and high-frequency hiss/room noise.
//   Start with 100-4000 Hz for a natural-but-clean voice sound, and
//   narrow toward 300-3400 Hz if you specifically want to suppress
//   background noise/music bleed as much as possible.
//
// This is NOT a replacement for a proper noise gate/denoiser -- it's a
// static frequency-domain filter, so it will not remove broadband noise
// or other voices inside the passband. It's a good, cheap first stage.

#pragma once
#include <cmath>
#include <vector>
#include <cstdint>

struct BiquadCoeffs {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

struct BiquadState {
    float x1 = 0, x2 = 0, y1 = 0, y2 = 0;

    inline float process(float x, const BiquadCoeffs& c) {
        float y = c.b0 * x + c.b1 * x1 + c.b2 * x2 - c.a1 * y1 - c.a2 * y2;
        x2 = x1; x1 = x;
        y2 = y1; y1 = y;
        return y;
    }
};

// Computes RBJ "constant skirt gain, peak gain = Q" bandpass coefficients.
inline BiquadCoeffs makeBandpass(float sampleRate, float centerHz, float q) {
    BiquadCoeffs c;
    float w0 = 2.0f * (float)M_PI * centerHz / sampleRate;
    float alpha = std::sin(w0) / (2.0f * q);
    float cosw0 = std::cos(w0);

    float b0 = alpha;
    float b1 = 0.0f;
    float b2 = -alpha;
    float a0 = 1.0f + alpha;
    float a1 = -2.0f * cosw0;
    float a2 = 1.0f - alpha;

    c.b0 = b0 / a0;
    c.b1 = b1 / a0;
    c.b2 = b2 / a0;
    c.a1 = a1 / a0;
    c.a2 = a2 / a0;
    return c;
}

class VoiceBandpass {
public:
    // sampleRate: your ma_device's actual sample rate (e.g. 48000)
    // lowHz/highHz: passband edges, see notes above
    // resonance: Q per stage; 0.7-1.5 is a reasonable range (higher = narrower/steeper)
    // stages: number of cascaded bandpass biquads per channel (1-3 typical;
    //         2 gives a noticeably steeper rolloff without much CPU cost)
    // channels: number of interleaved channels miniaudio is giving you
    void init(float sampleRate, float lowHz, float highHz, float resonance,
              int stages, int channels) {
        m_channels = channels;
        m_stages = stages;

        float centerHz = std::sqrt(lowHz * highHz); // geometric center
        float bandwidthOctaves = std::log2(highHz / lowHz);
        // Convert desired bandwidth into an effective Q, then let the
        // per-stage `resonance` further sharpen it.
        float q = centerHz / (highHz - lowHz);
        q *= resonance;

        m_coeffs = makeBandpass(sampleRate, centerHz, q);

        m_state.assign((size_t)channels * (size_t)stages, BiquadState{});
    }

    // Call once per interleaved sample. `channel` is the channel index
    // (0..channels-1) of the sample you're passing in.
    inline float process(float sample, int channel) {
        float x = sample;
        for (int s = 0; s < m_stages; s++) {
            BiquadState& st = m_state[(size_t)channel * m_stages + s];
            x = st.process(x, m_coeffs);
        }
        return x;
    }

    // Convenience: filter an entire interleaved float32 buffer in place.
    inline void processBuffer(float* interleaved, uint32_t frameCount) {
        for (uint32_t i = 0; i < frameCount; i++) {
            for (int ch = 0; ch < m_channels; ch++) {
                float& s = interleaved[i * m_channels + ch];
                s = process(s, ch);
            }
        }
    }

private:
    BiquadCoeffs m_coeffs;
    std::vector<BiquadState> m_state;
    int m_channels = 1;
    int m_stages = 1;
};
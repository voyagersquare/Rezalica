#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "SamplerEngine.h"
#include <cmath>

namespace rz
{
/** MUNJA's sound: a FET compressor / peak limiter in the style of the classic 1176-type units.
    - Fixed threshold: INPUT drives the pad into the FET gain-reduction stage (more INPUT = more compression
      and more colour), OUTPUT is the make-up gain of the compressed signal.
    - ATTACK 1..7 (20 us .. 800 us, 7 = fastest) and RELEASE 1..7 (50 ms .. 1.1 s, 7 = fastest), as on the
      hardware: clockwise is faster. The release is a little program dependent (slower after heavy reduction).
    - RATIO 4 / 8 / 12 / 20 (higher ratio = higher threshold, harder knee) and ALL ("all buttons in"): a very hard,
      overshooting curve, the attack lets the hit through, faster release and much more distortion.
    - MIX (dry / wet parallel compression), a high-pass filter in the detector (SC HPF), STEREO LINK / DUAL MONO /
      MID-SIDE, REVISION (BLUE = the early aggressive one, BLACK = the cleaner one, CLEAN = no colour),
      DRIVE (extra saturation) and OVERSAMPLING 1x / 2x / 4x for the nonlinear part.
    The dry signal goes through the same oversampling filters, so MIX never comb-filters. */
class MunjaDsp
{
public:
    static constexpr int chunk = 512;

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        for (int i = 0; i < 2; ++i)
        {
            os[(size_t) i] = std::make_unique<juce::dsp::Oversampling<float>> (2, (size_t) (i + 1),
                                juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
            os[(size_t) i]->initProcessing ((size_t) chunk);
        }
        dryOs.setSize (2, chunk * 4);
        reset();
    }

    void reset()
    {
        for (auto& e : env) e = 0.0f;
        for (auto& g : grState) g = 0.0f;
        for (auto& s : hpf) s = {};
        for (auto& o : os) if (o != nullptr) o->reset();
        inGain.reset (sampleRate, 0.05);
        outGain.reset (sampleRate, 0.05);
        mixValue.reset (sampleRate, 0.05);
        lastFactor = -1;
        first = true;
        peakIn = peakOut = 0.0f;
    }

    /** Processes the pad's audio in place; returns the gain reduction now (dB, positive). */
    float process (juce::AudioBuffer<float>& b, int numSamples, const PadMunja& p)
    {
        const float inDb = inputDb (p.input.load());
        const float outDb = outputDb (p.output.load());
        if (first)
        {
            inGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (inDb));
            outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outDb));
            mixValue.setCurrentAndTargetValue (juce::jlimit (0.0f, 1.0f, p.mix.load()));
            first = false;
        }
        inGain.setTargetValue (juce::Decibels::decibelsToGain (inDb));
        outGain.setTargetValue (juce::Decibels::decibelsToGain (outDb));
        mixValue.setTargetValue (juce::jlimit (0.0f, 1.0f, p.mix.load()));

        const int factorSel = os[0] != nullptr ? juce::jlimit (0, 2, p.oversampling.load()) : 0;
        if (factorSel != lastFactor)
        {
            if (factorSel > 0) os[(size_t) (factorSel - 1)]->reset();
            for (auto& s : hpf) s = {};
            lastFactor = factorSel;
        }
        const int factor = 1 << factorSel;
        setupBlock (p, sampleRate * factor);

        maxGr = 0.0f;
        peakIn = peakOut = 0.0f;
        for (int start = 0; start < numSamples; start += chunk)
        {
            const int n = juce::jmin (chunk, numSamples - start);
            float* chans[2] { b.getWritePointer (0, start), b.getWritePointer (1, start) };
            for (int i = 0; i < n; ++i) peakIn = juce::jmax (peakIn, std::abs (chans[0][i]), std::abs (chans[1][i]));
            juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
            if (factorSel == 0)
            {
                // no oversampling: the dry signal is the input itself
                dryOs.copyFrom (0, 0, chans[0], n);
                dryOs.copyFrom (1, 0, chans[1], n);
                runCore (chans[0], chans[1], dryOs.getReadPointer (0), dryOs.getReadPointer (1), n, 1);
            }
            else
            {
                auto& o = *os[(size_t) (factorSel - 1)];
                auto up = o.processSamplesUp (block);
                const int nu = (int) up.getNumSamples();
                for (int ch = 0; ch < 2; ++ch) dryOs.copyFrom (ch, 0, up.getChannelPointer ((size_t) ch), nu);
                runCore (up.getChannelPointer (0), up.getChannelPointer (1), dryOs.getReadPointer (0), dryOs.getReadPointer (1), nu, factor);
                o.processSamplesDown (block);
            }
            for (int i = 0; i < n; ++i) peakOut = juce::jmax (peakOut, std::abs (chans[0][i]), std::abs (chans[1][i]));
        }
        return maxGr;
    }

    float lastInputPeak() const noexcept  { return peakIn; }
    float lastOutputPeak() const noexcept { return peakOut; }

    // ---- the knobs' scales (shared with the panel and the tests) ----
    static float inputDb (float v)  { return (juce::jlimit (0.0f, 10.0f, v) - 3.0f) * 4.0f; }   // 0 -> -12 dB, 3 -> 0 dB, 10 -> +28 dB
    static float outputDb (float v) { return (juce::jlimit (0.0f, 10.0f, v) - 5.0f) * 3.0f; }   // 0 -> -15 dB, 5 -> 0 dB, 10 -> +15 dB
    static float attackSeconds (float v)  { return 800.0e-6f * std::pow (20.0f / 800.0f, (juce::jlimit (1.0f, 7.0f, v) - 1.0f) / 6.0f); }
    static float releaseSeconds (float v) { return 1.1f * std::pow (0.05f / 1.1f, (juce::jlimit (1.0f, 7.0f, v) - 1.0f) / 6.0f); }
    static float hpfHz (float v) { return v < 0.02f ? 0.0f : 20.0f * std::pow (25.0f, juce::jlimit (0.0f, 1.0f, v)); }   // OFF, 20 .. 500 Hz

    /** The static curve: gain reduction (dB) for a detector level (dBFS) at the RATIO button (0..3 = 4, 8, 12, 20; 4 = ALL). */
    static float gainReductionDb (float levelDb, int ratioSel)
    {
        static constexpr float thr[5]   { -20.0f, -19.0f, -18.0f, -17.0f, -24.0f };
        static constexpr float knee[5]  { 10.0f, 8.0f, 6.0f, 4.0f, 3.0f };
        static constexpr float ratio[5] { 4.0f, 8.0f, 12.0f, 20.0f, 1000.0f };
        const int r = juce::jlimit (0, 4, ratioSel);
        const float over = levelDb - thr[r];
        if (over <= -knee[r] * 0.5f) return 0.0f;
        float x = over;
        if (over < knee[r] * 0.5f)
        {
            const float t = over + knee[r] * 0.5f;
            x = t * t / (2.0f * knee[r]);
        }
        float gr = x * (1.0f - 1.0f / ratio[r]);
        if (r == 4) gr += 0.12f * x;            // ALL: the curve overshoots - loud hits come out quieter than soft ones
        return juce::jlimit (0.0f, 50.0f, gr);
    }

private:
    struct Svf { float s1 = 0.0f, s2 = 0.0f; };

    void setupBlock (const PadMunja& p, double rate)
    {
        const int ratioSel = juce::jlimit (0, 4, p.ratio.load());
        const bool all = ratioSel == 4;
        float att = attackSeconds (p.attack.load()), rel = releaseSeconds (p.release.load());
        if (all) { att *= 3.0f; rel *= 0.7f; }    // ALL: the hit gets through, then it pumps
        aAtt = std::exp (-1.0f / (float) (rate * att));
        aRel = std::exp (-1.0f / (float) (rate * rel));
        aEnvRel = std::exp (-1.0f / (float) (rate * 0.0015));   // the detector's own short peak hold
        ratio = ratioSel;
        stereo = juce::jlimit (0, 2, p.stereo.load());
        revision = juce::jlimit (0, 2, p.revision.load());
        drive = juce::jlimit (0.0f, 1.0f, p.drive.load());
        hz = hpfHz (p.scHpf.load());
        if (hz > 0.0f)
        {
            hpG = std::tan (juce::MathConstants<float>::pi * juce::jmin (hz, (float) rate * 0.45f) / (float) rate);
            hpK = 1.4142135f;
            hpA1 = 1.0f / (1.0f + hpG * (hpG + hpK));
        }
        rate_ = rate;
    }

    float highPass (Svf& s, float x)
    {
        // TPT state-variable filter (Zavalishin), high-pass output
        const float v3 = x - s.s2;
        const float v1 = hpA1 * s.s1 + hpG * hpA1 * v3;
        const float v2 = s.s2 + hpG * v1;
        s.s1 = 2.0f * v1 - s.s1;
        s.s2 = 2.0f * v2 - s.s2;
        return x - hpK * v1 - v2;
    }

    /** The FET and its amplifier: saturation grows with DRIVE, with the gain reduction and with the REVISION. */
    float colour (float x, float grDb) const
    {
        static constexpr float base[3] { 0.30f, 0.16f, 0.0f };     // BLUE, BLACK, CLEAN
        static constexpr float asym[3] { 0.22f, 0.10f, 0.05f };    // BLUE: more even harmonics
        float amt = base[revision] + drive * 0.9f + juce::jmin (grDb, 20.0f) * 0.012f * (revision == 2 ? 0.0f : 1.0f);
        if (ratio == 4) amt += 0.45f;
        if (amt <= 0.001f) return x;
        const float d = 1.0f + 2.5f * amt;
        const float bias = asym[revision] * juce::jmin (1.0f, amt);
        const float tb = std::tanh (d * bias);
        const float slope = d * (1.0f - tb * tb);
        return (std::tanh (d * (x + bias)) - tb) / slope;       // slope 1 around zero: quiet parts stay clean
    }

    void runCore (float* a, float* b, const float* dryA, const float* dryB, int n, int factor)
    {
        const bool ms = stereo == 2, dual = stereo != 0;
        for (int i = 0; i < n; ++i)
        {
            // the smoothed gains move once per original sample
            float gIn = inGain.getCurrentValue(), gOut = outGain.getCurrentValue(), mx = mixValue.getCurrentValue();
            if (i % factor == 0) { gIn = inGain.getNextValue(); gOut = outGain.getNextValue(); mx = mixValue.getNextValue(); }

            float x0 = dryA[i] * gIn, x1 = dryB[i] * gIn;
            if (ms) { const float m = (x0 + x1) * 0.5f, s = (x0 - x1) * 0.5f; x0 = m; x1 = s; }

            // detector: the side-chain high-pass, then a peak envelope with a very short hold
            float d0 = x0, d1 = x1;
            if (hz > 0.0f) { d0 = highPass (hpf[0], d0); d1 = highPass (hpf[1], d1); }
            float lv[2] { std::abs (d0), std::abs (d1) };
            if (! dual) lv[0] = lv[1] = juce::jmax (lv[0], lv[1]);

            float gr[2];
            for (int c = 0; c < 2; ++c)
            {
                auto& e = env[(size_t) c];
                e = lv[c] > e ? lv[c] : aEnvRel * e + (1.0f - aEnvRel) * lv[c];
                const float target = gainReductionDb (juce::Decibels::gainToDecibels (e, -120.0f), ratio);
                auto& g = grState[(size_t) c];
                if (target > g) g = aAtt * g + (1.0f - aAtt) * target;
                else
                {
                    // program dependent: after heavy reduction the FET lets go a little slower
                    const float r = aRel + (1.0f - aRel) * juce::jlimit (0.0f, 0.6f, g / 40.0f);
                    g = r * g + (1.0f - r) * target;
                }
                gr[c] = g;
            }
            if (! dual) gr[1] = gr[0];

            float y0 = colour (x0 * juce::Decibels::decibelsToGain (-gr[0]), gr[0]);
            float y1 = colour (x1 * juce::Decibels::decibelsToGain (-gr[1]), gr[1]);
            if (ms) { const float l = y0 + y1, r = y0 - y1; y0 = l; y1 = r; }

            a[i] = y0 * gOut * mx + dryA[i] * (1.0f - mx);
            b[i] = y1 * gOut * mx + dryB[i] * (1.0f - mx);
            maxGr = juce::jmax (maxGr, gr[0], gr[1]);
        }
    }

    double sampleRate = 44100.0, rate_ = 44100.0;
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 2> os;   // 2x, 4x
    juce::AudioBuffer<float> dryOs;
    std::array<float, 2> env {}, grState {};
    std::array<Svf, 2> hpf {};
    float aAtt = 0.0f, aRel = 0.0f, aEnvRel = 0.0f, drive = 0.0f, hz = 0.0f, hpG = 0.0f, hpK = 1.41f, hpA1 = 1.0f;
    int ratio = 0, stereo = 0, revision = 0, lastFactor = -1;
    float maxGr = 0.0f, peakIn = 0.0f, peakOut = 0.0f;
    juce::SmoothedValue<float> inGain { 1.0f }, outGain { 1.0f }, mixValue { 1.0f };
    bool first = true;
};
} // namespace rz

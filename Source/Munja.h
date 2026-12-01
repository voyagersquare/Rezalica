#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "SamplerEngine.h"
#include <cmath>

namespace rz
{
/** MUNJA's sound: a FET compressor / peak limiter in the style of the classic 1176-type units.
    - Fixed threshold: INPUT drives the pad into the FET gain-reduction stage (more INPUT = more compression
      and more colour), OUTPUT is the make-up gain. Both knobs carry the original's scale (inf, 48 .. 0).
    - ATTACK and RELEASE 1..7 (7 = FAST: 20 us / 50 ms, 1 = SLOW: 800 us / 1.1 s); TIME WARP scales both
      (SNAP = 4x faster .. LOOSE = 4x slower). The release is a little program dependent.
    - RATIO 4 / 8 / 12 / 20 (higher ratio = higher threshold, harder knee) and ALL ("all buttons in"): a very hard,
      overshooting curve, the attack lets the hit through, faster release and much more distortion.
    - The side chain: SOURCE INTERNAL (the pad itself) or EXTERNAL (another pad, e.g. the kick), SC GAIN,
      DETECTION MODE (REVERSED, DUAL, LINKED, MID ONLY, SIDE ONLY), a side-chain EQ (high-pass, a band, low-pass),
      COMPRESSION RANGE (the most it may reduce) and LISTEN (hear what the detector hears).
    - MIX (parallel compression), REVISION (BLUE = the early aggressive one, BLACK = the cleaner one, CLEAN),
      DRIVE (extra saturation) and OVERSAMPLING 1x / 2x / 4x. The dry signal goes through the same oversampling
      filters, so MIX never comb-filters. */
class MunjaDsp
{
public:
    static constexpr int chunk = 512;

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        for (int i = 0; i < 2; ++i)
            for (auto* o : { &os[(size_t) i], &osSc[(size_t) i] })
            {
                *o = std::make_unique<juce::dsp::Oversampling<float>> (2, (size_t) (i + 1),
                         juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
                (*o)->initProcessing ((size_t) chunk);
            }
        dryOs.setSize (2, chunk * 4);
        scTmp.setSize (2, chunk);
        reset();
    }

    void reset()
    {
        for (auto& e : env) e = 0.0f;
        for (auto& g : grState) g = 0.0f;
        dcX = {}; dcY = {};
        for (auto& f : filters) f = {};
        for (auto& o : os) if (o != nullptr) o->reset();
        for (auto& o : osSc) if (o != nullptr) o->reset();
        inGain.reset (sampleRate, 0.05);
        outGain.reset (sampleRate, 0.05);
        mixValue.reset (sampleRate, 0.05);
        lastFactor = -1;
        first = true;
        peakIn = peakOut = 0.0f;
    }

    /** Processes the pad's audio in place; 'sidechain' is the EXTERNAL source pad's audio this block (nullptr = silent).
        Returns the gain reduction now (dB, positive). */
    float process (juce::AudioBuffer<float>& b, int numSamples, const PadMunja& p, const juce::AudioBuffer<float>* sidechain = nullptr)
    {
        const float inDb = scaleDb (p.input.load()), outDb = scaleDb (p.output.load());
        if (first)
        {
            inGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (inDb, -100.0f));
            outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outDb, -100.0f));
            mixValue.setCurrentAndTargetValue (juce::jlimit (0.0f, 1.0f, p.mix.load()));
            first = false;
        }
        inGain.setTargetValue (juce::Decibels::decibelsToGain (inDb, -100.0f));
        outGain.setTargetValue (juce::Decibels::decibelsToGain (outDb, -100.0f));
        mixValue.setTargetValue (juce::jlimit (0.0f, 1.0f, p.mix.load()));

        const int factorSel = os[0] != nullptr ? juce::jlimit (0, 2, p.oversampling.load()) : 0;
        if (factorSel != lastFactor)
        {
            if (factorSel > 0) { os[(size_t) (factorSel - 1)]->reset(); osSc[(size_t) (factorSel - 1)]->reset(); }
            for (auto& f : filters) f = {};
            lastFactor = factorSel;
        }
        const int factor = 1 << factorSel;
        external = p.source.load() == 1;
        const bool haveSc = external && sidechain != nullptr && sidechain->getNumChannels() >= 2 && sidechain->getNumSamples() >= numSamples;
        setupBlock (p, sampleRate * factor);

        maxGr = 0.0f;
        peakIn = peakOut = 0.0f;
        for (int start = 0; start < numSamples; start += chunk)
        {
            const int n = juce::jmin (chunk, numSamples - start);
            float* chans[2] { b.getWritePointer (0, start), b.getWritePointer (1, start) };
            for (int i = 0; i < n; ++i) peakIn = juce::jmax (peakIn, std::abs (chans[0][i]), std::abs (chans[1][i]));
            juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
            // the side chain of this chunk (external pad, or silence)
            if (external)
            {
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (haveSc) scTmp.copyFrom (ch, 0, *sidechain, ch, start, n);
                    else        scTmp.clear (ch, 0, n);
                }
            }
            if (factorSel == 0)
            {
                dryOs.copyFrom (0, 0, chans[0], n);
                dryOs.copyFrom (1, 0, chans[1], n);
                runCore (chans[0], chans[1], dryOs.getReadPointer (0), dryOs.getReadPointer (1),
                         external ? scTmp.getReadPointer (0) : nullptr, external ? scTmp.getReadPointer (1) : nullptr, n, 1);
            }
            else
            {
                auto& o = *os[(size_t) (factorSel - 1)];
                auto up = o.processSamplesUp (block);
                const int nu = (int) up.getNumSamples();
                for (int ch = 0; ch < 2; ++ch) dryOs.copyFrom (ch, 0, up.getChannelPointer ((size_t) ch), nu);
                const float* sc0 = nullptr;
                const float* sc1 = nullptr;
                if (external)
                {
                    float* scChans[2] { scTmp.getWritePointer (0), scTmp.getWritePointer (1) };
                    juce::dsp::AudioBlock<float> scBlock (scChans, 2, (size_t) n);
                    auto scUp = osSc[(size_t) (factorSel - 1)]->processSamplesUp (scBlock);
                    sc0 = scUp.getChannelPointer (0);
                    sc1 = scUp.getChannelPointer (1);
                }
                runCore (up.getChannelPointer (0), up.getChannelPointer (1), dryOs.getReadPointer (0), dryOs.getReadPointer (1), sc0, sc1, nu, factor);
                o.processSamplesDown (block);
            }
            for (int i = 0; i < n; ++i) peakOut = juce::jmax (peakOut, std::abs (chans[0][i]), std::abs (chans[1][i]));
        }
        return maxGr;
    }

    float lastInputPeak() const noexcept  { return peakIn; }
    float lastOutputPeak() const noexcept { return peakOut; }

    // ---- the knobs' scales (shared with the panel and the tests) ----
    /** INPUT / OUTPUT: the original's scale inf, 48, 36, 30, 24, 18, 12, 6, 0 (attenuation, evenly spaced on the knob).
        Position 0..1 -> gain in dB: "24" (the middle) = 0 dB, "0" (fully right) = +24 dB, "inf" = silence. */
    static float scaleDb (float pos)
    {
        static constexpr float att[9] { 1000.0f, 48.0f, 36.0f, 30.0f, 24.0f, 18.0f, 12.0f, 6.0f, 0.0f };
        const float s = juce::jlimit (0.0f, 1.0f, pos) * 8.0f;
        const int i = juce::jmin (7, (int) s);
        const float f = s - (float) i;
        if (i == 0)
            return f <= 1.0e-4f ? -100.0f : 24.0f - 48.0f + juce::Decibels::gainToDecibels (f, -100.0f);   // fades out towards inf
        return 24.0f - (att[i] + (att[i + 1] - att[i]) * f);
    }
    static float attackSeconds (float v)  { return 800.0e-6f * std::pow (20.0f / 800.0f, (juce::jlimit (1.0f, 7.0f, v) - 1.0f) / 6.0f); }
    static float releaseSeconds (float v) { return 1.1f * std::pow (0.05f / 1.1f, (juce::jlimit (1.0f, 7.0f, v) - 1.0f) / 6.0f); }
    static float timeWarp (float tw) { return std::pow (4.0f, juce::jlimit (-1.0f, 1.0f, tw)); }          // SNAP 0.25x .. LOOSE 4x
    static float hpfHz (float pos)  { return pos < 0.02f ? 0.0f : 20.0f * std::pow (60.0f, juce::jlimit (0.0f, 1.0f, pos)); }    // OFF, 20 Hz .. 1.2 kHz
    static float lpfHz (float pos)  { return pos > 0.98f ? 0.0f : 3000.0f * std::pow (20000.0f / 3000.0f, juce::jlimit (0.0f, 1.0f, pos)); }  // 3 .. 20 kHz, OFF
    static float bandHz (float pos) { return 30.0f * std::pow (16000.0f / 30.0f, juce::jlimit (0.0f, 1.0f, pos)); }   // 30 Hz .. 16 kHz
    static float rangeDb (int sel)  { static constexpr float r[7] { 1000.0f, 36.0f, 24.0f, 12.0f, 6.0f, 3.0f, 0.0f }; return r[juce::jlimit (0, 6, sel)]; }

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
    /** TPT state-variable filter (Zavalishin): returns the band-pass (v1) and low-pass (v2) of x. */
    struct Svf
    {
        float s1 = 0.0f, s2 = 0.0f;
        void run (float x, float a1, float a2, float a3, float& v1, float& v2)
        {
            const float v3 = x - s2;
            v1 = a1 * s1 + a2 * v3;
            v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
        }
    };
    struct Coefs { float k = 1.414f, a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, m1 = 0.0f; bool active = false; };
    static Coefs coefs (float hz, double rate, float k)
    {
        Coefs c;
        if (hz <= 0.0f) return c;
        const float g = std::tan (juce::MathConstants<float>::pi * juce::jmin (hz, (float) rate * 0.45f) / (float) rate);
        c.k = k;
        c.a1 = 1.0f / (1.0f + g * (g + k));
        c.a2 = g * c.a1;
        c.a3 = g * c.a2;
        c.active = true;
        return c;
    }

    void setupBlock (const PadMunja& p, double rate)
    {
        const int ratioSel = juce::jlimit (0, 4, p.ratio.load());
        const bool all = ratioSel == 4;
        const float warp = timeWarp (p.timeWarp.load());
        float att = attackSeconds (p.attack.load()) * warp, rel = releaseSeconds (p.release.load()) * warp;
        if (all) { att *= 3.0f; rel *= 0.7f; }    // ALL: the hit gets through, then it pumps
        aAtt = std::exp (-1.0f / (float) (rate * att));
        aRel = std::exp (-1.0f / (float) (rate * rel));
        aEnvRel = std::exp (-1.0f / (float) (rate * 0.0015));   // the detector's own short peak hold
        dcR = 1.0f - juce::MathConstants<float>::twoPi * 5.0f / (float) rate;
        ratio = ratioSel;
        detection = juce::jlimit (0, 4, p.detection.load());
        revision = juce::jlimit (0, 2, p.revision.load());
        drive = juce::jlimit (0.0f, 1.0f, p.drive.load());
        scGain = juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 24.0f, p.scGain.load()));
        range = rangeDb (p.range.load());
        listen = p.listen.load();
        const bool eq = p.scEqOn.load();
        hp = coefs (eq ? hpfHz (p.hpf.load()) : 0.0f, rate, 1.4142135f);
        lp = coefs (eq ? lpfHz (p.lpf.load()) : 0.0f, rate, 1.4142135f);
        const float bandGainDb = juce::jlimit (-15.0f, 15.0f, p.bandGain.load());
        if (eq && std::abs (bandGainDb) > 0.05f)
        {
            const float A = juce::Decibels::decibelsToGain (bandGainDb * 0.5f);   // amplitude for a bell: A * A = the gain
            bell = coefs (bandHz (p.bandFreq.load()), rate, 1.0f / A);          // Q = 1
            bell.m1 = bell.k * (A * A - 1.0f);
        }
        else
            bell = {};
    }

    float detectorEq (int c, float x)
    {
        float v1, v2;
        if (hp.active) { filters[(size_t) c][0].run (x, hp.a1, hp.a2, hp.a3, v1, v2); x = x - hp.k * v1 - v2; }
        if (bell.active) { filters[(size_t) c][1].run (x, bell.a1, bell.a2, bell.a3, v1, v2); x = x + bell.m1 * v1; }
        if (lp.active) { filters[(size_t) c][2].run (x, lp.a1, lp.a2, lp.a3, v1, v2); x = v2; }
        return x;
    }

    /** The FET and its class-A amplifier: mostly 3rd harmonic plus some 2nd (the bias), blended in by how hard it works -
        it grows with DRIVE, with the gain reduction and with the REVISION (BLUE > BLACK > CLEAN); ALL adds a lot. */
    float colour (float x, float grDb) const
    {
        static constexpr float base[3] { 0.30f, 0.14f, 0.0f };     // BLUE, BLACK, CLEAN
        static constexpr float asym[3] { 0.25f, 0.12f, 0.06f };    // BLUE: more even harmonics
        float amt = base[revision] + drive * 0.9f + juce::jmin (grDb, 20.0f) * 0.01f * (revision == 2 ? 0.0f : 1.0f);
        if (ratio == 4) amt += 0.4f;
        if (amt <= 0.001f) return x;
        const float k = juce::jmin (1.0f, amt);
        const float bias = asym[revision];
        const float y = std::tanh (x + bias) - std::tanh (bias);
        return x + k * (y - x);
    }

    /** Blocks the little DC the asymmetric colour leaves (about 5 Hz). */
    float dcBlock (int c, float x)
    {
        const float y = x - dcX[(size_t) c] + dcR * dcY[(size_t) c];
        dcX[(size_t) c] = x;
        dcY[(size_t) c] = y;
        return y;
    }

    float follow (int c, float level)
    {
        auto& e = env[(size_t) c];
        e = level > e ? level : aEnvRel * e + (1.0f - aEnvRel) * level;
        const float target = juce::jmin (range, gainReductionDb (juce::Decibels::gainToDecibels (e, -120.0f), ratio));
        auto& g = grState[(size_t) c];
        if (target > g) g = aAtt * g + (1.0f - aAtt) * target;
        else
        {
            // program dependent: after heavy reduction the FET lets go a little slower
            const float r = aRel + (1.0f - aRel) * juce::jlimit (0.0f, 0.3f, g / 60.0f);
            g = r * g + (1.0f - r) * target;
        }
        return g;
    }

    void runCore (float* a, float* b, const float* dryA, const float* dryB, const float* scA, const float* scB, int n, int factor)
    {
        const bool msMode = detection >= 3;
        for (int i = 0; i < n; ++i)
        {
            // the smoothed gains move once per original sample
            float gIn = inGain.getCurrentValue(), gOut = outGain.getCurrentValue(), mx = mixValue.getCurrentValue();
            if (i % factor == 0) { gIn = inGain.getNextValue(); gOut = outGain.getNextValue(); mx = mixValue.getNextValue(); }

            float x0 = dryA[i] * gIn, x1 = dryB[i] * gIn;
            // the detector hears the pad itself (after INPUT) or the external pad, then SC GAIN and the side-chain EQ
            float d0 = (scA != nullptr ? scA[i] : x0) * scGain, d1 = (scB != nullptr ? scB[i] : x1) * scGain;
            if (msMode)
            {
                const float m = (x0 + x1) * 0.5f, s = (x0 - x1) * 0.5f; x0 = m; x1 = s;
                const float dm = (d0 + d1) * 0.5f, ds = (d0 - d1) * 0.5f; d0 = dm; d1 = ds;
            }
            d0 = detectorEq (0, d0);
            d1 = detectorEq (1, d1);

            float g0 = 0.0f, g1 = 0.0f;
            switch (detection)
            {
                case 0:  g1 = follow (0, std::abs (d0)); g0 = follow (1, std::abs (d1)); break;   // REVERSED: each side by the other
                case 1:  g0 = follow (0, std::abs (d0)); g1 = follow (1, std::abs (d1)); break;   // DUAL
                case 3:  g0 = follow (0, std::abs (d0)); break;                                    // MID ONLY
                case 4:  g1 = follow (1, std::abs (d1)); break;                                    // SIDE ONLY
                default: g0 = g1 = follow (0, juce::jmax (std::abs (d0), std::abs (d1))); break;  // LINKED
            }

            float y0, y1;
            if (listen)
            {
                // LISTEN: what the detector hears (M / S: the channel it listens to, on both sides)
                if (detection == 3)      y0 = y1 = d0;
                else if (detection == 4) y0 = y1 = d1;
                else                     { y0 = d0; y1 = d1; }
                a[i] = y0; b[i] = y1;
                maxGr = juce::jmax (maxGr, g0, g1);
                continue;
            }
            y0 = dcBlock (0, colour (x0 * juce::Decibels::decibelsToGain (-g0), g0));
            y1 = dcBlock (1, colour (x1 * juce::Decibels::decibelsToGain (-g1), g1));
            if (msMode) { const float l = y0 + y1, r = y0 - y1; y0 = l; y1 = r; }

            a[i] = y0 * gOut * mx + dryA[i] * (1.0f - mx);
            b[i] = y1 * gOut * mx + dryB[i] * (1.0f - mx);
            maxGr = juce::jmax (maxGr, g0, g1);
        }
    }

    double sampleRate = 44100.0;
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 2> os, osSc;   // 2x, 4x (the pad, the side chain)
    juce::AudioBuffer<float> dryOs, scTmp;
    std::array<float, 2> env {}, grState {}, dcX {}, dcY {};
    float dcR = 0.999f;
    std::array<std::array<Svf, 3>, 2> filters {};
    Coefs hp, bell, lp;
    float aAtt = 0.0f, aRel = 0.0f, aEnvRel = 0.0f, drive = 0.0f, scGain = 1.0f, range = 1000.0f;
    int ratio = 0, detection = 2, revision = 0, lastFactor = -1;
    bool listen = false, external = false;
    float maxGr = 0.0f, peakIn = 0.0f, peakOut = 0.0f;
    juce::SmoothedValue<float> inGain { 1.0f }, outGain { 1.0f }, mixValue { 1.0f };
    bool first = true;
};
} // namespace rz

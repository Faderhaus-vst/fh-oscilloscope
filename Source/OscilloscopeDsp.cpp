#include "OscilloscopeDsp.h"
#include <cmath>

namespace scope
{
    namespace
    {
        inline float coeff (double seconds, double sr)   { return (float) std::exp (-1.0 / (std::max (1.0e-4, seconds) * sr)); }
        inline float norm (float meanSquare, float floorDb, float rangeDb)
        {
            const float db = 10.0f * std::log10 (std::max (meanSquare, 1.0e-12f));
            return juce::jlimit (0.0f, 1.0f, (db - floorDb) / rangeDb);
        }
    }

    void SoundReactor::prepare (double sr)
    {
        sampleRate = sr > 0.0 ? sr : 48000.0;
        reset();
    }

    void SoundReactor::reset()
    {
        bassLp[0] = bassLp[1] = highLp = 0.0f;
        msLevel = msBass = msHigh = msL = msR = msSide = msMid = 0.0f;
        fastEnv = slowEnv = punch = kickX = kickY = wobble = 0.0f;
        refractory = 0;
        kickSign = 1;
        onsetInBlock = false;
    }

    Generator::Modulation SoundReactor::analyse (const float* left, const float* right, int n, float react)
    {
        if (right == nullptr)
            right = left;
        const double sr = sampleRate;
        const float kBass = 1.0f - (float) std::exp (-6.283185307 * 150.0 / sr);
        const float kHigh = 1.0f - (float) std::exp (-6.283185307 * 3000.0 / sr);
        const float levelAtt = coeff (0.015, sr), levelRel = coeff (0.25, sr);
        const float fastAtt = coeff (0.001, sr), fastRel = coeff (0.03, sr), slowC = coeff (0.3, sr);
        const float punchDecay = coeff (0.18, sr), kickDecay = coeff (0.45, sr);
        onsetInBlock = false;

        auto follow = [] (float& env, float x, float att, float rel) { env = x + (env > x ? rel : att) * (env - x); };

        for (int i = 0; i < n; ++i)
        {
            const float l = std::isfinite (left[i]) ? left[i] : 0.0f, r = std::isfinite (right[i]) ? right[i] : 0.0f;
            const float mono = 0.5f * (l + r), side = 0.5f * (l - r);
            bassLp[0] += kBass * (mono - bassLp[0]);
            bassLp[1] += kBass * (bassLp[0] - bassLp[1]);
            highLp += kHigh * (mono - highLp);
            const float high = mono - highLp;

            follow (msLevel, mono * mono, levelAtt, levelRel);
            follow (msBass, bassLp[1] * bassLp[1], levelAtt, levelRel);
            follow (msHigh, high * high, levelAtt, levelRel);
            follow (msL, l * l, levelAtt, levelRel);
            follow (msR, r * r, levelAtt, levelRel);
            follow (msSide, side * side, levelAtt, levelRel);
            follow (msMid, mono * mono, levelAtt, levelRel);

            // Transienten: schnelle Hüllkurve springt deutlich über die langsame
            const float a = std::abs (mono);
            follow (fastEnv, a, fastAtt, fastRel);
            slowEnv = a + slowC * (slowEnv - a);
            if (refractory > 0)
                --refractory;
            else if (fastEnv > 1.7f * slowEnv + 0.004f)
            {
                onsetInBlock = true;
                refractory = (int) (0.1 * sr);
                punch = 1.0f;
                kickY += kickSign * 0.55f;
                kickX += 0.2f;
                kickSign = -kickSign;
            }
            punch *= punchDecay;
            kickX *= kickDecay;
            kickY *= kickDecay;
        }

        const float lv = norm (msLevel, -50.0f, 44.0f);
        const float bass = norm (msBass, -50.0f, 44.0f);
        const float high = norm (msHigh, -62.0f, 50.0f);
        const float total = msL + msR + 1.0e-12f;
        const float balance = juce::jlimit (-1.0f, 1.0f, (msL - msR) / total);
        const float width = juce::jlimit (0.0f, 1.0f, std::sqrt (msSide / (msMid + msSide + 1.0e-12f)) * 1.4f);
        wobble = (float) std::fmod (wobble + 6.283185307 * (0.3 + 2.5 * bass) * n / sr, 6.283185307);

        const float k = juce::jlimit (0.0f, 1.0f, react);
        Generator::Modulation m;
        m.size = 1.0f + k * (0.12f * lv + 0.22f * punch);
        m.bulge = k * 0.15f * bass * std::sqrt (bass);
        m.jitter = k * 0.02f * high * std::sqrt (high);
        m.activity = lv;
        m.kickSpinX = k * kickX * lv;
        m.kickSpinY = k * kickY * lv;
        m.tiltZ = k * 0.5f * balance * lv;
        m.tiltX = k * 0.6f * width * lv;
        m.wobblePhase = wobble;
        return m;
    }
}

void OscilloscopeDsp::prepare (double sr, int maxBlockSize, int)
{
    sampleRate = sr > 0.0 ? sr : 48000.0;
    scratch.setSize (2, juce::jmax (1, maxBlockSize), false, true, false);
    gen.prepare (sampleRate);
    reactor.prepare (sampleRate);
    beam.prepare (sampleRate);
    figureBeam.prepare (sampleRate);
    reset();
}

void OscilloscopeDsp::reset()
{
    gen.reset();
    reactor.reset();
    beam.reset();
    figureBeam.reset();
    modulation = {};
}

void OscilloscopeDsp::process (const juce::AudioBuffer<float>& buffer, const Settings& s, const scope::Transport& t,
                               scope::BeamSample* beamOut)
{
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();
    if (numChannels == 0 || numSamples == 0)
        return;
    const float* inL = buffer.getReadPointer (0);
    const float* inR = numChannels > 1 ? buffer.getReadPointer (1) : nullptr;

    if (! s.generatorOn)
    {
        if (beamOut != nullptr)
            beam.process (inL, inR, numSamples, s.beam, t, beamOut);
        return;
    }

    // Figur: Klang auswerten, Figur zeichnen, Strahl daraus (X-Y, feste Abbildung: Figur 1 = 4 Teilungen)
    scope::BeamSettings fb;
    fb.mode = scope::Mode::xy;
    fb.posX = s.beam.posX;
    fb.posY = s.beam.posY;
    for (int start = 0; start < numSamples; start += scratch.getNumSamples())
    {
        const int n = juce::jmin (scratch.getNumSamples(), numSamples - start);
        modulation = reactor.analyse (inL + start, inR != nullptr ? inR + start : nullptr, n, s.react);
        scope::Transport tt = t;
        tt.ppq = t.ppq + start * (t.bpm > 1.0 ? t.bpm : 120.0) / 60.0 / sampleRate;
        auto* gl = scratch.getWritePointer (0);
        auto* gr = scratch.getWritePointer (1);
        gen.process (gl, gr, n, s.generator, tt, modulation);
        if (beamOut != nullptr)
            figureBeam.process (gl, gr, n, fb, tt, beamOut + start);
    }
}

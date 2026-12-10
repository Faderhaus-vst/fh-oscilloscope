#include "Beam.h"
#include <algorithm>
#include <cmath>

namespace scope
{
    namespace
    {
        inline float safe (float v) noexcept
        {
            return std::isfinite (v) ? std::clamp (v, -8.0f, 8.0f) : 0.0f;
        }

        inline float clean (float v) noexcept
        {
            return std::isfinite (v) ? std::clamp (v, -64.0f, 64.0f) : 0.0f;
        }
    }

    void BeamBuilder::prepare (double sr)
    {
        sampleRate = sr > 0.0 ? sr : 48000.0;
        reset();
    }

    void BeamBuilder::reset()
    {
        phase = 0.0;
        sweeping = false;
        triggeredRecently = false;
        prev = 0.0f;
        waiting = 0;
        freePpq = 0.0;
        for (auto& c : detailState)
            c[0] = c[1] = 0.0f;
        env = 0.0f;
        gain = 1.0f;
        trigLp[0] = trigLp[1] = trigEnv = trigPrev = 0.0f;
        trigArmed = false;
        sinceFire = 0;
        periodEst = periodCandidate = 0.0;
        candidateCount = 0;
        autoVolts.store (0.0f);
        autoMs.store (0.0f);
        detectedHz.store (0.0f);
    }

    void BeamBuilder::filterDetail (float& a, float& b, float detail)
    {
        // Detail < 1: Anzeige (nicht das Audio) 12 dB/Okt. tiefpassgefiltert, 150 Hz ... 19 kHz
        const float fc = 150.0f * std::pow (2.0f, 7.0f * std::clamp (detail, 0.0f, 1.0f));
        const float k = 1.0f - std::exp (-6.2831853f * fc / (float) sampleRate);
        float* v[2] { &a, &b };
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& s = detailState[ch];
            s[0] += k * (*v[ch] - s[0]);
            s[1] += k * (s[0] - s[1]);
            *v[ch] = s[1];
        }
    }

    void BeamBuilder::process (const float* left, const float* right, int n, const BeamSettings& s, const Transport& t,
                               BeamSample* out)
    {
        const float vx = std::max (s.voltsX, 1.0e-4f), vy = std::max (s.voltsY, 1.0e-4f);
        const float px = s.posX, py = s.posY;
        if (right == nullptr)
            right = left;

        const bool useDetail = s.detail < 0.999f;
        const float release = std::exp (-1.0f / (0.4f * (float) sampleRate));        // Auto-Verstärkung: 400 ms
        const float glide = 1.0f - std::exp (-1.0f / (0.06f * (float) sampleRate));   // Verstärkung gleitet 60 ms

        // Auto-Verstärkung: Spitzenwert -> 80 % der halben Schirmhöhe (y = 0.8)
        auto updateGain = [&] (float peak)
        {
            env = std::max (peak, env * release);
            const float target = std::clamp (0.8f / std::max (env, 0.01f), 0.25f, 40.0f);
            gain += glide * (target - gain);
        };

        if (s.mode == Mode::xy || s.mode == Mode::midSide)
        {
            sweeping = false;
            for (int i = 0; i < n; ++i)
            {
                float a = clean (left[i]), b = clean (right[i]);
                if (s.mode == Mode::midSide)
                {
                    const float side = (a - b) * 0.70710678f, mid = (a + b) * 0.70710678f;
                    a = side;
                    b = mid;
                }
                if (useDetail)
                    filterDetail (a, b, s.detail);
                if (s.autoGain)
                {
                    updateGain (std::max (std::abs (a), std::abs (b)));
                    // gleiche Verstärkung für beide Achsen (Form bleibt), Teilungen quadratisch
                    out[i] = { safe (a * gain * 0.8f + px * 0.2f), safe (b * gain + py * 0.25f), 1.0f };
                }
                else
                    out[i] = { safe ((a / vx + px) * 0.2f), safe ((b / vy + py) * 0.25f), 1.0f };
            }
            autoVolts.store (s.autoGain ? 1.0f / (4.0f * gain) : 0.0f, std::memory_order_relaxed);
            autoMs.store (0.0f, std::memory_order_relaxed);
            return;
        }

        //--- Y-T ---------------------------------------------------------------------------------------
        double sweepSamples = std::max (1.0, 10.0 * s.timebaseMs * 0.001 * sampleRate);
        auto updateSweep = [&]
        {
            if (s.autoTime && periodEst > 0.0)
                sweepSamples = std::max (32.0, 2.0 * periodEst);  // zwei Perioden stehen auf dem Schirm
        };
        updateSweep();
        double inc = 1.0 / sweepSamples;
        const double bpm = t.bpm > 1.0 ? t.bpm : 120.0;
        const double beats = std::max (1.0 / 64.0, s.syncBeats);
        const double ppqPerSample = bpm / 60.0 / sampleRate;
        const long long autoTimeout = (long long) std::max (0.05 * sampleRate, sweepSamples * 0.5);
        const float trigK = 1.0f - std::exp (-6.2831853f * 350.0f / (float) sampleRate);
        const float trigRelease = std::exp (-1.0f / (0.2f * (float) sampleRate));
        triggeredRecently = false;

        for (int i = 0; i < n; ++i)
        {
            float a = clean (left[i]), b = clean (right[i]);
            if (useDetail)
                filterDetail (a, b, s.detail);
            float mono = 0.5f * (a + b);
            if (s.autoGain)
                updateGain (std::abs (mono));
            float z = 1.0f;

            // Trigger-Signal: roh, oder tiefpassgefiltert (2 x 350 Hz) mit Hysterese - Obertöne/Rauschen lösen nicht aus
            bool crossed;
            ++sinceFire;
            if (s.trigFilter)
            {
                trigLp[0] += trigK * (mono - trigLp[0]);
                trigLp[1] += trigK * (trigLp[0] - trigLp[1]);
                const float tf = trigLp[1];
                trigEnv = std::max (std::abs (tf), trigEnv * trigRelease);
                const float level = s.autoGain ? 0.0f : s.trigLevel;
                const float hyst = 0.08f * trigEnv + 1.0e-4f;
                if (s.trigFalling ? tf > level + hyst : tf < level - hyst)
                    trigArmed = true;
                crossed = trigArmed && (s.trigFalling ? tf <= level : tf >= level);
                if (crossed)
                {
                    trigArmed = false;
                    // Periode der Grundschwingung aus dem Abstand der Auslösungen (15 Hz ... 4 kHz)
                    const double interval = (double) sinceFire;
                    sinceFire = 0;
                    if (interval > sampleRate / 4000.0 && interval < sampleRate / 15.0)
                    {
                        if (periodEst > 0.0 && std::abs (interval - periodEst) < 0.15 * periodEst)
                        {
                            periodEst += 0.2 * (interval - periodEst);
                            candidateCount = 0;
                        }
                        else if (periodCandidate > 0.0 && std::abs (interval - periodCandidate) < 0.15 * periodCandidate)
                        {
                            if (++candidateCount >= 3 || periodEst <= 0.0)
                            {
                                periodEst = periodCandidate;
                                candidateCount = 0;
                            }
                        }
                        else
                        {
                            periodCandidate = interval;
                            candidateCount = 1;
                            if (periodEst <= 0.0)
                                periodEst = interval;
                        }
                    }
                }
                trigPrev = tf;
            }
            else
            {
                const float m = s.autoGain ? mono * gain : mono;
                const float lev = s.autoGain ? 0.0f : s.trigLevel;
                const float p = s.autoGain ? prev * gain : prev;
                crossed = s.trigFalling ? (p > lev && m <= lev) : (p < lev && m >= lev);
            }

            if (s.sync)
            {
                double pos;
                if (t.playing && t.hasPosition)
                {
                    pos = t.ppq + i * ppqPerSample;
                    freePpq = pos;
                }
                else
                {
                    freePpq += ppqPerSample;
                    pos = freePpq;
                }
                double ph = std::fmod (pos, beats) / beats;
                if (ph < 0.0)
                    ph += 1.0;
                if (ph < phase - 0.5 || ! sweeping)      // Umlauf: Rücklauf dunkel
                {
                    z = 0.0f;
                    triggeredRecently = true;
                }
                sweeping = true;
                phase = ph;
            }
            else
            {
                ++waiting;   // seit dem letzten echten Trigger
                if (sweeping)
                {
                    phase += inc;
                    if (phase >= 1.0)
                    {
                        sweeping = false;   // Rücklauf: dunkel
                        phase = 0.0;
                        z = 0.0f;
                    }
                }
                else if (crossed || (s.trigAuto && waiting > autoTimeout))
                {
                    // Durchlauf beginnt am Triggerpunkt (Auto ohne Trigger: läuft frei weiter)
                    sweeping = true;
                    phase = 0.0;
                    updateSweep();                        // Auto-Zeit folgt der Grundfrequenz ab jedem Durchlauf
                    inc = 1.0 / sweepSamples;
                    if (crossed)
                    {
                        waiting = 0;
                        triggeredRecently = true;
                    }
                }
                else
                    z = 0.0f;           // wartet auf den Trigger: dunkel, links geparkt
            }

            prev = mono;
            const float y = s.autoGain ? mono * gain + py * 0.25f : (mono / vy + py) * 0.25f;
            out[i] = { safe ((float) (-1.0 + 2.0 * phase) + px * 0.2f), safe (y), z };
        }

        autoVolts.store (s.autoGain ? 1.0f / (4.0f * gain) : 0.0f, std::memory_order_relaxed);
        autoMs.store (s.autoTime && periodEst > 0.0 ? (float) (sweepSamples / sampleRate * 100.0) : 0.0f, std::memory_order_relaxed);
        detectedHz.store (periodEst > 0.0 ? (float) (sampleRate / periodEst) : 0.0f, std::memory_order_relaxed);
    }
}

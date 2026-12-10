#include "Generator.h"
#include <algorithm>
#include <cmath>

namespace scope
{
    struct Generator::Plan
    {
        std::vector<Vec3> points;
        std::vector<uint8_t> jumpTo;      // 1 = Segment zu diesem Punkt ist ein Sprung (neuer Linienzug)
        std::vector<float> px, py;        // projiziert (pro Durchlauf)
        std::vector<float> cum;           // Kosten bis Punkt i (size = points + 1, letzter = zurück zum Anfang)

        bool flat = false;

        explicit Plan (const Wireframe& w) : flat (w.flat)
        {
            for (auto& s : w.strokes)
                for (size_t i = 0; i < s.size(); ++i)
                {
                    points.push_back (s[i]);
                    jumpTo.push_back (i == 0 ? 1 : 0);
                }
            px.resize (points.size());
            py.resize (points.size());
            cum.resize (points.size() + 1);
        }
    };

    namespace
    {
        constexpr float jumpWeight = 0.02f;   // Sprünge kosten nur 2 % ihrer Länge an Zeit -> dunkel
        constexpr double twoPi = 6.283185307179586;
    }

    Generator::Generator()
    {
        setShape (shapes::cube());
        // gleich übernehmen (noch kein Audio-Thread)
        active = incoming;
        incoming = nullptr;
    }

    Generator::~Generator()
    {
        delete active;
        delete incoming;
        delete retired;
    }

    void Generator::prepare (double sr)
    {
        sampleRate = sr > 0.0 ? sr : 48000.0;
        reset();
    }

    void Generator::reset()
    {
        phase = 1.0;
        angleX = angleY = 0.0f;
        segment = 0;
        cycleCount = 0;
    }

    void Generator::setShape (const Wireframe& w)
    {
        auto* plan = w.empty() ? nullptr : new Plan (w);
        Plan* toDelete[2] { nullptr, nullptr };
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            toDelete[0] = incoming;
            toDelete[1] = retired;
            retired = nullptr;
            incoming = plan;
            if (plan == nullptr)
                incoming = new Plan (Wireframe {});   // leere Form: Stille
        }
        delete toDelete[0];
        delete toDelete[1];
    }

    void Generator::collectGarbage()
    {
        Plan* old = nullptr;
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            old = retired;
            retired = nullptr;
        }
        delete old;
    }

    void Generator::project (const Vec3& p, float ax, float ay, float perspective, float& outX, float& outY)
    {
        // erst um Y (waagrecht drehen), dann um X (kippen)
        const float cy = std::cos (ay), sy = std::sin (ay);
        const float x1 = p.x * cy + p.z * sy, z1 = -p.x * sy + p.z * cy;
        const float cx = std::cos (ax), sx = std::sin (ax);
        const float y2 = p.y * cx - z1 * sx, z2 = p.y * sx + z1 * cx;
        // Perspektive: vorderster Punkt (z = -1) unverändert, hinten kleiner - nie größer als 1
        const float f = 1.0f / (1.0f + std::max (0.0f, perspective) * 0.5f * (z2 + 1.0f));
        outX = x1 * f;
        outY = y2 * f;
    }

    void Generator::startCycle (const Settings& s, const Modulation& m)
    {
        auto& plan = *active;
        const size_t n = plan.points.size();
        ++cycleCount;
        // flache Formen (Text, SVG) stehen ohne Grundneigung und Perspektive gerade auf dem Schirm
        const float tx = (plan.flat ? 0.0f : s.tiltX) + m.tiltX, ty = plan.flat ? 0.0f : s.tiltY;
        const float cz = std::cos (m.tiltZ), sz = std::sin (m.tiltZ);
        for (size_t i = 0; i < n; ++i)
        {
            float x, y;
            project (plan.points[i], tx + angleX, ty + angleY, plan.flat ? 0.0f : s.perspective, x, y);
            // Bass: Wölbung - dreizählige, langsam wandernde Ausbeulung um die Mitte
            if (m.bulge > 0.0f)
            {
                const float w = 1.0f + m.bulge * std::sin (3.0f * std::atan2 (y, x) + m.wobblePhase);
                x *= w;
                y *= w;
            }
            // Höhen: Zittern der Kanten (pro Punkt und Durchlauf pseudozufällig, kein Rauschen im Ton)
            if (m.jitter > 0.0f)
            {
                uint32_t h = (uint32_t) i * 2654435761u ^ cycleCount * 2246822519u;
                h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
                const float jx = (float) (h & 0xffff) / 65535.0f - 0.5f, jy = (float) (h >> 16) / 65535.0f - 0.5f;
                x += m.jitter * jx;
                y += m.jitter * jy;
            }
            // Stereo: Neigung in der Bildebene, Pegel/Puls: Größe
            plan.px[i] = m.size * (x * cz - y * sz);
            plan.py[i] = m.size * (x * sz + y * cz);
        }

        float cost = 0.0f;
        for (size_t i = 0; i < n; ++i)
        {
            plan.cum[i] = cost;
            const size_t j = (i + 1) % n;
            const float dx = plan.px[j] - plan.px[i], dy = plan.py[j] - plan.py[i];
            float len = std::sqrt (dx * dx + dy * dy);
            if (j == 0 || plan.jumpTo[j] != 0)
                len *= jumpWeight;
            // minimale Verweildauer an jeder Ecke: Ecken bleiben scharf und hell
            cost += std::max (len, 0.004f);
        }
        plan.cum[n] = cost;
        segment = 0;
    }

    void Generator::process (float* left, float* right, int n, const Settings& s, const Transport& t, const Modulation& m)
    {
        {
            const juce::SpinLock::ScopedTryLockType tl (lock);
            if (tl.isLocked() && incoming != nullptr && retired == nullptr)
            {
                retired = active;
                active = incoming;
                incoming = nullptr;
                phase = 1.0;
            }
        }

        if (active == nullptr || active->points.size() < 2)
        {
            std::fill (left, left + n, 0.0f);
            std::fill (right, right + n, 0.0f);
            return;
        }

        // Drehung wird integriert: Geschwindigkeit = Spin x Klang-Aktivität + Impulse - ohne Klang steht die Figur
        const double bpm = t.bpm > 1.0 ? t.bpm : 120.0;
        const double dt = s.sync ? bpm / 60.0 / 4.0 / sampleRate : 1.0 / sampleRate;   // Takte bzw. Sekunden
        const double rateX = s.spinX * m.activity + m.kickSpinX, rateY = s.spinY * m.activity + m.kickSpinY;
        const double inc = std::clamp ((double) s.drawRate, 1.0, 2000.0) / sampleRate;
        const float scale = s.scale * s.level;
        auto& plan = *active;
        const size_t np = plan.points.size();

        for (int i = 0; i < n; ++i)
        {
            angleX = (float) std::fmod (angleX + twoPi * rateX * dt, twoPi);
            angleY = (float) std::fmod (angleY + twoPi * rateY * dt, twoPi);

            if (phase >= 1.0)
            {
                phase -= std::floor (phase);
                startCycle (s, m);
            }

            const float target = (float) phase * plan.cum[np];
            while (segment < (int) np - 1 && plan.cum[(size_t) segment + 1] <= target)
                ++segment;
            const size_t a = (size_t) segment, b = (a + 1) % np;
            const float span = plan.cum[a + 1] - plan.cum[a];
            const float u = span > 0.0f ? std::clamp ((target - plan.cum[a]) / span, 0.0f, 1.0f) : 0.0f;
            left[i] = scale * (plan.px[a] + u * (plan.px[b] - plan.px[a]));
            right[i] = scale * (plan.py[a] + u * (plan.py[b] - plan.py[a]));

            phase += inc;
        }
    }
}
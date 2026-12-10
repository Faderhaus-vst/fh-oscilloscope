#include "Phosphor.h"
#include <algorithm>
#include <cmath>

namespace scope
{
    using namespace juce;
    namespace link = fh::scopelink;

    void phosphorColours (int phosphor, float trace[3], float glow[3])
    {
        struct Pair { float t[3], g[3]; };
        static const Pair table[] {
            { { 0.55f, 1.00f, 0.50f }, { 0.12f, 1.00f, 0.10f } },   // P1: gelbgrün, mittleres Nachleuchten
            { { 0.60f, 1.00f, 0.72f }, { 0.07f, 1.00f, 0.30f } },   // P31: grün, hell
            { { 0.55f, 0.75f, 1.00f }, { 1.00f, 0.60f, 0.06f } },   // P7: blauweiß, Nachleuchten bernstein
            { { 1.00f, 0.80f, 0.45f }, { 1.00f, 0.45f, 0.03f } },   // P3: bernstein
            { { 0.35f, 0.40f, 1.00f }, { 0.06f, 0.03f, 1.00f } },   // P11: tiefblau, Kreuzungen weiß-blau
        };
        const auto& p = table[jlimit (0, 4, phosphor)];
        for (int k = 0; k < 3; ++k)
        {
            trace[k] = p.t[k];
            glow[k] = p.g[k];
        }
    }

    ToneMap& toneMap()
    {
        static ToneMap tm;
        return tm;
    }

    DisplayParams makeDisplayParams (const Look& look, double sampleRate)
    {
        DisplayParams p;
        p.mode = (uint32_t) jlimit (0, 2, look.mode);
        p.phosphor = (uint32_t) jlimit (0, 4, look.phosphor);
        p.sampleRate = (float) sampleRate;
        p.intensity = jlimit (0.0f, 1.0f, look.intensity);
        p.focus = jlimit (0.0f, 1.0f, look.focus);
        p.beamSigma = link::beamSigmaForFocus (p.focus);
        p.persistence = jlimit (0.002f, 10.0f, look.persistence);
        p.graticule = jlimit (0.0f, 1.0f, look.graticule);
        phosphorColours (look.phosphor, p.traceRgb, p.glowRgb);
        p.smooth = look.smooth ? 1u : 0u;
        p.glow = jlimit (0.0f, 1.0f, look.glow);
        p.generatorOn = look.generatorOn ? 1u : 0u;
        return p;
    }

    Rectangle<float> graticuleArea (Rectangle<float> screen)
    {
        const float hgt = std::min (screen.getHeight() * 0.88f, screen.getWidth() * 0.88f * 0.8f);
        return Rectangle<float> (hgt * 1.25f, hgt).withCentre (screen.getCentre());
    }

    //==========================================================================================================
    void PhosphorCpu::setSize (int width, int height)
    {
        w = std::max (1, width);
        h = std::max (1, height);
        slow.assign ((size_t) (w * h), 0.0f);
        flash.assign ((size_t) (w * h), 0.0f);
        grat = graticuleArea ({ 0.0f, 0.0f, (float) w, (float) h });
        historyCount = 0;

        // Raster einmal pro Größe als Maske (nicht pro Bild zeichnen)
        gratMask.assign ((size_t) (w * h), 0);
        const auto mask = makeGraticuleMask (w, h);
        Image::BitmapData bd (mask, Image::BitmapData::readOnly);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                gratMask[(size_t) (y * w + x)] = bd.getPixelColour (x, y).getAlpha();
    }

    void PhosphorCpu::clear()
    {
        std::fill (slow.begin(), slow.end(), 0.0f);
        std::fill (flash.begin(), flash.end(), 0.0f);
        historyCount = 0;
    }

    void PhosphorCpu::decay (float dt, const DisplayParams& p)
    {
        const float ds = std::exp (-dt / std::max (p.persistence, 1.0e-3f));
        const float df = std::exp (-dt / link::kFlashSeconds);
        // Energie begrenzt: altes Licht staut sich nicht zu einer hellen Fläche auf
        for (auto& v : slow)  v = std::min (v * ds, kMaxLight);
        for (auto& v : flash) v = std::min (v * df, kMaxLight);
    }

    void PhosphorCpu::splat (float x0, float y0, float x1, float y1, float eSlow, float eFlash, float s)
    {
        const float k = grat.getWidth() * 0.5f;   // Pixel pro x-Einheit
        const float dx = x1 - x0, dy = y1 - y0;
        const float L = std::sqrt (dx * dx + dy * dy);
        const float ux = L > 1.0e-6f ? dx / L : 1.0f, uy = L > 1.0e-6f ? dy / L : 0.0f;
        const float reach = 3.2f * s;
        const int xa = std::max (0, (int) std::floor (std::min (x0, x1) - reach));
        const int xb = std::min (w - 1, (int) std::ceil (std::max (x0, x1) + reach));
        const int ya = std::max (0, (int) std::floor (std::min (y0, y1) - reach));
        const int yb = std::min (h - 1, (int) std::ceil (std::max (y0, y1) + reach));
        if (xa > xb || ya > yb)
            return;
        const float sigmaX = s / k;
        const float norm = k * (0.004f / sigmaX) / (2.0f * std::max (L, s));
        const float inv = 0.70710678f / s;
        for (int y = ya; y <= yb; ++y)
            for (int x = xa; x <= xb; ++x)
            {
                const float rx = (float) x + 0.5f - x0, ry = (float) y + 0.5f - y0;
                const float t = rx * ux + ry * uy;
                const float d = -rx * uy + ry * ux;
                if (std::abs (d) > reach)
                    continue;
                const float along = std::erf ((L - t) * inv) + std::erf (t * inv);
                if (along <= 1.0e-4f)
                    continue;
                const float e = std::exp (-d * d / (2.0f * s * s)) * along * norm;
                const size_t idx = (size_t) (y * w + x);
                slow[idx] += e * eSlow;
                flash[idx] += e * eFlash;
            }
    }

    void PhosphorCpu::addBeam (const BeamSample* s, int n, const DisplayParams& p)
    {
        const float k = grat.getWidth() * 0.5f;
        const float cx = grat.getCentreX(), cy = grat.getCentreY();
        const float sigmaPx = std::max (0.45f, p.beamSigma * k);
        const float eSlow = link::sampleEnergy (p, p.persistence);
        const float eFlash = link::sampleEnergy (p, link::kFlashSeconds);
        forEachSegment (s, n, p.smooth != 0, history, historyCount,
                        [&] (float ax, float ay, float bx, float by, float z)
                        {
                            splat (cx + ax * k, cy - ay * k * 0.8f, cx + bx * k, cy - by * k * 0.8f, z * eSlow, z * eFlash, sigmaPx);
                        });
    }

    //==========================================================================================================
    namespace
    {
        /** Gauß-Weichzeichner, getrennt (waagrecht, dann senkrecht), Kern bis 3 Sigma - glatt, ohne Stufen. */
        void gaussian (std::vector<float>& img, int bw, int bh, float sigma)
        {
            const int r = std::max (1, (int) std::ceil (3.0f * sigma));
            std::vector<float> kernel ((size_t) (2 * r + 1));
            float sum = 0.0f;
            for (int k = -r; k <= r; ++k)
                sum += kernel[(size_t) (k + r)] = std::exp (-(float) (k * k) / (2.0f * sigma * sigma));
            for (auto& v : kernel)
                v /= sum;
            std::vector<float> tmp (img.size());
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x)
                {
                    float acc = 0.0f;
                    for (int k = -r; k <= r; ++k)
                        acc += kernel[(size_t) (k + r)] * img[(size_t) (y * bw + std::clamp (x + k, 0, bw - 1))];
                    tmp[(size_t) (y * bw + x)] = acc;
                }
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x)
                {
                    float acc = 0.0f;
                    for (int k = -r; k <= r; ++k)
                        acc += kernel[(size_t) (k + r)] * tmp[(size_t) (std::clamp (y + k, 0, bh - 1) * bw + x)];
                    img[(size_t) (y * bw + x)] = acc;
                }
        }

        inline float smoothstep (float a, float b, float x)
        {
            const float t = std::clamp ((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        inline uint8 toByte (float linear)
        {
            const float v = std::pow (std::clamp (linear, 0.0f, 1.0f), 1.0f / 2.2f);
            return (uint8) std::lround (v * 255.0f);
        }
    }

    Image PhosphorCpu::render (const DisplayParams& p, uint32_t seed) const
    {
        Image img (Image::RGB, w, h, false);
        Image::BitmapData bmp (img, Image::BitmapData::writeOnly);
        ignoreUnused (seed);   // früher Korn - der Schirm bleibt jetzt sauber

        // Licht der Linien (0..1) und daraus der Glow: schmaler Gauß + Hof um helle Stellen (L^3, breiter)
        const auto& tm = toneMap();
        std::vector<float> light ((size_t) (w * h)), narrow, wideG;
        for (size_t i = 0; i < light.size(); ++i)
            light[i] = lineLight (slow[i], flash[i], tm);
        if (p.glow > 0.0f)
        {
            narrow = light;
            gaussian (narrow, w, h, glowSigmaPx (h));
            wideG.resize (light.size());
            for (size_t i = 0; i < light.size(); ++i)
                wideG[i] = light[i] * light[i] * light[i];
            gaussian (wideG, w, h, glowSigmaPx (h) * tm.wideSigma);
        }

        const float gratLit[3] { 1.0f, 0.60f, 0.30f };

        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const size_t i = (size_t) (y * w + x);
                const float halo = p.glow > 0.0f ? p.glow * (tm.narrow * narrow[i] + tm.wide * wideG[i]) : 0.0f;
                const float u = ((float) x + 0.5f) / (float) w * 2.0f - 1.0f, v = ((float) y + 0.5f) / (float) h * 2.0f - 1.0f;
                const float gl = tone (slow[i], tm.exposure);   // weiches Knie: Verweildauer bleibt sichtbar
                const float fl = tone (flash[i], tm.exposure);
                const float mask = gratMask[i] * (1.0f / 255.0f);
                const float r2 = u * u * 0.9f + v * v;
                const float vignette = 1.0f - 0.55f * smoothstep (0.45f, 1.5f, r2);
                // Glas: nur ein schwacher Reflex oben, kein Nebel, kein Korn
                const float glass = 0.004f * std::exp (-((u + 0.45f) * (u + 0.45f) * 1.6f + (v + 0.55f) * (v + 0.55f) * 3.0f))
                                    + 0.003f * smoothstep (0.94f, 1.0f, 1.0f - std::abs (v + 0.78f - 0.12f * u * u));
                // Kontrastkurve: schwache Ränder des Strahls bleiben dunkel (Gamma würde sie sonst anheben) -> dünne Linien
                const float core = std::pow (gl, tm.contrast), coreF = std::pow (fl, tm.contrast);
                // Phosphor-Sättigung: nur die hellsten Stellen (langsam, Kreuzungen) bleichen zu Weiß aus
                const float wt = smoothstep (tm.whiteFrom, 1.0f, light[i]), white = tm.whiteAmount * wt * wt;

                float c[3];
                for (int k = 0; k < 3; ++k)
                {
                    // dunkler, sauberer Grund, ganz leicht in der Phosphorfarbe
                    const float base = (0.0015f + 0.004f * p.glowRgb[k]) * (1.0f - 0.35f * r2);
                    // aktuelles Bild (flash) voll, älteres Nachleuchten gedämpft: man sieht, was gerade passiert
                    const float fresh = p.glowRgb[k] + 0.35f * (p.traceRgb[k] - p.glowRgb[k]);
                    const float lit = p.glowRgb[k] * core * kOldWeight + fresh * coreF + p.glowRgb[k] * halo + white;
                    float col = base + lit;
                    // Raster: geätzt kaum sichtbar, beleuchtet nach ILLUM (0 = verschwindet fast)
                    const float g = mask * std::min (1.0f, 2.5f * p.graticule);
                    col = col * (1.0f - 0.30f * g) + g * (0.015f + gratLit[k] * p.graticule * 0.42f);
                    c[k] = col * vignette + glass;
                }
                bmp.setPixelColour (x, y, Colour (toByte (c[0]), toByte (c[1]), toByte (c[2])));
            }
        return img;
    }

    //==========================================================================================================
    Image makeGraticuleMask (int width, int height)
    {
        Image img (Image::ARGB, std::max (1, width), std::max (1, height), true);
        Graphics g (img);
        const auto area = graticuleArea ({ 0.0f, 0.0f, (float) width, (float) height });
        const float div = area.getWidth() / 10.0f;
        const float lw = std::max (1.0f, div / 42.0f);
        g.setColour (Colours::white.withAlpha (0.85f));
        for (int i = 0; i <= 10; ++i)
            g.fillRect (Rectangle<float> (area.getX() + div * (float) i - lw * 0.5f, area.getY(), lw, area.getHeight()));
        for (int i = 0; i <= 8; ++i)
            g.fillRect (Rectangle<float> (area.getX(), area.getY() + div * (float) i - lw * 0.5f, area.getWidth(), lw));

        // Unterteilung auf den Mittelachsen (5 pro Teilung)
        const float tick = div * 0.12f;
        for (int i = 0; i <= 50; ++i)
        {
            const float x = area.getX() + div * 0.2f * (float) i;
            g.fillRect (Rectangle<float> (x - lw * 0.5f, area.getCentreY() - tick, lw, tick * 2.0f));
        }
        for (int i = 0; i <= 40; ++i)
        {
            const float y = area.getY() + div * 0.2f * (float) i;
            g.fillRect (Rectangle<float> (area.getCentreX() - tick, y - lw * 0.5f, tick * 2.0f, lw));
        }
        // gestrichelte Hilfslinien bei 10 % / 90 % (Anstiegszeit) wie auf echten Rastern
        g.setColour (Colours::white.withAlpha (0.45f));
        for (float row : { 1.4f, 6.6f })
        {
            const float y = area.getY() + div * row;
            for (int i = 0; i < 50; i += 2)
                g.fillRect (Rectangle<float> (area.getX() + div * 0.2f * (float) i, y - lw * 0.4f, div * 0.1f, lw * 0.8f));
        }
        return img;
    }
}

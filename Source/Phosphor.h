#pragma once

// FH Oscilloscope: Phosphor-Modell. Zwei Lichtkanäle pro Pixel - "slow" (Nachleuchten, Zeitkonstante = Persistence)
// und "flash" (frische Spur, 12 ms) -, gefüllt mit Gauß-Liniensegmenten zwischen den Strahlpunkten (langsamer Strahl
// = hell, schneller = dunkel, Formel aus FhScopeLink.h), dann hartes Tonemapping, enger Halo (Glow), Raster, Glas.
//
// Zwei Umsetzungen mit denselben Formeln: ScopeGl (GPU, live im Fenster) und PhosphorCpu (hier: Editor-Bild,
// Snapshots, Tests und Rückfall ohne OpenGL).

#include <juce_graphics/juce_graphics.h>
#include "FhScopeLink.h"
#include <vector>
#include <cmath>
#include <algorithm>

namespace scope
{
    using fh::scopelink::BeamSample;
    using fh::scopelink::DisplayParams;

    /** Einstellungen der Bildröhre (Knöpfe). */
    struct Look
    {
        int mode = 0;                 // scope::Mode
        int phosphor = 0;             // 0 P1, 1 P31, 2 P7, 3 P3
        float intensity = 0.5f;       // 0..1
        float focus = 0.9f;           // 0..1 (1 = ganz scharf)
        float persistence = 0.015f;   // Sekunden (kurz: scharfe Bewegung)
        float graticule = 0.45f;      // 0..1
        float glow = 0.4f;            // 0..1: Glow (schmal + Hof um helle Stellen)
        bool smooth = true;           // Sub-Sample-Interpolation (bandbegrenzt)
        bool generatorOn = false;
    };

    /** Lesbarkeit: älteres Nachleuchten wird mit diesem Faktor gezeigt (aktuelles Bild = 1), und kein Pixel sammelt
        mehr Licht als kMaxLight (sonst staut sich bei vollen Tracks eine helle Fläche). */
    constexpr float kOldWeight = 0.55f;
    constexpr float kMaxLight = 24.0f;

    /** Tonwerte wie bei einer echten Röhre: Helligkeit folgt der Verweildauer des Strahls (langsam = hell, Kreuzungen
        addieren sich), ein weiches Knie (v / (1 + v)) verhindert Ausbrennen und Flecken. Helle Stellen bekommen einen
        etwas größeren Hof (wide, aus L^3), dünne schnelle Linien fast keinen - subtil, aber sichtbar.
        Dieselben Werte nutzen GPU (ScopeGl) und Software (PhosphorCpu); Werkzeuge dürfen sie zum Abstimmen ändern. */
    struct ToneMap
    {
        float exposure = 0.6f;      // Licht -> Ton (v * exposure vor dem Knie)
        float contrast = 1.3f;      // Exponent auf dem Linienton: Strahlränder bleiben dunkel
        float whiteFrom = 0.45f;    // ab hier bleicht der Kern zu Weiß aus (Phosphor-Sättigung)
        float whiteAmount = 0.6f;
        float narrow = 0.8f;        // schmaler Glow (Sigma glowSigmaPx)
        float wide = 2.2f;          // Hof nur um helle Stellen (aus L^3)
        float wideSigma = 3.5f;     // Sigma des Hofs = wideSigma x schmal
        // abgestimmt gegen das Referenzbild (shots\vergleich-referenz.png), 09.12.2026
    };
    ToneMap& toneMap();

    inline float tone (float v, float exposure) noexcept
    {
        v *= exposure;
        return v / (1.0f + v);
    }

    /** Licht einer Linie (0..1): altes Nachleuchten gedämpft + aktuelles Bild. Quelle für den Glow. */
    inline float lineLight (float slow, float flash, const ToneMap& tm) noexcept
    {
        return std::min (1.0f, kOldWeight * tone (slow, tm.exposure) + tone (flash, tm.exposure));
    }

    /** Sigma des Glow-Gauß in Pixeln (schmal: ~1,4 px im 1x-Fenster, wächst mit der Auflösung). */
    inline float glowSigmaPx (int heightPx) noexcept
    {
        return std::max (1.2f, (float) heightPx / 480.0f * 1.6f);
    }

    /** Farben der Phosphore (linear): frische Spur und Nachleuchten. */
    void phosphorColours (int phosphor, float trace[3], float glow[3]);

    /** Look + Abtastrate -> Parameter, wie sie auch über den Scope Link gehen. */
    DisplayParams makeDisplayParams (const Look&, double sampleRate);

    /** Rasterfläche (10 x 8 Teilungen) innerhalb der Schirmfläche: zentriert, 5:4, 88 % der Höhe. */
    juce::Rectangle<float> graticuleArea (juce::Rectangle<float> screen);

    /** Raster (Linien, Mittelachsen mit Unterteilung, 10/90-%-Hilfslinien) als Alpha-Maske der Schirmgröße. */
    juce::Image makeGraticuleMask (int width, int height);

    /** Sub-Sample-Interpolation: Teilstücke pro Sample-Abstand und Länge des Verlaufs (8 Taps Lanczos). */
    constexpr int interpSteps = 4;
    constexpr int historySize = 8;

    /** Strahlpunkte (Raster-Koordinaten) -> Segmente für den Renderer. Ruft emit (x0, y0, x1, y1, z) für jedes
        leuchtende Segment; history/historyCount tragen die letzten Punkte in den nächsten Aufruf. */
    template <typename Emit>
    void forEachSegment (const BeamSample* s, int n, bool interpolate, BeamSample (&history)[historySize], int& historyCount, Emit&& emit);

    //==========================================================================================================
    class PhosphorCpu
    {
    public:
        /** Größe der Schirmfläche in Pixeln. Löscht das Bild. */
        void setSize (int width, int height);
        int getWidth() const  { return w; }
        int getHeight() const { return h; }

        void clear();
        /** Nachleuchten: Bild um dt Sekunden altern lassen. */
        void decay (float dtSeconds, const DisplayParams&);
        /** Neue Strahlpunkte einzeichnen. */
        void addBeam (const BeamSample*, int n, const DisplayParams&);

        /** Fertiges Bild der Schirmfläche (ohne Ecken - die zeichnet der Rahmen). seed = Rauschen. */
        juce::Image render (const DisplayParams&, uint32_t seed) const;

    private:
        void splat (float x0, float y0, float x1, float y1, float eSlow, float eFlash, float sigmaPx);

        int w = 0, h = 0;
        std::vector<float> slow, flash;
        std::vector<uint8_t> gratMask;
        BeamSample history[historySize] {};
        int historyCount = 0;
        juce::Rectangle<float> grat;
    };

    //==========================================================================================================
    namespace detail
    {
        /** Lanczos-4-Gewichte für die Zwischenpunkte t = k / interpSteps zwischen Tap 3 und 4 (8 Taps, Summe 1). */
        struct InterpTable
        {
            float w[interpSteps][historySize] {};
            InterpTable()
            {
                auto sinc = [] (double x) { return std::abs (x) < 1.0e-9 ? 1.0 : std::sin (3.141592653589793 * x) / (3.141592653589793 * x); };
                for (int k = 1; k < interpSteps; ++k)
                {
                    const double t = (double) k / interpSteps;
                    double sum = 0.0, tmp[historySize];
                    for (int j = 0; j < historySize; ++j)
                    {
                        const double x = t - (double) (j - 3);
                        tmp[j] = std::abs (x) < 4.0 ? sinc (x) * sinc (x / 4.0) : 0.0;
                        sum += tmp[j];
                    }
                    for (int j = 0; j < historySize; ++j)
                        w[k][j] = (float) (tmp[j] / sum);
                }
            }
        };
        inline const InterpTable& interpTable() { static const InterpTable table; return table; }
    }

    template <typename Emit>
    void forEachSegment (const BeamSample* s, int n, bool interpolate, BeamSample (&hist)[historySize], int& count, Emit&& emit)
    {
        // hist: die letzten 8 Punkte; ein neuer Punkt erlaubt das Segment hist[3] -> hist[4] (4 Samples Verzug).
        // Interpolation: bandbegrenzt (Lanczos 4), wie ein D/A-Wandler das Signal zwischen den Samples wirklich
        // ausgibt - geht durch jeden Sample-Punkt, glättet nichts weg; gerade Linien bleiben gerade, Ecken spitz.
        const auto& table = detail::interpTable();
        for (int i = 0; i < n; ++i)
        {
            if (count < historySize)
            {
                hist[count++] = s[i];
                continue;
            }
            for (int j = 0; j < historySize - 1; ++j)
                hist[j] = hist[j + 1];
            hist[historySize - 1] = s[i];

            const BeamSample& a = hist[3];
            const BeamSample& b = hist[4];
            if (a.z <= 0.0f || b.z <= 0.0f)
                continue;

            bool allLit = interpolate;
            for (int j = 0; allLit && j < historySize; ++j)
                allLit = hist[j].z > 0.0f;

            if (! allLit)
            {
                emit (a.x, a.y, b.x, b.y, b.z);
                continue;
            }
            float px = a.x, py = a.y;
            for (int k = 1; k <= interpSteps; ++k)
            {
                float qx = b.x, qy = b.y;
                if (k < interpSteps)
                {
                    qx = qy = 0.0f;
                    for (int j = 0; j < historySize; ++j)
                    {
                        qx += table.w[k][j] * hist[j].x;
                        qy += table.w[k][j] * hist[j].y;
                    }
                }
                emit (px, py, qx, qy, b.z / (float) interpSteps);
                px = qx;
                py = qy;
            }
        }
    }
}
#pragma once

// FH Oscilloscope: Strahl. Macht aus dem Stereo-Signal den Weg des Elektronenstrahls auf der Röhre
// (fh::scopelink::BeamSample, x/y in Raster-Koordinaten -1..1, z = Strahlstrom), wie ihn Bildröhre und FH Viewer zeigen.
//   X-Y:   L -> x, R -> y
//   M/S:   um 45° gedreht (Mitte senkrecht, Seite waagrecht) - Mono ist ein senkrechter Strich
//   Y-T:   Zeitablenkung mit Trigger (Pegel, Flanke, Auto/Normal) oder im Takt des Hosts (Schläge pro Bild)

#include "FhScopeLink.h"
#include <algorithm>
#include <atomic>
#include <vector>

namespace scope
{
    using fh::scopelink::BeamSample;

    enum class Mode { xy = 0, yt = 1, midSide = 2 };

    struct BeamSettings
    {
        Mode mode = Mode::xy;
        float voltsX = 0.25f, voltsY = 0.25f;   // Volt (= Vollaussteuerung 1.0) pro Teilung
        float posX = 0.0f, posY = 0.0f;         // Teilungen
        double timebaseMs = 2.0;                // ms pro Teilung (10 Teilungen = ein Durchlauf)
        bool sync = false;                      // Zeitablenkung im Takt des Hosts
        double syncBeats = 4.0;                 // Schläge pro Durchlauf
        float trigLevel = 0.0f;                 // Volt
        bool trigFalling = false;
        bool trigAuto = true;

        // Lesbarkeit (alle aus = reines Messgerät; das Plugin schaltet sie standardmäßig ein)
        bool autoGain = false;                  // Verstärkung folgt dem Pegel: Figur füllt ~80 % des Schirms
        bool autoTime = false;                  // Y-T: Durchlauf = 2 Perioden der erkannten Grundfrequenz
        bool trigFilter = false;                // Trigger auf tiefpassgefiltertem Signal mit Hysterese (steht stabil)
        float detail = 1.0f;                    // 1 = alles; kleiner = Anzeige tiefpassgefiltert (weniger Knäuel)
    };

    struct Transport
    {
        bool playing = false;
        bool hasPosition = false;
        double bpm = 120.0;
        double ppq = 0.0;                       // Position am Blockanfang in Vierteln
    };

    /** Läuft auf dem Audio-Thread, keine Allokation. */
    class BeamBuilder
    {
    public:
        void prepare (double sampleRate);
        void reset();

        /** n Samples (right darf nullptr sein = mono) -> n Strahlpunkte. */
        void process (const float* left, const float* right, int n, const BeamSettings&, const Transport&, BeamSample* out);

        bool isSweeping() const noexcept   { return sweeping; }
        bool lastTriggered() const noexcept { return triggeredRecently; }

        /** Für die Anzeige: wirksame Volt/Div (Auto-Verstärkung) und ms/Div (Auto-Zeit), 0 = Knopf gilt. */
        float getAutoVoltsPerDiv() const noexcept  { return autoVolts.load (std::memory_order_relaxed); }
        float getAutoMsPerDiv() const noexcept     { return autoMs.load (std::memory_order_relaxed); }
        /** Erkannte Grundfrequenz (Hz, 0 = keine). */
        float getDetectedHz() const noexcept       { return detectedHz.load (std::memory_order_relaxed); }

    private:
        void filterDetail (float& a, float& b, float detail);

        double sampleRate = 48000.0;
        double phase = 0.0;
        bool sweeping = false, triggeredRecently = false;
        float prev = 0.0f;
        long long waiting = 0;
        double freePpq = 0.0;

        // Lesbarkeit
        float detailState[2][2] {};             // 2 x einpolig je Kanal
        float env = 0.0f, gain = 1.0f;          // Auto-Verstärkung
        float trigLp[2] {}, trigEnv = 0.0f, trigPrev = 0.0f;
        bool trigArmed = false;
        long long sinceFire = 0;
        double periodEst = 0.0, periodCandidate = 0.0;
        int candidateCount = 0;
        std::atomic<float> autoVolts { 0.0f }, autoMs { 0.0f }, detectedHz { 0.0f };
    };

    //==========================================================================================================
    /** Ring im Prozess (Audio-Thread schreibt, Editor liest) mit derselben Semantik wie der Scope Link. */
    class LocalRing
    {
    public:
        static constexpr int size = 1 << 16;

        LocalRing() : data ((size_t) size) {}

        void write (const BeamSample* s, int n) noexcept
        {
            uint64_t pos = writePos.load (std::memory_order_relaxed);
            for (int i = 0; i < n; ++i)
                data[(size_t) ((pos + (uint64_t) i) & (size - 1))] = s[i];
            writePos.store (pos + (uint64_t) n, std::memory_order_release);
        }

        /** Neue Punkte seit cursor (höchstens maxCount, die neuesten). */
        int read (uint64_t& cursor, BeamSample* dst, int maxCount) const noexcept
        {
            const uint64_t wp = writePos.load (std::memory_order_acquire);
            if (cursor > wp)
                cursor = wp;
            uint64_t start = cursor;
            const uint64_t limit = (uint64_t) std::min (maxCount, size / 2);
            if (wp - start > limit)
                start = wp - limit;
            const int n = (int) (wp - start);
            for (int i = 0; i < n; ++i)
                dst[i] = data[(size_t) ((start + (uint64_t) i) & (size - 1))];
            cursor = wp;
            return n;
        }

        uint64_t position() const noexcept { return writePos.load (std::memory_order_acquire); }

    private:
        std::vector<BeamSample> data;
        std::atomic<uint64_t> writePos { 0 };
    };
}

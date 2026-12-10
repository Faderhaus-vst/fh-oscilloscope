#pragma once

// FH Oscilloscope: Figur. Fährt eine Drahtgitter-Form mit dem Strahl ab (L = x, R = y, nur für den Schirm - das Audio
// des Plugins bleibt unberührt). Die Form wird drawRate-mal pro Sekunde komplett gezeichnet und vom Klang bewegt
// (Modulation, siehe SoundReactor in OscilloscopeDsp.h): Pegel -> Größe/Puls, Bass -> Wölbung, Höhen -> Zittern,
// Transienten -> Stöße und Dreh-Impulse, Aktivität -> Drehung, Stereo -> Neigung. Ohne Klang steht sie still.
// Sprünge zwischen getrennten Linienzügen fährt der Strahl schnell - auf dem Schirm sind sie dann dunkel.

#include "Shapes.h"
#include "Beam.h"
#include <juce_core/juce_core.h>

namespace scope
{
    class Generator
    {
    public:
        struct Settings
        {
            float scale = 1.0f;           // 0.1..1.5 (1 = Form füllt -1..1)
            float spinX = 0.0f;           // Umdrehungen pro Sekunde bei voller Klang-Aktivität (sync: pro Takt)
            float spinY = 0.25f;
            bool sync = false;
            float tiltX = 0.42f, tiltY = 0.6f;   // feste Grundneigung in rad (Würfel sieht räumlich aus)
            float drawRate = 80.0f;       // Hz
            float level = 1.0f;           // linear
            float perspective = 0.35f;    // 0 = parallel
        };

        /** Vom Klang (alles 0 / 1 = Figur steht still in Grundform). */
        struct Modulation
        {
            float size = 1.0f;            // Größe (Pegel, Puls bei Transienten)
            float bulge = 0.0f;           // Wölbung/Verformung (Bass), 0..~0.5
            float jitter = 0.0f;          // Zittern der Kanten (Höhen), in Bildeinheiten
            float activity = 0.0f;        // 0..1: Drehung = spin x activity
            float kickSpinX = 0.0f, kickSpinY = 0.0f;   // zusätzliche Drehung (Umdrehungen/s) aus Transienten
            float tiltZ = 0.0f;           // Neigung in der Bildebene (Stereo-Balance), rad
            float tiltX = 0.0f;           // Kippen (Stereo-Breite), rad
            float wobblePhase = 0.0f;     // Lage der Wölbung (läuft mit dem Bass)
        };

        Generator();
        ~Generator();

        void prepare (double sampleRate);
        void reset();

        /** Message-Thread: neue Form (wird am nächsten Block übernommen). */
        void setShape (const Wireframe&);
        /** Message-Thread: Form freigeben, die der Audio-Thread zurückgegeben hat (Timer). */
        void collectGarbage();

        /** Audio-Thread: schreibt n Strahl-Samples nach left/right (überschreibt). */
        void process (float* left, float* right, int n, const Settings&, const Transport&, const Modulation& = {});

        /** Projektion eines Punkts mit den Winkeln (für Tests und Vorschau). */
        static void project (const Vec3&, float angleX, float angleY, float perspective, float& outX, float& outY);

        float getAngleX() const noexcept { return angleX; }
        float getAngleY() const noexcept { return angleY; }

    private:
        struct Plan;
        void startCycle (const Settings&, const Modulation&);

        double sampleRate = 48000.0;
        double phase = 1.0;         // >= 1: nächster Durchlauf beginnt
        float angleX = 0, angleY = 0;
        int segment = 0;
        uint32_t cycleCount = 0;

        Plan* active = nullptr;
        Plan* incoming = nullptr;   // vom Message-Thread
        Plan* retired = nullptr;    // zurück an den Message-Thread
        juce::SpinLock lock;

        JUCE_DECLARE_NON_COPYABLE (Generator)
    };
}

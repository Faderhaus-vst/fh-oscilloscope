#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Beam.h"
#include "Generator.h"

namespace scope
{
    /** Hört dem Audio zu und macht daraus die Bewegung der Figur (keine Allokation, Audio-Thread):
          Pegel (RMS)          -> Größe und Dreh-Aktivität
          Transienten/Drums    -> Puls (Größe) und Dreh-Impulse
          Bass (< 150 Hz)      -> Wölbung, die mit dem Bass wandert
          Höhen (> 3 kHz)      -> Zittern der Kanten
          Stereo-Balance/Breite -> Neigung in der Bildebene / Kippen
        Stille -> neutrale Modulation: die Figur steht ruhig. */
    class SoundReactor
    {
    public:
        void prepare (double sampleRate);
        void reset();

        /** n Samples (right darf nullptr sein) auswerten; react = Stärke 0..1. */
        Generator::Modulation analyse (const float* left, const float* right, int n, float react);

        bool lastBlockHadOnset() const noexcept { return onsetInBlock; }

    private:
        double sampleRate = 48000.0;
        float bassLp[2] {}, highLp = 0.0f;
        float msLevel = 0.0f, msBass = 0.0f, msHigh = 0.0f, msL = 0.0f, msR = 0.0f, msSide = 0.0f, msMid = 0.0f;
        float fastEnv = 0.0f, slowEnv = 0.0f, punch = 0.0f, kickX = 0.0f, kickY = 0.0f, wobble = 0.0f;
        int refractory = 0, kickSign = 1;
        bool onsetInBlock = false;
    };
}

/** DSP von FH Oscilloscope - ohne JUCE-Processor, damit der Test ihn direkt messen kann.
    Das Audio wird nie verändert (bitgenau, Latenz 0). Berechnet wird nur der Strahl: aus dem Signal (X-Y, Y-T, M/S)
    oder - Figur an - aus der Drahtgitter-Figur, die der Klang bewegt (SoundReactor). */
class OscilloscopeDsp
{
public:
    struct Settings
    {
        scope::BeamSettings beam;
        bool generatorOn = false;               // Figur statt Signal auf dem Schirm
        scope::Generator::Settings generator;
        float react = 0.6f;                     // wie stark der Klang die Figur bewegt (0..1)
    };

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Liest den Block (ändert ihn nicht); beamOut (optional) bekommt einen Strahlpunkt pro Sample. */
    void process (const juce::AudioBuffer<float>&, const Settings&, const scope::Transport& = {}, scope::BeamSample* beamOut = nullptr);

    scope::Generator& generator()               { return gen; }
    scope::BeamBuilder& beamBuilder()           { return beam; }
    const scope::BeamBuilder& beamBuilderConst() const { return beam; }
    const scope::Generator::Modulation& lastModulation() const { return modulation; }

private:
    double sampleRate = 44100.0;
    scope::Generator gen;
    scope::SoundReactor reactor;
    scope::BeamBuilder beam, figureBeam;
    scope::Generator::Modulation modulation;
    juce::AudioBuffer<float> scratch;
};

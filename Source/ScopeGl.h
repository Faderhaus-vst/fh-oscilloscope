#pragma once

// FH Oscilloscope: Bildröhre. Zeichnet den Strahl live auf der GPU (juce_opengl, OpenGL 3.2):
//   1. Akkumulationspuffer (RG32F: Nachleuchten, frische Spur) wird pro Bild gedämpft (exp (-dt / tau)),
//   2. jedes Segment zwischen zwei Strahlpunkten wird als Quad mit Gauß-Querschnitt addiert (geschlossene Form mit
//      erf, Helligkeit ~ Verweildauer: langsam = hell, Sprünge = dunkel), alle Samples, optional Catmull-Rom-geglättet,
//   3. Ausgabe: Tonemapping in Phosphorfarben, Bloom aus den Mip-Stufen, Raster (Textur), Glas, Vignette, Rauschen,
//      runde Ecken in der Farbe der Einfassung.
// Ohne OpenGL (Editor-Bild, Snapshot, alte Treiber) zeichnet PhosphorCpu dasselbe Modell in Software.

#include <juce_opengl/juce_opengl.h>
#include "ScopeProcessor.h"

class CrtScreen : public juce::Component,
                  private juce::OpenGLRenderer,
                  private juce::Timer
{
public:
    CrtScreen (ScopeProcessor&, bool useOpenGL);
    ~CrtScreen() override;

    /** Farbe der Einfassung (Ecken der Röhre). */
    void setBezelColour (juce::Colour);

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isUsingOpenGL() const noexcept   { return glActive; }
    int getGlFrames() const noexcept      { return glFrames.load(); }

private:
    // OpenGLRenderer
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    void timerCallback() override;
    void switchToSoftware();

    // Software
    void renderSoftware (juce::Graphics&);

    ScopeProcessor& processor;
    juce::OpenGLContext context;
    bool glActive = false;
    std::atomic<int> glFrames { 0 };
    std::atomic<bool> glFailed { false };
    std::atomic<int> widthPx { 1 }, heightPx { 1 };
    std::atomic<juce::uint32> bezel { 0xff151515 };
    double attachedAt = 0.0;

    struct Gl;
    std::unique_ptr<Gl> gl;

    scope::PhosphorCpu cpu;
    uint64_t cpuCursor = 0;
    bool cpuPrimed = false;
    double lastCpuFrame = 0.0;
    std::vector<scope::BeamSample> cpuBeam;
    uint32_t noiseSeed = 1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrtScreen)
};

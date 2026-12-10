#pragma once

#include "PbPlugin.h"
#include "OscilloscopeDsp.h"
#include "Phosphor.h"
#include "FhScopeLink.h"

/** FH Oscilloscope: analoges Oszilloskop mit Phosphor-Bildröhre und Generator für Oszilloskop-Musik.
    Audio läuft bitgenau durch (Generator aus), Latenz 0. Der Strahl geht an den Editor (LocalRing) und über den
    FH Scope Link (kit/FhScopeLink.h) an andere Plugins, z.B. FH Viewer. */
class ScopeProcessor : public pb::Processor,
                       private juce::Timer
{
public:
    ScopeProcessor();
    ~ScopeProcessor() override;

    static pb::Layout createLayout();

    juce::StringArray getEditorParameters() const override;
    std::vector<pb::Preset> getFactoryPresets() const override;
    juce::Colour getPluginColour() const override { return juce::Colour (0xff3dff8a); }
    juce::AudioProcessorEditor* createEditor() override;
    juce::Point<int> getEditorSize() const override { return { 1000, 640 }; }

    void prepareDsp (double sampleRate, int maxBlockSize, int numChannels) override;
    void resetDsp() override;
    void processDsp (juce::AudioBuffer<float>&) override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using pb::Processor::processBlock;

    void setStateInformation (const void* data, int sizeInBytes) override;
    void updateTrackProperties (const TrackProperties&) override;

    //--- Editor ---------------------------------------------------------------------------------
    /** Bildröhren-Einstellungen aus den Parametern (Message-Thread oder GL-Thread). */
    scope::Look currentLook() const;
    scope::BeamSettings currentBeamSettings() const;
    double getBeamSampleRate() const noexcept { return beamSampleRate.load(); }
    const scope::LocalRing& beamRing() const noexcept { return ring; }

    /** Generator-Text (Form "Text") und eigene Form (SVG/OBJ). Message-Thread. */
    juce::String getGeneratorText() const;
    void setGeneratorText (const juce::String&);
    /** Lädt eine .svg/.obj und schaltet auf "Eigene"; leerer String = ok, sonst Schlüssel der Fehlermeldung. */
    juce::String loadCustomShape (const juce::File&);
    juce::String getCustomShapeName() const;

    /** Auto-Verstärkung/-Zeit: wirksame Werte für die Anzeige (0 = Knopf gilt), erkannte Grundfrequenz. */
    float getAutoVoltsPerDiv() const noexcept { return dsp.beamBuilderConst().getAutoVoltsPerDiv(); }
    float getAutoMsPerDiv() const noexcept    { return dsp.beamBuilderConst().getAutoMsPerDiv(); }
    float getDetectedHz() const noexcept      { return dsp.beamBuilderConst().getDetectedHz(); }

    /** Zählt echte Trigger (Y-T) - für die Lampe TRIG'D. */
    int getTriggerCount() const noexcept { return triggerCount.load(); }

    /** Scope Link: belegter Platz (-1 = keiner) und Name. */
    int getLinkSlot() const noexcept { return link.getSlot(); }

    /** Für Editor-Bilder und Tests: Einstellungen setzen und Sekunden Audio durchschicken (Message-Thread).
        which = "xy" (Würfel), "yt" (Wellenform), "gen" (Auto im Generator),
        "preset:<n>:synth" / "preset:<n>:drums" (Werks-Preset n mit hartem Synth bzw. Drum-Loop). */
    void runDemo (const juce::String& which, double seconds);

    void setParam (const juce::String& id, float plainValue);

private:
    void timerCallback() override;
    void rebuildShape();
    OscilloscopeDsp::Settings readSettings (const scope::Transport&) const;

    OscilloscopeDsp dsp;
    scope::LocalRing ring;
    fh::scopelink::Writer link;
    std::vector<scope::BeamSample> beamScratch;
    std::atomic<double> beamSampleRate { 48000.0 };
    std::atomic<int> triggerCount { 0 };
    scope::Transport transport;

    int builtShape = -1;
    juce::String builtText, builtCustom;

    juce::CriticalSection trackLock;
    juce::String trackName;
    juce::Colour trackColour;
    bool trackChanged = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScopeProcessor)
};

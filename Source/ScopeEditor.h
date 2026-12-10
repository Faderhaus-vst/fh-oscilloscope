#pragma once

// FH Oscilloscope: das ganze Fenster ist das Gerät - Gehäuse (hell: beiger Kunststoff, dunkel: Graphit), Bildröhre
// mit Einfassung, Anzeige-Streifen, Drehknöpfe mit Skalen, Kippschalter und Lampen. Entworfen auf 1040 x 680,
// frei skalierbar (festes Seitenverhältnis); alle Bounds werden mit dem Faktor gerechnet.

#include "ScopeProcessor.h"
#include "ScopeGl.h"
#include "Controls.h"

class ScopeEditor : public juce::AudioProcessorEditor,
                    private juce::Timer,
                    private juce::ChangeListener,
                    private pb::i18n::Listener
{
public:
    explicit ScopeEditor (ScopeProcessor&);
    ~ScopeEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    static constexpr int designW = 1040, designH = 680;

private:
    struct KnobSpec
    {
        juce::String id;
        scope::ui::ScopeKnob::Style style;
        juce::Rectangle<float> area;     // Design-Koordinaten (Knopf)
        juce::String captionKey;         // Beschriftung (Schlüssel)
        std::vector<float> scaleValues;  // bedruckte Skala (Werte in Parameter-Einheiten), leer = Punkte
        std::vector<juce::String> scaleTexts;
    };
    struct LeverSpec
    {
        juce::String id;
        juce::Rectangle<float> area;
        juce::String captionKey, upKey, downKey;
        bool upIsOn = true;
    };

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // Hell/Dunkel
    void languageChanged() override;
    void updateTheme();
    void renderHousing();
    void showMenu();
    void loadShape();
    juce::Rectangle<int> toScreen (juce::Rectangle<float> design) const;
    juce::String readoutLeft() const;
    juce::String readoutRight();

    ScopeProcessor& processor;
    scope::ui::Palette palette;
    bool dark = true;

    std::unique_ptr<CrtScreen> screen;
    std::vector<KnobSpec> knobSpecs;
    std::vector<LeverSpec> leverSpecs;
    juce::OwnedArray<scope::ui::ScopeKnob> knobs;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::SliderAttachment> attachments;
    juce::OwnedArray<scope::ui::LeverSwitch> levers;
    scope::ui::Lamp powerLamp { juce::Colour (0xff3dff8a) }, trigLamp { juce::Colour (0xffff5a3a) },
                    genLamp { juce::Colour (0xffffb23a) };
    scope::ui::PanelKey menuKey { "MENU" }, loadKey { "LOAD" };
    ds::AluLookAndFeel presetLook;
    std::unique_ptr<pb::PresetBar> presetBar;
    juce::TextEditor textTape;
    scope::ui::FlatSlider intensitySlider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> intensityAttachment;
    juce::OwnedArray<scope::ui::LedKey> ledKeys;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Image housing;
    float k = 1.0f;
    int lastTriggerCount = 0;
    double trigLitUntil = 0.0;
    juce::String message;
    double messageUntil = 0.0;
    juce::String lastHover;
    double hoverUntil = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScopeEditor)
};

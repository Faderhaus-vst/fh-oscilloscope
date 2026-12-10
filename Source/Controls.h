#pragma once

// FH Oscilloscope: Bedienelemente des Geräts, komplett im Code gezeichnet (eigene Optik, nicht Alu/Profi-Linie).
//   ScopeKnob     Drehknopf: groß mit Metallrock (Volt/Div, Zeit/Div), klein mit geriffelter Kappe, oder
//                 Hühnerkopf-Wahlschalter für Auswahl-Parameter (rastet ein)
//   LeverSwitch   Kippschalter (Hebel mit Kugel auf Sechskantmutter), oben = an / zweite Option
//   Lamp          Signallampe mit Glaskappe
//   PanelKey      kleine rechteckige Taste (Laden, Menü)
// Alle Größen ergeben sich aus den Bounds - der Editor skaliert nur die Bounds.

#include <juce_audio_processors/juce_audio_processors.h>

namespace scope::ui
{
    /** Farben von Gehäuse und Bedruckung (hell = beiges Gehäuse, dunkel = Graphit). */
    struct Palette
    {
        bool dark = false;
        juce::Colour bodyTop, bodyBottom, face, faceEdge, ink, inkSoft, accent, bezel, bezelEdge, screw, tape;

        static Palette get (bool dark);
    };

    //==========================================================================================================
    class ScopeKnob : public juce::Slider
    {
    public:
        enum class Style { skirt, small, chicken };

        ScopeKnob (Style, juce::Colour skirtMark = juce::Colour (0xffd8382a));

        void setPositions (int count)       { positions = count; repaint(); }   // Wahlschalter: Rastpunkte
        Style getStyle() const              { return style; }

        /** Winkel (rad, 0 = oben, im Uhrzeigersinn) eines Werts 0..1 - für die Skala, die der Editor druckt. */
        static float angleFor (float proportion)  { return juce::jmap (proportion, -2.35f, 2.35f); }

        void paint (juce::Graphics&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    private:
        Style style;
        juce::Colour mark;
        int positions = 0;
    };

    //==========================================================================================================
    class LeverSwitch : public juce::Button,
                        private juce::AudioProcessorParameter::Listener,
                        private juce::AsyncUpdater
    {
    public:
        /** Gebunden an einen Bool- oder 2-Wege-Auswahl-Parameter (oben = an bzw. zweite Option, wenn upIsOn). */
        LeverSwitch (juce::RangedAudioParameter&, bool upIsOn = true);
        ~LeverSwitch() override;

        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        void clicked() override;

    private:
        void parameterValueChanged (int, float) override  { triggerAsyncUpdate(); }
        void parameterGestureChanged (int, bool) override {}
        void handleAsyncUpdate() override                  { repaint(); }
        bool isUp() const;

        juce::RangedAudioParameter& parameter;
        bool upIsOn;
    };

    //==========================================================================================================
    class Lamp : public juce::Component
    {
    public:
        explicit Lamp (juce::Colour colour) : colour (colour) {}
        void setLit (float amount)   { if (std::abs (amount - lit) > 0.01f) { lit = amount; repaint(); } }
        void setColour (juce::Colour c) { if (c != colour) { colour = c; repaint(); } }
        void paint (juce::Graphics&) override;

    private:
        juce::Colour colour;
        float lit = 0.0f;
    };

    //==========================================================================================================
    class PanelKey : public juce::Button
    {
    public:
        explicit PanelKey (const juce::String& name) : juce::Button (name) {}
        void setDark (bool d)   { dark = d; repaint(); }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    private:
        bool dark = false;
    };

    //==========================================================================================================
    /** Flacher Schieber (Intensity): versenkte Bahn, Füllung in der Phosphorfarbe, schmaler Griff, Wert rechts.
        Sauber und gut lesbar, im Stil der Faderhaus-Bedienelemente. */
    class FlatSlider : public juce::Slider
    {
    public:
        FlatSlider();
        void setLook (bool dark, juce::Colour fill)   { isDark = dark; fillColour = fill; repaint(); }
        void paint (juce::Graphics&) override;

    private:
        bool isDark = false;
        juce::Colour fillColour { 0xff3dff8a };
    };

    //==========================================================================================================
    /** Kleine Taste mit LED (Bool-Parameter): an = LED leuchtet in der Phosphorfarbe. */
    class LedKey : public juce::Button,
                   private juce::AudioProcessorParameter::Listener,
                   private juce::AsyncUpdater
    {
    public:
        LedKey (juce::RangedAudioParameter&, const juce::String& text);
        ~LedKey() override;
        void setLook (bool dark, juce::Colour led)    { isDark = dark; ledColour = led; repaint(); }
        void setText (const juce::String& t)          { setButtonText (t); repaint(); }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        void clicked() override;

    private:
        void parameterValueChanged (int, float) override  { triggerAsyncUpdate(); }
        void parameterGestureChanged (int, bool) override {}
        void handleAsyncUpdate() override                  { repaint(); }

        juce::RangedAudioParameter& parameter;
        bool isDark = false;
        juce::Colour ledColour { 0xff3dff8a };
    };

    /** Bedruckung: Großbuchstaben, enge Laufweite. */
    juce::Font printFont (float height, bool bold = true);
}

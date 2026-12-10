#include "Controls.h"
#include "DesignSystem.h"

namespace scope::ui
{
    using namespace juce;

    Palette Palette::get (bool dark)
    {
        Palette p;
        p.dark = dark;
        if (dark)
        {
            p.bodyTop   = Colour (0xff3a3c3e);
            p.bodyBottom= Colour (0xff222325);
            p.face      = Colour (0xff2c2e30);
            p.faceEdge  = Colour (0xff17181a);
            p.ink       = Colour (0xffe9e2d2);
            p.inkSoft   = Colour (0xffa9a394);
            p.accent    = Colour (0xffe0a04a);
            p.bezel     = Colour (0xff0d0e0f);
            p.bezelEdge = Colour (0xff4a4c4f);
            p.screw     = Colour (0xff8d8f92);
            p.tape      = Colour (0xff141414);
        }
        else
        {
            p.bodyTop   = Colour (0xffded5bf);
            p.bodyBottom= Colour (0xffc2b79c);
            p.face      = Colour (0xffd4cab2);
            p.faceEdge  = Colour (0xff9e9479);
            p.ink       = Colour (0xff2b2721);
            p.inkSoft   = Colour (0xff6d6556);
            p.accent    = Colour (0xff9a3a1e);
            p.bezel     = Colour (0xff1a1a19);
            p.bezelEdge = Colour (0xff5b5850);
            p.screw     = Colour (0xffb9b6ad);
            p.tape      = Colour (0xff1c1c1c);
        }
        return p;
    }

    Font printFont (float height, bool bold)
    {
        Font f (ds::font (height, bold ? ds::Weight::bold : ds::Weight::semiBold));
        f.setExtraKerningFactor (0.06f);
        return f;
    }

    //==========================================================================================================
    ScopeKnob::ScopeKnob (Style s, Colour skirtMark) : style (s), mark (skirtMark)
    {
        setSliderStyle (RotaryHorizontalVerticalDrag);
        setTextBoxStyle (NoTextBox, false, 0, 0);
        setRotaryParameters (MathConstants<float>::twoPi - 2.35f, MathConstants<float>::twoPi + 2.35f, true);
        setMouseDragSensitivity (style == Style::chicken ? 160 : 260);
        setVelocityBasedMode (false);
        setScrollWheelEnabled (true);
        setMouseCursor (MouseCursor::PointingHandCursor);
    }

    void ScopeKnob::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
    {
        if (style == Style::chicken && getInterval() > 0.0)
        {
            const double step = (w.deltaY > 0 ? 1.0 : -1.0) * (w.isReversed ? -1.0 : 1.0);
            setValue (jlimit (getMinimum(), getMaximum(), getValue() + step * getInterval()), sendNotificationSync);
            return;
        }
        Slider::mouseWheelMove (e, w);
    }

    namespace
    {
        Rectangle<float> circle (Point<float> centre, float r)
        {
            return Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (centre);
        }
    }

    void ScopeKnob::paint (Graphics& g)
    {
        const auto b = getLocalBounds().toFloat();
        const float R = jmin (b.getWidth(), b.getHeight()) * 0.5f - 1.0f;
        const auto c = b.getCentre();
        const float prop = (float) valueToProportionOfLength (getValue());
        const float angle = angleFor (prop);

        // Schatten auf der Frontplatte
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (Colours::black.withAlpha (0.10f));
            g.fillEllipse (circle (c.translated (R * 0.04f * (float) i, R * 0.07f * (float) i), R * (0.95f + 0.02f * (float) i)));
        }

        const float capR = style == Style::skirt ? R * 0.60f : (style == Style::small ? R * 0.92f : R * 0.50f);

        if (style == Style::skirt)
        {
            // Metallrock: gebürstet, mit Teilstrichen (drehen mit) und Zeigerlinie
            const auto skirt = circle (c, R);
            g.setGradientFill (ColourGradient (Colour (0xffeceae4), c.x - R * 0.6f, c.y - R * 0.7f, Colour (0xff6d6d69), c.x + R * 0.7f, c.y + R, true));
            g.fillEllipse (skirt);
            for (int i = 0; i < 48; ++i)
            {
                const float a = MathConstants<float>::twoPi * (float) i / 48.0f;
                const float shade = 0.5f + 0.5f * std::sin (a * 2.0f + 0.6f);
                g.setColour (Colours::white.withAlpha (0.04f + 0.10f * shade));
                g.drawLine (Line<float> (c.getPointOnCircumference (capR, a), c.getPointOnCircumference (R * 0.98f, a)), R * 0.05f);
            }
            g.setColour (Colours::black.withAlpha (0.55f));
            for (int i = 0; i < 30; ++i)
            {
                const float a = angle + MathConstants<float>::twoPi * (float) i / 30.0f;
                const float inner = (i % 5 == 0) ? R * 0.80f : R * 0.88f;
                g.drawLine (Line<float> (c.getPointOnCircumference (inner, a), c.getPointOnCircumference (R * 0.97f, a)), jmax (0.6f, R * 0.025f));
            }
            g.setColour (Colours::black.withAlpha (0.5f));
            g.drawEllipse (skirt.reduced (0.5f), 1.0f);
            g.setColour (mark);
            g.drawLine (Line<float> (c.getPointOnCircumference (capR * 1.02f, angle), c.getPointOnCircumference (R * 0.97f, angle)), jmax (1.4f, R * 0.07f));
        }

        if (style == Style::chicken)
        {
            g.setGradientFill (ColourGradient (Colour (0xff3a3a3a), c.x, c.y - R, Colour (0xff0b0b0b), c.x, c.y + R, false));
            g.fillEllipse (circle (c, capR * 1.18f));
            // Hühnerkopf: spitz zulaufender Griff
            Path head;
            const float len = R * 0.98f, back = R * 0.62f, wBase = capR * 0.95f;
            head.startNewSubPath (0.0f, -len);
            head.quadraticTo (wBase * 0.55f, -len * 0.55f, wBase, 0.0f);
            head.quadraticTo (wBase * 0.9f, back * 0.9f, 0.0f, back);
            head.quadraticTo (-wBase * 0.9f, back * 0.9f, -wBase, 0.0f);
            head.quadraticTo (-wBase * 0.55f, -len * 0.55f, 0.0f, -len);
            head.closeSubPath();
            head.applyTransform (AffineTransform::rotation (angle).translated (c));
            g.setColour (Colours::black.withAlpha (0.35f));
            g.fillPath (head, AffineTransform::translation (R * 0.05f, R * 0.08f));
            g.setGradientFill (ColourGradient (Colour (0xff4a4a4a), c.x - R * 0.4f, c.y - R * 0.6f, Colour (0xff050505), c.x + R * 0.5f, c.y + R * 0.6f, false));
            g.fillPath (head);
            g.setColour (Colours::white.withAlpha (0.12f));
            g.strokePath (head, PathStrokeType (jmax (0.6f, R * 0.03f)));
            g.setColour (Colour (0xfff2efe6));
            g.drawLine (Line<float> (c.getPointOnCircumference (R * 0.10f, angle), c.getPointOnCircumference (len * 0.88f, angle)), jmax (1.4f, R * 0.08f));
        }
        else
        {
            // Kappe aus Bakelit mit Riffelung
            g.setGradientFill (ColourGradient (Colour (0xff3b3b3b), c.x - capR * 0.5f, c.y - capR * 0.8f, Colour (0xff070707), c.x + capR * 0.4f, c.y + capR, false));
            g.fillEllipse (circle (c, capR));
            const int ribs = style == Style::small ? 24 : 32;
            for (int i = 0; i < ribs; ++i)
            {
                const float a = angle + MathConstants<float>::twoPi * (float) i / (float) ribs;
                const float lightness = 0.5f + 0.5f * std::cos (a + 0.8f);
                g.setColour (Colours::white.withAlpha (0.05f + 0.13f * lightness));
                g.drawLine (Line<float> (c.getPointOnCircumference (capR * 0.80f, a), c.getPointOnCircumference (capR * 0.99f, a)), jmax (0.7f, capR * 0.06f));
            }
            const auto top = circle (c, capR * 0.76f);
            g.setGradientFill (ColourGradient (Colour (0xff4b4b4b), c.x - capR * 0.4f, c.y - capR * 0.6f, Colour (0xff121212), c.x + capR * 0.4f, c.y + capR * 0.6f, true));
            g.fillEllipse (top);
            g.setColour (Colours::white.withAlpha (0.18f));
            g.drawEllipse (top, jmax (0.5f, capR * 0.03f));
            g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.20f), c.x - capR * 0.35f, c.y - capR * 0.45f,
                                               Colours::transparentWhite, c.x - capR * 0.05f, c.y - capR * 0.05f, true));
            g.fillEllipse (top);
            g.setColour (Colour (0xfff2efe6));
            g.drawLine (Line<float> (c.getPointOnCircumference (capR * 0.15f, angle), c.getPointOnCircumference (capR * 0.92f, angle)),
                        jmax (1.3f, capR * 0.11f));
        }

        if (! isEnabled())
        {
            g.setColour (Colours::grey.withAlpha (0.45f));
            g.fillEllipse (circle (c, R));
        }
    }

    //==========================================================================================================
    LeverSwitch::LeverSwitch (RangedAudioParameter& p, bool up) : Button (p.getName (64)), parameter (p), upIsOn (up)
    {
        parameter.addListener (this);
        setMouseCursor (MouseCursor::PointingHandCursor);
    }

    LeverSwitch::~LeverSwitch()
    {
        parameter.removeListener (this);
    }

    bool LeverSwitch::isUp() const
    {
        const bool on = parameter.getValue() > 0.5f;
        return upIsOn ? on : ! on;
    }

    void LeverSwitch::clicked()
    {
        const float next = parameter.getValue() > 0.5f ? 0.0f : 1.0f;
        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost (next);
        parameter.endChangeGesture();
        repaint();
    }

    void LeverSwitch::paintButton (Graphics& g, bool highlighted, bool)
    {
        const auto b = getLocalBounds().toFloat();
        const auto c = b.getCentre();
        const float s = jmin (b.getWidth() * 0.5f, b.getHeight() * 0.32f);
        const bool up = isUp();

        // Sechskantmutter
        Path hex;
        for (int i = 0; i < 6; ++i)
        {
            const auto p = c.getPointOnCircumference (s * 0.62f, MathConstants<float>::pi / 6.0f + MathConstants<float>::pi / 3.0f * (float) i);
            if (i == 0) hex.startNewSubPath (p); else hex.lineTo (p);
        }
        hex.closeSubPath();
        g.setColour (Colours::black.withAlpha (0.3f));
        g.fillPath (hex, AffineTransform::translation (s * 0.06f, s * 0.12f));
        g.setGradientFill (ColourGradient (Colour (0xffeeeeea), c.x - s * 0.5f, c.y - s * 0.5f, Colour (0xff7a7a76), c.x + s * 0.5f, c.y + s * 0.5f, false));
        g.fillPath (hex);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.strokePath (hex, PathStrokeType (jmax (0.6f, s * 0.04f)));
        g.setColour (Colour (0xff2a2a2a));
        g.fillEllipse (circle (c, s * 0.28f));

        // Hebel: verjüngt, mit Kugel
        const float dir = up ? -1.0f : 1.0f;
        const auto tip = c.translated (0.0f, dir * s * 1.45f);
        Path lever;
        lever.startNewSubPath (c.x - s * 0.20f, c.y);
        lever.lineTo (tip.x - s * 0.13f, tip.y);
        lever.lineTo (tip.x + s * 0.13f, tip.y);
        lever.lineTo (c.x + s * 0.20f, c.y);
        lever.closeSubPath();
        g.setColour (Colours::black.withAlpha (0.28f));
        g.fillPath (lever, AffineTransform::translation (s * 0.18f, s * 0.22f));
        g.setGradientFill (ColourGradient (Colour (0xff8d8d89), c.x - s * 0.2f, c.y, Colour (0xfff7f7f4), c.x + s * 0.02f, c.y, false));
        g.fillPath (lever);
        const auto ball = circle (tip, s * 0.21f);
        g.setGradientFill (ColourGradient (Colours::white, ball.getX() + ball.getWidth() * 0.3f, ball.getY() + ball.getHeight() * 0.3f,
                                           Colour (0xff6c6c68), ball.getRight(), ball.getBottom(), true));
        g.fillEllipse (ball);
        g.setColour (Colours::black.withAlpha (0.4f));
        g.drawEllipse (ball, jmax (0.5f, s * 0.03f));

        if (highlighted)
        {
            g.setColour (Colours::white.withAlpha (0.08f));
            g.fillEllipse (circle (c, s * 0.8f));
        }
    }

    //==========================================================================================================
    void Lamp::paint (Graphics& g)
    {
        const auto b = getLocalBounds().toFloat();
        const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();

        // Chromfassung
        g.setGradientFill (ColourGradient (Colour (0xfff0f0ec), c.x - r, c.y - r, Colour (0xff5e5e5a), c.x + r, c.y + r, false));
        g.fillEllipse (circle (c, r * 0.98f));
        // Glaskappe
        const auto off = colour.withMultipliedBrightness (0.28f).withMultipliedSaturation (0.7f);
        const auto on = colour.brighter (0.2f);
        g.setGradientFill (ColourGradient (off.interpolatedWith (Colours::white, 0.12f + 0.6f * lit), c.x - r * 0.2f, c.y - r * 0.3f,
                                           off.interpolatedWith (on, lit), c.x + r * 0.5f, c.y + r * 0.6f, true));
        g.fillEllipse (circle (c, r * 0.70f));
        if (lit > 0.0f)
        {
            g.setGradientFill (ColourGradient (on.withAlpha (0.55f * lit), c.x, c.y, on.withAlpha (0.0f), c.x + r, c.y, true));
            g.fillEllipse (circle (c, r));
        }
        g.setColour (Colours::white.withAlpha (0.55f));
        g.fillEllipse (circle (c.translated (-r * 0.25f, -r * 0.28f), r * 0.16f));
    }

    //==========================================================================================================
    void PanelKey::paintButton (Graphics& g, bool highlighted, bool down)
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        const float rr = b.getHeight() * 0.18f;
        g.setColour (Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (b.translated (0.0f, down ? 0.5f : 1.5f), rr);
        if (down)
            b.translate (0.0f, 1.0f);
        const auto top = dark ? Colour (0xff5a5c5f) : Colour (0xff4a4844);
        g.setGradientFill (ColourGradient (top.brighter (highlighted ? 0.25f : 0.12f), b.getX(), b.getY(), top.darker (0.5f), b.getX(), b.getBottom(), false));
        g.fillRoundedRectangle (b, rr);
        g.setColour (Colours::white.withAlpha (0.15f));
        g.drawRoundedRectangle (b.reduced (0.5f), rr, 1.0f);
        g.setColour (Colour (0xfff0ece2));
        g.setFont (printFont (b.getHeight() * 0.42f));
        g.drawText (getButtonText(), b, Justification::centred, false);
    }

    //==========================================================================================================
    FlatSlider::FlatSlider()
    {
        setSliderStyle (LinearHorizontal);
        setTextBoxStyle (NoTextBox, false, 0, 0);
        setVelocityBasedMode (false);
        setMouseCursor (MouseCursor::PointingHandCursor);
    }

    void FlatSlider::paint (Graphics& g)
    {
        auto b = getLocalBounds().toFloat();
        const float h = b.getHeight();
        const float valueW = h * 2.4f;
        auto track = b.withTrimmedRight (valueW).reduced (0.0f, h * 0.30f);
        const float r = track.getHeight() * 0.5f;
        const float prop = (float) valueToProportionOfLength (getValue());

        // versenkte Bahn
        g.setColour (isDark ? Colour (0xff0d0e0f) : Colour (0xff2a2722));
        g.fillRoundedRectangle (track, r);
        g.setColour (Colours::white.withAlpha (isDark ? 0.10f : 0.35f));
        g.drawLine (track.getX() + r, track.getBottom() + 0.5f, track.getRight() - r, track.getBottom() + 0.5f, 1.0f);

        // Füllung
        auto fill = track.withWidth (jmax (track.getHeight(), track.getWidth() * prop));
        g.setColour (fillColour.withAlpha (isEnabled() ? 0.9f : 0.4f));
        g.fillRoundedRectangle (fill.reduced (1.0f), r - 1.0f);

        // Griff: schmal, flach
        const float x = track.getX() + track.getWidth() * prop;
        const auto thumb = Rectangle<float> (h * 0.28f, h * 0.86f).withCentre ({ jlimit (track.getX() + 2.0f, track.getRight() - 2.0f, x), b.getCentreY() });
        g.setColour (Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (thumb.translated (0.0f, 1.0f), 2.0f);
        g.setColour (isDark ? Colour (0xffe9e2d2) : Colour (0xfff4efe4));
        g.fillRoundedRectangle (thumb, 2.0f);

        // Wert
        g.setColour (isDark ? Colour (0xffe9e2d2) : Colour (0xff2b2721));
        g.setFont (printFont (h * 0.52f));
        g.drawText (String (roundToInt (prop * 100.0f)) + "%", b.withLeft (b.getRight() - valueW + h * 0.25f), Justification::centredRight, false);
    }

    //==========================================================================================================
    LedKey::LedKey (RangedAudioParameter& p, const String& text) : Button (text), parameter (p)
    {
        parameter.addListener (this);
        setMouseCursor (MouseCursor::PointingHandCursor);
    }

    LedKey::~LedKey()
    {
        parameter.removeListener (this);
    }

    void LedKey::clicked()
    {
        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost (parameter.getValue() > 0.5f ? 0.0f : 1.0f);
        parameter.endChangeGesture();
        repaint();
    }

    void LedKey::paintButton (Graphics& g, bool highlighted, bool down)
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        const float rr = b.getHeight() * 0.22f;
        const bool on = parameter.getValue() > 0.5f;
        g.setColour (Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (b.translated (0.0f, down ? 0.4f : 1.2f), rr);
        if (down)
            b.translate (0.0f, 0.8f);
        const auto top = isDark ? Colour (0xff3e4043) : Colour (0xff4a4844);
        g.setColour (top.brighter (highlighted ? 0.18f : 0.0f));
        g.fillRoundedRectangle (b, rr);
        g.setColour (Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (b.reduced (0.5f), rr, 1.0f);

        // LED
        const float d = b.getHeight() * 0.34f;
        const auto led = Rectangle<float> (d, d).withCentre ({ b.getX() + b.getHeight() * 0.48f, b.getCentreY() });
        if (on)
        {
            g.setColour (ledColour.withAlpha (0.35f));
            g.fillEllipse (led.expanded (d * 0.45f));
        }
        g.setColour (on ? ledColour : Colour (0xff1c1c1c));
        g.fillEllipse (led);

        g.setColour (Colour (0xfff0ece2).withAlpha (on ? 1.0f : 0.75f));
        g.setFont (printFont (b.getHeight() * 0.48f));
        g.drawText (getButtonText(), b.withTrimmedLeft (b.getHeight() * 0.86f).withTrimmedRight (b.getHeight() * 0.2f),
                    Justification::centred, false);
    }
}
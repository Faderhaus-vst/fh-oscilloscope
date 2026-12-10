#include "ScopeEditor.h"

using namespace juce;
using scope::ui::ScopeKnob;
using scope::ui::printFont;

namespace
{
    using R = Rectangle<float>;

    /** Kreis um eine Mitte (Design-Koordinaten). */
    R knobAt (float cx, float cy, float size)   { return R (size, size).withCentre ({ cx, cy }); }

    // Flächen (Design 1040 x 680)
    const R bezelArea   { 22.0f, 58.0f, 584.0f, 472.0f };
    const R screenArea  { 44.0f, 80.0f, 540.0f, 432.0f };
    const R readoutArea { 44.0f, 542.0f, 540.0f, 30.0f };
    const R sectionA    { 624.0f, 58.0f, 396.0f, 184.0f };
    const R sectionB    { 624.0f, 250.0f, 396.0f, 172.0f };
    const R sectionC    { 624.0f, 430.0f, 396.0f, 240.0f };

    /** Großbuchstaben auch für Umlaute (toUpperCase lässt sie je nach System stehen). */
    String upper (const String& s)
    {
        return s.toUpperCase()
                .replace (String::fromUTF8 ("ä"), String::fromUTF8 ("Ä"))
                .replace (String::fromUTF8 ("ö"), String::fromUTF8 ("Ö"))
                .replace (String::fromUTF8 ("ü"), String::fromUTF8 ("Ü"))
                .replace (String::fromUTF8 ("ß"), "SS");
    }
}

//==============================================================================================================
ScopeEditor::ScopeEditor (ScopeProcessor& p) : AudioProcessorEditor (p), processor (p)
{
    // Editor-Bild / Snapshot: Demo-Signal durchschicken, Röhre in Software zeichnen
    const auto demo = SystemStats::getEnvironmentVariable ("FH_OSC_DEMO", {});
    if (demo.isNotEmpty())
        processor.runDemo (demo, 1.2);

    screen = std::make_unique<CrtScreen> (processor, demo.isEmpty());
    addAndMakeVisible (*screen);

    const float big = 86.0f, small = 44.0f;
    knobSpecs = {
        // unter der Röhre

        { "focus",     ScopeKnob::Style::small,   knobAt (214, 616, small), "cap.focus", {}, {} },
        { "persist",   ScopeKnob::Style::small,   knobAt (282, 616, small), "cap.persist", { 2.0f, 20.0f, 200.0f, 4000.0f }, { "2", "20", "200", "4k" } },
        { "glow",      ScopeKnob::Style::small,   knobAt (350, 616, small), "cap.glow", {}, {} },
        { "detail",    ScopeKnob::Style::small,   knobAt (418, 616, small), "cap.detail", {}, {} },
        { "graticule", ScopeKnob::Style::small,   knobAt (486, 616, small), "cap.graticule", {}, {} },
        { "phosphor",  ScopeKnob::Style::chicken, knobAt (556, 616, 46),    "cap.phosphor", {}, { "P1", "P31", "P7", "P3", "P11" } },
        // Abschnitt A: Betriebsart und Ablenkung
        { "mode",      ScopeKnob::Style::chicken, knobAt (674, 142, 60),    "cap.mode", {}, { "X-Y", "Y-T", "M/S" } },
        { "voltsX",    ScopeKnob::Style::skirt,   knobAt (778, 140, big),   "cap.voltsX", { 0.01f, 0.05f, 0.2f, 1.0f, 2.0f }, { ".01", ".05", ".2", "1", "2" } },
        { "voltsY",    ScopeKnob::Style::skirt,   knobAt (890, 140, big),   "cap.voltsY", { 0.01f, 0.05f, 0.2f, 1.0f, 2.0f }, { ".01", ".05", ".2", "1", "2" } },
        { "posX",      ScopeKnob::Style::small,   knobAt (982, 112, 36),    "cap.posX", {}, {} },
        { "posY",      ScopeKnob::Style::small,   knobAt (982, 192, 36),    "cap.posY", {}, {} },
        // Abschnitt B: Zeitablenkung und Trigger
        { "timebase",  ScopeKnob::Style::skirt,   knobAt (690, 336, big),   "cap.timebase", { 0.01f, 0.1f, 1.0f, 10.0f, 200.0f }, { ".01", ".1", "1", "10", "200" } },
        { "tbBeats",   ScopeKnob::Style::chicken, knobAt (842, 336, 52),    "cap.tbBeats", {}, {} },
        { "trigLevel", ScopeKnob::Style::small,   knobAt (944, 376, 40),    "cap.trigLevel", { -1.0f, 0.0f, 1.0f }, { "-1", "0", "+1" } },
        // Abschnitt C: Generator
        { "shape",     ScopeKnob::Style::chicken, knobAt (752, 506, 54),    "cap.shape", {}, {} },
        { "spinX",     ScopeKnob::Style::small,   knobAt (850, 500, 40),    "cap.spinX", {}, {} },
        { "spinY",     ScopeKnob::Style::small,   knobAt (910, 500, 40),    "cap.spinY", {}, {} },
        { "genScale",  ScopeKnob::Style::small,   knobAt (970, 500, 40),    "cap.genScale", {}, {} },
        { "drawRate",  ScopeKnob::Style::small,   knobAt (780, 606, 40),    "cap.drawRate", {}, {} },
        { "react",     ScopeKnob::Style::small,   knobAt (836, 606, 40),    "cap.react", {}, {} },
    };
    leverSpecs = {

        { "tbSync",    R (770, 312, 30, 46),  "cap.tbSync", "cap.beat", "cap.ms" },
        { "trigSlope", R (900, 280, 30, 46),  "cap.slope", "-", "+", true },
        { "trigMode",  R (968, 280, 30, 46),  "cap.trigMode", "cap.norm", "cap.auto" },
        { "genOn",     R (642, 476, 30, 46),  "cap.genOn", "cap.on", "cap.off" },
        { "genSync",   R (874, 586, 30, 46),  "cap.genSync", "cap.beat", "cap.free" },


    };

    for (auto& spec : knobSpecs)
    {
        auto* knob = knobs.add (new ScopeKnob (spec.style));
        auto* param = processor.params.getParameter (spec.id);
        if (spec.style == ScopeKnob::Style::chicken)
            if (auto* choice = dynamic_cast<AudioParameterChoice*> (param))
                knob->setPositions (choice->choices.size());
        addAndMakeVisible (knob);
        attachments.add (new AudioProcessorValueTreeState::SliderAttachment (processor.params, spec.id, *knob));
        if (param != nullptr)
            knob->setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
    }
    for (auto& spec : leverSpecs)
        if (auto* param = processor.params.getParameter (spec.id))
            addAndMakeVisible (levers.add (new scope::ui::LeverSwitch (*param, spec.upIsOn)));

    // Intensity: flacher Schieber; Auto-Funktionen und Interpolation: LED-Tasten
    addAndMakeVisible (intensitySlider);
    intensityAttachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.params, "intensity", intensitySlider);
    if (auto* p = processor.params.getParameter ("intensity"))
        intensitySlider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    for (auto [id, key] : { std::pair<const char*, const char*> { "autoGain", "key.autoGain" }, { "autoTime", "key.autoTime" },
                            { "trigFilter", "key.trigFilter" }, { "smooth", "key.interp" } })
        if (auto* p = processor.params.getParameter (id))
        {
            auto* lk = ledKeys.add (new scope::ui::LedKey (*p, upper (pb::tr (key))));
            lk->getProperties().set ("textKey", key);
            addAndMakeVisible (lk);
        }

    addAndMakeVisible (powerLamp);
    addAndMakeVisible (trigLamp);
    addAndMakeVisible (genLamp);
    powerLamp.setLit (1.0f);
    addAndMakeVisible (menuKey);
    presetBar = std::make_unique<pb::PresetBar> (processor.presets());
    presetBar->setLookAndFeel (&presetLook);
    addAndMakeVisible (*presetBar);
    addAndMakeVisible (loadKey);
    menuKey.onClick = [this] { showMenu(); };
    loadKey.onClick = [this] { loadShape(); };

    textTape.setText (processor.getGeneratorText(), false);
    textTape.setJustification (Justification::centred);
    textTape.setInputRestrictions (24);
    textTape.setColour (TextEditor::backgroundColourId, Colours::transparentBlack);
    textTape.setColour (TextEditor::outlineColourId, Colours::transparentBlack);
    textTape.setColour (TextEditor::focusedOutlineColourId, Colours::transparentBlack);
    textTape.setColour (TextEditor::textColourId, Colour (0xfff4f1e8));
    textTape.setColour (TextEditor::highlightColourId, Colour (0x553dff8a));
    textTape.setColour (CaretComponent::caretColourId, Colour (0xfff4f1e8));
    auto commitText = [this]
    {
        processor.setGeneratorText (textTape.getText());
        if ((int) processor.params.getRawParameterValue ("shape")->load() != (int) scope::ShapeKind::text)
            processor.setParam ("shape", (float) scope::ShapeKind::text);
    };
    textTape.onReturnKey = commitText;
    textTape.onFocusLost = commitText;
    addAndMakeVisible (textTape);

    ds::Theme::get().addChangeListener (this);
    updateTheme();

    setResizable (true, true);
    setResizeLimits (designW * 7 / 10, designH * 7 / 10, designW * 2, designH * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) designW / (double) designH);
    setSize (designW, designH);
    timerCallback();   // Lampen gleich richtig (auch im Editor-Bild)
    startTimerHz (20);
}

ScopeEditor::~ScopeEditor()
{
    stopTimer();
    if (presetBar != nullptr)
        presetBar->setLookAndFeel (nullptr);
    presetBar = nullptr;
    ds::Theme::get().removeChangeListener (this);
}

Rectangle<int> ScopeEditor::toScreen (Rectangle<float> d) const
{
    return Rectangle<float> (d.getX() * k, d.getY() * k, d.getWidth() * k, d.getHeight() * k).getSmallestIntegerContainer();
}

void ScopeEditor::resized()
{
    k = (float) getWidth() / (float) designW;
    screen->setBounds (toScreen (screenArea));
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (toScreen (knobSpecs[(size_t) i].area));
    for (int i = 0; i < levers.size(); ++i)
        levers[i]->setBounds (toScreen (leverSpecs[(size_t) i].area));
    powerLamp.setBounds (toScreen (R (566, 20, 18, 18)));
    trigLamp.setBounds (toScreen (R (990, 366, 18, 18)));
    genLamp.setBounds (toScreen (R (648, 554, 18, 18)));
    menuKey.setBounds (toScreen (R (952, 16, 56, 24)));
    // Preset-Leiste des Kits (Pfeile + Feld + Menü) im Kopf zwischen Lüftung und MENU
    presetBar->setBounds (toScreen (R (696, 6, 248, 44)));
    loadKey.setBounds (toScreen (R (640, 632, 54, 22)));
    intensitySlider.setBounds (toScreen (R (30, 604, 150, 24)));
    const R keyAreas[] { R (794, 214, 82, 18), R (708, 405, 76, 16), R (790, 405, 70, 16), R (412, 26, 64, 18) };
    for (int i = 0; i < ledKeys.size() && i < 4; ++i)
        ledKeys[i]->setBounds (toScreen (keyAreas[i]));
    textTape.setBounds (toScreen (R (676, 594, 76, 22)));
    textTape.applyFontToAllText (printFont (10.5f * k));
    renderHousing();
}

void ScopeEditor::updateTheme()
{
    dark = ds::Theme::get().isDark();
    palette = scope::ui::Palette::get (dark);
    screen->setBezelColour (palette.bezel);
    menuKey.setDark (dark);
    loadKey.setDark (dark);
    renderHousing();
    repaint();
}

void ScopeEditor::changeListenerCallback (ChangeBroadcaster*)
{
    updateTheme();
}

void ScopeEditor::languageChanged()
{
    for (auto* lk : ledKeys)
        lk->setText (upper (pb::tr (lk->getProperties()["textKey"].toString())));
    renderHousing();
    repaint();
}

//==============================================================================================================
void ScopeEditor::renderHousing()
{
    if (getWidth() <= 0)
        return;
    const float scale = 2.0f;   // doppelt aufgelöst: scharf auf HiDPI und im Editor-Bild (1,5x)
    housing = Image (Image::ARGB, getWidth() * 2, getHeight() * 2, true);
    Graphics g (housing);
    g.addTransform (AffineTransform::scale (k * scale));
    const auto& P = palette;
    const R all (0, 0, (float) designW, (float) designH);

    // Gehäuse: Verlauf, leichte Körnung, Abnutzung an den Kanten
    g.setGradientFill (ColourGradient (P.bodyTop, 0, 0, P.bodyBottom, 0, (float) designH, false));
    g.fillRoundedRectangle (all, 14.0f);
    {
        Random rng (7);
        for (int i = 0; i < 2600; ++i)
        {
            const float x = rng.nextFloat() * designW, y = rng.nextFloat() * designH;
            g.setColour ((rng.nextBool() ? Colours::white : Colours::black).withAlpha (0.025f + rng.nextFloat() * 0.03f));
            g.fillRect (x, y, 1.2f, 1.2f);
        }
        // Kratzer
        for (int i = 0; i < 26; ++i)
        {
            const float x = rng.nextFloat() * designW, y = rng.nextFloat() * designH;
            const float a = rng.nextFloat() * MathConstants<float>::pi, len = 6.0f + rng.nextFloat() * 26.0f;
            g.setColour ((P.dark ? Colours::white : Colours::black).withAlpha (0.035f + rng.nextFloat() * 0.04f));
            g.drawLine (x, y, x + std::cos (a) * len, y + std::sin (a) * len, 0.6f);
        }
        // abgegriffene Kanten
        g.setColour ((P.dark ? Colours::white : Colours::black).withAlpha (0.07f));
        g.drawRoundedRectangle (all.reduced (1.5f), 13.0f, 3.0f);
    }
    g.setColour (Colours::white.withAlpha (P.dark ? 0.10f : 0.35f));
    g.drawLine (16, 1.5f, designW - 16, 1.5f, 1.2f);
    g.setColour (Colours::black.withAlpha (0.35f));
    g.drawRoundedRectangle (all.reduced (0.5f), 14.0f, 1.0f);

    // Schrauben
    for (auto pt : { Point<float> (12, 12), Point<float> (designW - 12, 12), Point<float> (12, designH - 12), Point<float> (designW - 12, designH - 12) })
    {
        const auto s = R (12, 12).withCentre (pt);
        g.setGradientFill (ColourGradient (P.screw.brighter (0.4f), s.getX(), s.getY(), P.screw.darker (0.6f), s.getRight(), s.getBottom(), false));
        g.fillEllipse (s);
        g.setColour (Colours::black.withAlpha (0.55f));
        g.drawEllipse (s, 0.8f);
        g.drawLine (Line<float> (pt.translated (-4, 2), pt.translated (4, -2)), 1.4f);
    }

    // Kopfzeile: Marke, Modell, Lüftungsschlitze
    g.setColour (P.ink);
    g.setFont (printFont (11.0f));
    g.drawText ("FADERHAUS", R (30, 14, 120, 14), Justification::centredLeft, false);
    g.setFont (printFont (19.0f));
    g.drawText ("FH OSCILLOSCOPE", R (30, 28, 300, 22), Justification::centredLeft, false);
    g.setColour (P.inkSoft);
    g.setFont (printFont (9.5f, false));
    g.drawText (upper (pb::tr ("cap.subtitle")), R (220, 32, 300, 16), Justification::centredLeft, false);
    g.drawText ("POWER", R (490, 21, 70, 16), Justification::centredRight, false);
    for (int i = 0; i < 3; ++i)   // Lüftungsschlitze links neben der Preset-Leiste
    {
        const R slot (642.0f + (float) i * 18.0f, 20.0f, 9.0f, 20.0f);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (slot, 4.0f);
        g.setColour (Colours::white.withAlpha (P.dark ? 0.06f : 0.25f));
        g.drawLine (slot.getX() + 1, slot.getBottom() + 0.5f, slot.getRight() - 1, slot.getBottom() + 0.5f, 0.8f);
    }

    // Einfassung der Röhre: Metallrahmen, Gummi, Lippe
    {
        const auto frame = bezelArea.expanded (6.0f);
        g.setGradientFill (ColourGradient (P.bezelEdge.brighter (0.5f), frame.getX(), frame.getY(), P.bezelEdge.darker (0.6f), frame.getRight(), frame.getBottom(), false));
        g.fillRoundedRectangle (frame, 26.0f);
        g.setGradientFill (ColourGradient (P.bezel.brighter (0.25f), bezelArea.getX(), bezelArea.getY(), P.bezel, bezelArea.getX(), bezelArea.getBottom(), false));
        g.fillRoundedRectangle (bezelArea, 22.0f);
        // Innenschatten zur Röhre
        for (int i = 0; i < 8; ++i)
        {
            g.setColour (Colours::black.withAlpha (0.10f));
            g.drawRoundedRectangle (screenArea.expanded (2.0f + (float) i), 22.0f + (float) i, 1.6f);
        }
        g.setColour (Colours::white.withAlpha (0.07f));
        g.drawRoundedRectangle (bezelArea.reduced (1.5f), 21.0f, 1.2f);
        // Beschriftung auf der Einfassung
        g.setColour (Colours::white.withAlpha (0.35f));
        g.setFont (printFont (8.5f, false));
        g.drawText ("8 x 10 DIV" + String (processor.getLinkSlot() >= 0 ? "  /  LINK " + String (processor.getLinkSlot() + 1) : String()), R (bezelArea.getRight() - 220, bezelArea.getBottom() - 19, 200, 12), Justification::centredRight, false);
        g.drawText (pb::tr ("cap.crt"), R (bezelArea.getX() + 22, bezelArea.getBottom() - 19, 200, 12), Justification::centredLeft, false);
    }

    // Anzeige-Streifen (Vakuum-Fluoreszenz) - Rahmen; Text kommt in paintOverChildren
    g.setColour (Colours::black.withAlpha (0.4f));
    g.fillRoundedRectangle (readoutArea.expanded (3.0f).translated (0, 1), 6.0f);
    g.setColour (Colour (0xff0a0d0c));
    g.fillRoundedRectangle (readoutArea, 5.0f);
    g.setColour (Colours::white.withAlpha (0.06f));
    g.fillRoundedRectangle (readoutArea.withHeight (readoutArea.getHeight() * 0.45f).reduced (3.0f, 2.0f), 3.0f);

    // Abschnitte rechts: Rahmen mit Titel im inversen Feld
    auto section = [&] (R area, const String& titleKey)
    {
        g.setColour (P.ink.withAlpha (0.55f));
        g.drawRoundedRectangle (area.reduced (0.5f), 8.0f, 1.2f);
        const String title = upper (pb::tr (titleKey));
        g.setFont (printFont (10.0f));
        const float tw = GlyphArrangement::getStringWidth (g.getCurrentFont(), title) + 18.0f;
        const R tab (area.getX() + 14.0f, area.getY() - 7.0f, tw, 14.0f);
        g.setColour (P.ink);
        g.fillRoundedRectangle (tab, 3.0f);
        g.setColour (P.face);
        g.drawText (title, tab, Justification::centred, false);
    };
    section (sectionA, "sec.vertical");
    section (sectionB, "sec.horizontal");
    section (sectionC, "sec.generator");

    // Bedruckung um die Knöpfe
    for (int i = 0; i < knobs.size(); ++i)
    {
        const auto& spec = knobSpecs[(size_t) i];
        const auto c = spec.area.getCentre();
        const float r = spec.area.getWidth() * 0.5f;
        auto* param = processor.params.getParameter (spec.id);

        // Beschriftung unter dem Knopf
        g.setColour (P.ink);
        g.setFont (printFont (spec.style == ScopeKnob::Style::skirt ? 10.0f : 9.0f));
        g.drawFittedText (upper (pb::tr (spec.captionKey)), R (c.x - 52, spec.area.getBottom() + (spec.style == ScopeKnob::Style::skirt ? 12.0f : 7.0f), 104, 12).toNearestInt(),
                          Justification::centred, 1, 0.8f);

        g.setColour (P.ink.withAlpha (0.85f));
        if (spec.style == ScopeKnob::Style::chicken)
        {
            auto* choice = dynamic_cast<AudioParameterChoice*> (param);
            const int n = choice != nullptr ? choice->choices.size() : 2;
            for (int j = 0; j < n; ++j)
            {
                const float a = ScopeKnob::angleFor (n > 1 ? (float) j / (float) (n - 1) : 0.0f);
                g.drawLine (Line<float> (c.getPointOnCircumference (r + 2.0f, a), c.getPointOnCircumference (r + 6.0f, a)), 1.2f);
                String text;
                if ((size_t) j < spec.scaleTexts.size())
                    text = spec.scaleTexts[(size_t) j];
                else if (choice != nullptr && (n <= 6 || j == 0 || j == n - 1))
                    text = upper (pb::tr (choice->choices[j]));
                if (text.isNotEmpty())
                {
                    g.setFont (printFont (8.0f, false));
                    const auto at = c.getPointOnCircumference (r + 15.0f, a);
                    g.drawText (text, R (64, 11).withCentre (at), Justification::centred, false);
                }
            }
        }
        else if (! spec.scaleValues.empty() && param != nullptr)
        {
            g.setFont (printFont (8.0f, false));
            for (size_t j = 0; j < spec.scaleValues.size(); ++j)
            {
                const float a = ScopeKnob::angleFor (param->convertTo0to1 (spec.scaleValues[j]));
                g.drawLine (Line<float> (c.getPointOnCircumference (r + 1.0f, a), c.getPointOnCircumference (r + 5.0f, a)), 1.2f);
                g.drawText (spec.scaleTexts[j], R (34, 10).withCentre (c.getPointOnCircumference (r + 13.0f, a)), Justification::centred, false);
            }
        }
        else
        {
            for (int j = 0; j <= 10; ++j)
            {
                const float a = ScopeKnob::angleFor ((float) j / 10.0f);
                g.fillEllipse (R (j % 5 == 0 ? 2.6f : 1.8f, j % 5 == 0 ? 2.6f : 1.8f).withCentre (c.getPointOnCircumference (r + 5.0f, a)));
            }
        }
    }

    // Bedruckung an den Kippschaltern
    for (auto& spec : leverSpecs)
    {
        const auto a = spec.area;
        g.setColour (P.ink);
        g.setFont (printFont (9.0f));
        g.drawFittedText (upper (pb::tr (spec.captionKey)), R (a.getCentreX() - 27, a.getBottom() + 12, 54, 12).toNearestInt(), Justification::centred, 1, 0.7f);
        g.setFont (printFont (8.0f, false));
        g.setColour (P.ink.withAlpha (0.85f));
        auto word = [] (const String& key) { return key.startsWith ("cap.") ? upper (pb::tr (key)) : key; };
        g.drawFittedText (word (spec.upKey), R (a.getCentreX() - 26, a.getY() - 11, 52, 10).toNearestInt(), Justification::centred, 1, 0.7f);
        g.drawFittedText (word (spec.downKey), R (a.getCentreX() - 26, a.getBottom() + 1, 52, 10).toNearestInt(), Justification::centred, 1, 0.7f);
    }

    // Lampen-Beschriftung, Text-Band, eigene Form
    g.setColour (P.ink);
    g.setFont (printFont (8.5f));
    g.drawText ("TRIG'D", R (969, 387, 60, 11), Justification::centred, false);
    g.drawText (upper (pb::tr ("cap.intensity")), R (30, 634, 112, 12), Justification::centredLeft, false);
    g.drawText (upper (pb::tr ("cap.textTape")), R (672, 580, 84, 11), Justification::centred, false);
    g.setFont (printFont (8.0f, false));
    g.setColour (P.inkSoft);
    const auto customName = processor.getCustomShapeName();
    g.drawText (customName.isNotEmpty() ? upper (customName) : upper (pb::tr ("cap.loadHint")), R (700, 634, 110, 18), Justification::centredLeft, true);

    // Prägeband für den Text (schwarzes Band mit gezackten Enden)
    {
        const R tape (672, 592, 84, 26);
        Path p;
        p.startNewSubPath (tape.getX(), tape.getY());
        p.lineTo (tape.getRight(), tape.getY());
        for (int i = 0; i < 4; ++i)
            p.lineTo (tape.getRight() - ((i % 2 == 0) ? 3.0f : 0.0f), tape.getY() + tape.getHeight() * (float) (i + 1) / 4.0f);
        p.lineTo (tape.getX(), tape.getBottom());
        for (int i = 0; i < 4; ++i)
            p.lineTo (tape.getX() + ((i % 2 == 0) ? 3.0f : 0.0f), tape.getBottom() - tape.getHeight() * (float) (i + 1) / 4.0f);
        p.closeSubPath();
        g.setColour (Colours::black.withAlpha (0.3f));
        g.fillPath (p, AffineTransform::translation (0.8f, 1.2f));
        g.setColour (P.tape);
        g.fillPath (p);
        g.setColour (Colours::white.withAlpha (0.08f));
        g.strokePath (p, PathStrokeType (0.8f));
    }

}

void ScopeEditor::paint (Graphics& g)
{
    if (housing.isValid())
        g.drawImage (housing, getLocalBounds().toFloat());
    else
        g.fillAll (palette.bodyBottom);
}

void ScopeEditor::paintOverChildren (Graphics& g)
{
    // Anzeige-Streifen: Text in Bernstein (VFD)
    const auto area = toScreen (readoutArea.reduced (12.0f, 0.0f)).toFloat();
    const Font mono (FontOptions (Font::getDefaultMonospacedFontName(), 13.5f * k, Font::bold));
    g.setFont (mono);
    const auto amber = Colour (0xffffb54a);
    const auto left = readoutLeft();
    const auto right = message.isNotEmpty() && Time::getMillisecondCounterHiRes() < messageUntil ? message : readoutRight();
    for (int pass = 0; pass < 2; ++pass)
    {
        g.setColour (pass == 0 ? amber.withAlpha (0.25f) : amber);
        const auto a = pass == 0 ? area.translated (0, 0.5f * k) : area;
        g.drawText (left, a, Justification::centredLeft, true);
        g.drawText (right, a, Justification::centredRight, true);
    }
}

String ScopeEditor::readoutLeft() const
{
    auto text = [this] (const String& id) { return processor.params.getParameter (id)->getCurrentValueAsText(); };
    const int mode = (int) processor.params.getRawParameterValue ("mode")->load();
    // Auto-Verstärkung/-Zeit: die wirksamen Werte zeigen (mit "A" davor)
    const float autoV = processor.getAutoVoltsPerDiv(), autoMs = processor.getAutoMsPerDiv();
    const String volts = autoV > 0.0f ? "A " + String (autoV, autoV < 0.1f ? 3 : 2) + " V/div" : text ("voltsY");
    String s;
    if (mode == 1)
    {
        s << "CH1+2 " << volts << "  ";
        if (processor.params.getRawParameterValue ("tbSync")->load() > 0.5f)
            s << upper (text ("tbBeats"));
        else if (autoMs > 0.0f)
        {
            s << "A " << String (autoMs, autoMs < 1.0f ? 3 : 2) << " ms/div";
            if (const float hz = processor.getDetectedHz(); hz > 0.0f)
                s << "  " << String (roundToInt (hz)) << " Hz";
        }
        else
            s << text ("timebase");
        s << "  " << upper (text ("trigMode")) << " " << (processor.params.getRawParameterValue ("trigSlope")->load() > 0.5f ? "-" : "+")
          << text ("trigLevel");
    }
    else
    {
        if (autoV > 0.0f)
            s << volts << "  ";
        else
            s << (mode == 2 ? "S " : "X ") << text ("voltsX") << "  " << (mode == 2 ? "M " : "Y ") << text ("voltsY") << "  ";
        s << upper (text ("mode"));
    }
    if (processor.params.getRawParameterValue ("genOn")->load() > 0.5f)
        s << "  GEN";
    return s;
}

String ScopeEditor::readoutRight()
{
    // Knopf unter der Maus oder in Bewegung: Name und Wert
    const double now = Time::getMillisecondCounterHiRes();
    for (int i = 0; i < knobs.size(); ++i)
        if (knobs[i]->isMouseOverOrDragging())
        {
            lastHover = knobSpecs[(size_t) i].id;
            hoverUntil = now + 1500.0;
        }
    for (int i = 0; i < levers.size(); ++i)
        if (levers[i]->isMouseOver())
        {
            lastHover = leverSpecs[(size_t) i].id;
            hoverUntil = now + 1500.0;
        }
    if (intensitySlider.isMouseOverOrDragging())
    {
        lastHover = "intensity";
        hoverUntil = now + 1500.0;
    }
    if (lastHover.isEmpty() || now > hoverUntil)
        return {};
    auto* p = processor.params.getParameter (lastHover);
    if (p == nullptr)
        return {};
    return upper (p->getName (40)) + " " + p->getCurrentValueAsText();
}

void ScopeEditor::timerCallback()
{
    const int trig = processor.getTriggerCount();
    const double now = Time::getMillisecondCounterHiRes();
    if (trig != lastTriggerCount)
    {
        lastTriggerCount = trig;
        trigLitUntil = now + 120.0;
    }
    trigLamp.setLit (now < trigLitUntil ? 1.0f : 0.0f);
    genLamp.setLit (processor.params.getRawParameterValue ("genOn")->load() > 0.5f ? 1.0f : 0.0f);
    float t[3], gcol[3];
    scope::phosphorColours ((int) processor.params.getRawParameterValue ("phosphor")->load(), t, gcol);
    const auto phosphor = Colour::fromFloatRGBA (gcol[0], gcol[1], gcol[2], 1.0f);
    powerLamp.setColour (phosphor);
    intensitySlider.setLook (dark, phosphor.withMultipliedBrightness (0.9f));
    for (auto* lk : ledKeys)
        lk->setLook (dark, phosphor);
    // Auto-Verstärkung ersetzt die Volt/Div-Knöpfe: dann gedimmt, damit klar ist, was gilt
    const bool autoGain = processor.params.getRawParameterValue ("autoGain")->load() > 0.5f;
    const bool autoTime = processor.params.getRawParameterValue ("autoTime")->load() > 0.5f;
    for (int i = 0; i < knobs.size(); ++i)
    {
        const auto& id = knobSpecs[(size_t) i].id;
        const float a = ((id == "voltsX" || id == "voltsY") && autoGain) || (id == "timebase" && autoTime) ? 0.45f : 1.0f;
        if (knobs[i]->getAlpha() != a)
            knobs[i]->setAlpha (a);
    }
    repaint (toScreen (readoutArea));
}

//==============================================================================================================
void ScopeEditor::showMenu()
{
    PopupMenu menu;
    PopupMenu lang;
    lang.addItem ("English", true, pb::i18n::current() == pb::Language::english, [] { pb::i18n::setLanguage (pb::Language::english); });
    lang.addItem ("Deutsch", true, pb::i18n::current() == pb::Language::german, [] { pb::i18n::setLanguage (pb::Language::german); });
    menu.addSubMenu (pb::tr ("kit.settings.language"), lang);
    PopupMenu look;
    const auto mode = ds::Theme::get().getMode();
    look.addItem (pb::tr ("menu.system"), true, mode == ds::ThemeMode::system, [] { ds::Theme::get().setMode (ds::ThemeMode::system); });
    look.addItem (pb::tr ("menu.light"), true, mode == ds::ThemeMode::light, [] { ds::Theme::get().setMode (ds::ThemeMode::light); });
    look.addItem (pb::tr ("menu.dark"), true, mode == ds::ThemeMode::dark, [] { ds::Theme::get().setMode (ds::ThemeMode::dark); });
    menu.addSubMenu (pb::tr ("menu.housing"), look);
    menu.addSeparator();
    menu.addItem (pb::tr ("menu.reset"), [this]
    {
        for (auto* p : processor.getParameters())
            if (p != processor.getBypassParameter())
                p->setValueNotifyingHost (p->getDefaultValue());
    });
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&menuKey));
}

void ScopeEditor::loadShape()
{
    chooser = std::make_unique<FileChooser> (pb::tr ("gen.loadTitle"), File(), "*.svg;*.obj");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (file == File())
            return;
        const auto error = processor.loadCustomShape (file);
        message = error.isNotEmpty() ? pb::tr (error) : pb::tr ("gen.loaded", file.getFileName());
        messageUntil = Time::getMillisecondCounterHiRes() + 4000.0;
        renderHousing();
        repaint();
    });
}

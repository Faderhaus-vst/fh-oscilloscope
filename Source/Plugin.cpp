#include "ScopeProcessor.h"
#include "ScopeEditor.h"

using namespace juce;

namespace
{
    const double beatChoices[] { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0 };
    constexpr const char* textKey = "genText";
    constexpr const char* customKey = "customShape";
    constexpr const char* customNameKey = "customName";
}

ScopeProcessor::ScopeProcessor() : pb::Processor (createLayout())
{
    beamScratch.resize (4096);
    link.open();
    rebuildShape();
    startTimerHz (8);
}

ScopeProcessor::~ScopeProcessor()
{
    stopTimer();
    link.close();
}

pb::Layout ScopeProcessor::createLayout()
{
    pb::Layout layout;
    // Bildröhre
    layout.add (pb::choiceParam ("mode", "param.mode", { "choice.xy", "choice.yt", "choice.ms" }, 1));   // Y-T: man sieht sofort, was passiert
    layout.add (pb::percentParam ("intensity", "param.intensity", 0.5f));
    layout.add (pb::percentParam ("focus", "param.focus", 0.9f));
    layout.add (pb::msParam ("persist", "param.persist", 2.0f, 4000.0f, 15.0f));
    layout.add (pb::percentParam ("graticule", "param.graticule", 0.45f));
    layout.add (pb::choiceParam ("phosphor", "param.phosphor", { "choice.p1", "choice.p31", "choice.p7", "choice.p3", "choice.p11" }, 0));
    layout.add (pb::boolParam ("smooth", "param.smooth", true));
    layout.add (pb::percentParam ("glow", "param.glow", 0.4f));
    // Lesbarkeit
    layout.add (pb::boolParam ("autoGain", "param.autoGain", true));
    layout.add (pb::boolParam ("autoTime", "param.autoTime", true));
    layout.add (pb::boolParam ("trigFilter", "param.trigFilter", true));
    layout.add (pb::percentParam ("detail", "param.detail", 1.0f));
    // Kanäle
    layout.add (pb::floatParam ("posX", "param.posX", -5.0f, 5.0f, 0.0f, "unit.div", 0.0f, 2));
    layout.add (pb::floatParam ("posY", "param.posY", -4.0f, 4.0f, 0.0f, "unit.div", 0.0f, 2));
    layout.add (pb::floatParam ("voltsX", "param.voltsX", 0.01f, 2.0f, 0.25f, "unit.vdiv", 0.2f, 3));
    layout.add (pb::floatParam ("voltsY", "param.voltsY", 0.01f, 2.0f, 0.25f, "unit.vdiv", 0.2f, 3));
    // Zeitablenkung und Trigger
    layout.add (pb::floatParam ("timebase", "param.timebase", 0.01f, 200.0f, 2.0f, "unit.msdiv", 2.0f, 2));
    layout.add (pb::boolParam ("tbSync", "param.tbSync", false));
    layout.add (pb::choiceParam ("tbBeats", "param.tbBeats",
                                 { "beats.16th", "beats.8th", "beats.1", "beats.2", "beats.4", "beats.8", "beats.16",
                                   "beats.32", "beats.64" }, 4));
    layout.add (pb::floatParam ("trigLevel", "param.trigLevel", -1.0f, 1.0f, 0.0f, "unit.v", 0.0f, 2));
    layout.add (pb::choiceParam ("trigSlope", "param.trigSlope", { "choice.rising", "choice.falling" }, 0));
    layout.add (pb::choiceParam ("trigMode", "param.trigMode", { "choice.auto", "choice.normal" }, 0));
    // Generator
    layout.add (pb::boolParam ("genOn", "param.genOn", false));
    layout.add (pb::choiceParam ("shape", "param.shape",
                                 { "shape.cube", "shape.pyramid", "shape.sphere", "shape.car", "shape.text", "shape.custom" }, 0));
    layout.add (pb::floatParam ("spinX", "param.spinX", -2.0f, 2.0f, 0.0f, {}, 0.0f, 2));
    layout.add (pb::floatParam ("spinY", "param.spinY", -2.0f, 2.0f, 0.15f, {}, 0.0f, 2));
    layout.add (pb::floatParam ("genScale", "param.genScale", 10.0f, 150.0f, 100.0f, "%", 0.0f, 0));
    layout.add (pb::hzParam ("drawRate", "param.drawRate", 20.0f, 1000.0f, 80.0f));
    layout.add (pb::boolParam ("genSync", "param.genSync", false));
    layout.add (pb::dbParam ("genLevel", "param.genLevel", -36.0f, 0.0f, -4.0f));
    layout.add (pb::choiceParam ("genMix", "param.genMix", { "choice.replace", "choice.mix" }, 0));
    layout.add (pb::boolParam ("dcFilter", "param.dcFilter", true));
    // seit 0.2: Figur folgt dem Klang (genLevel/genMix/dcFilter bleiben nur für alte Zustände, ohne Wirkung)
    layout.add (pb::percentParam ("react", "param.react", 0.6f));
    return layout;
}

StringArray ScopeProcessor::getEditorParameters() const
{
    return { "mode", "intensity", "focus", "persist", "graticule" };
}

// Werks-Presets: Werte in Anzeige-Einheiten (Prozent 0..100, ms, Auswahl als Index, Schalter 0/1), nur Abweichungen
// vom Standard. Phosphor: 0 P1, 1 P31, 2 P7, 3 P3, 4 P11. Betrieb: 0 X-Y, 1 Y-T, 2 M/S. Form: 0 Würfel, 1 Pyramide,
// 2 Kugel, 3 Auto.
std::vector<pb::Preset> ScopeProcessor::getFactoryPresets() const
{
    return {
        // Oszilloskop: Signal lesen
        { "cat.scope", "preset.classicGreen", { { "phosphor", 0.0f }, { "glow", 25.0f }, { "persist", 10.0f }, { "focus", 100.0f },
                                                { "intensity", 45.0f }, { "graticule", 55.0f } } },
        { "cat.scope", "preset.amberVintage", { { "phosphor", 3.0f }, { "glow", 45.0f }, { "persist", 60.0f }, { "focus", 80.0f },
                                                { "intensity", 55.0f }, { "graticule", 70.0f } } },
        { "cat.scope", "preset.minimalLine",  { { "phosphor", 1.0f }, { "glow", 0.0f }, { "persist", 5.0f }, { "focus", 100.0f },
                                                { "intensity", 40.0f }, { "graticule", 15.0f }, { "detail", 70.0f } } },
        // X-Y: Bilder aus dem Stereosignal
        { "cat.xy", "preset.blueHarsh",       { { "mode", 0.0f }, { "phosphor", 4.0f }, { "glow", 50.0f }, { "persist", 30.0f },
                                                { "intensity", 45.0f }, { "focus", 100.0f }, { "graticule", 0.0f } } },
        { "cat.xy", "preset.lissajous",       { { "mode", 0.0f }, { "phosphor", 1.0f }, { "glow", 35.0f }, { "persist", 40.0f },
                                                { "graticule", 30.0f } } },
        { "cat.xy", "preset.wideStereo",      { { "mode", 2.0f }, { "phosphor", 2.0f }, { "glow", 40.0f }, { "persist", 50.0f },
                                                { "graticule", 25.0f }, { "detail", 70.0f } } },
        // Figuren: vom Klang bewegt
        { "cat.figure", "preset.cubePulse",   { { "mode", 0.0f }, { "genOn", 1.0f }, { "shape", 0.0f }, { "react", 70.0f },
                                                { "spinY", 0.3f }, { "spinX", 0.05f }, { "glow", 45.0f }, { "persist", 20.0f } } },
        { "cat.figure", "preset.kickPunch",   { { "mode", 0.0f }, { "genOn", 1.0f }, { "shape", 1.0f }, { "react", 100.0f },
                                                { "spinY", 0.5f }, { "phosphor", 1.0f }, { "glow", 50.0f }, { "persist", 12.0f } } },
        { "cat.figure", "preset.bassBloom",   { { "mode", 0.0f }, { "genOn", 1.0f }, { "shape", 2.0f }, { "react", 85.0f },
                                                { "spinY", 0.15f }, { "phosphor", 4.0f }, { "glow", 55.0f }, { "persist", 35.0f },
                                                { "graticule", 0.0f } } },
        { "cat.figure", "preset.nightDrive",  { { "mode", 0.0f }, { "genOn", 1.0f }, { "shape", 3.0f }, { "react", 60.0f },
                                                { "spinY", 0.25f }, { "phosphor", 2.0f }, { "glow", 45.0f }, { "persist", 25.0f } } },
    };
}

AudioProcessorEditor* ScopeProcessor::createEditor()
{
    return new ScopeEditor (*this);
}

void ScopeProcessor::prepareDsp (double sr, int maxBlockSize, int numChannels)
{
    dsp.prepare (sr, jmax (maxBlockSize, 512), numChannels);
    beamSampleRate.store (sr);
}

void ScopeProcessor::resetDsp()
{
    dsp.reset();
}

OscilloscopeDsp::Settings ScopeProcessor::readSettings (const scope::Transport&) const
{
    OscilloscopeDsp::Settings s;
    s.beam = currentBeamSettings();
    s.generatorOn = param ("genOn") > 0.5f;
    s.generator.scale = param ("genScale") * 0.01f;
    s.generator.spinX = param ("spinX");
    s.generator.spinY = param ("spinY");
    s.generator.sync = param ("genSync") > 0.5f;
    s.generator.drawRate = param ("drawRate");
    s.generator.level = 0.8f;                     // Figur füllt 80 % (nur Bild, kein Ton)
    s.react = param ("react");
    return s;
}

scope::BeamSettings ScopeProcessor::currentBeamSettings() const
{
    scope::BeamSettings b;
    b.mode = (scope::Mode) jlimit (0, 2, (int) param ("mode"));
    b.voltsX = param ("voltsX");
    b.voltsY = param ("voltsY");
    b.posX = param ("posX");
    b.posY = param ("posY");
    b.timebaseMs = param ("timebase");
    b.sync = param ("tbSync") > 0.5f;
    b.syncBeats = beatChoices[jlimit (0, 8, (int) param ("tbBeats"))];
    b.trigLevel = param ("trigLevel");
    b.trigFalling = (int) param ("trigSlope") == 1;
    b.trigAuto = (int) param ("trigMode") == 0;
    b.autoGain = param ("autoGain") > 0.5f;
    b.autoTime = param ("autoTime") > 0.5f;
    b.trigFilter = param ("trigFilter") > 0.5f;
    b.detail = param ("detail");
    return b;
}

scope::Look ScopeProcessor::currentLook() const
{
    scope::Look l;
    l.mode = (int) param ("mode");
    l.phosphor = (int) param ("phosphor");
    l.intensity = param ("intensity");
    l.focus = param ("focus");
    l.persistence = param ("persist") * 0.001f;
    l.graticule = param ("graticule");
    l.smooth = param ("smooth") > 0.5f;
    l.glow = param ("glow");
    l.generatorOn = param ("genOn") > 0.5f;
    return l;
}

void ScopeProcessor::processDsp (AudioBuffer<float>& buffer)
{
    // Audio bleibt unverändert (bitgenau). Der Strahl wird nach dem Rahmen (Bypass) aus dem Ausgang berechnet.
    ignoreUnused (buffer);
}

void ScopeProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    scope::Transport t;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm())
                t.bpm = *bpm;
            if (auto ppq = pos->getPpqPosition())
            {
                t.ppq = *ppq;
                t.hasPosition = true;
            }
            t.playing = pos->getIsPlaying();
        }
    transport = t;

    pb::Processor::processBlock (buffer, midi);

    // Strahl aus dem Ausgang
    const int numSamples = buffer.getNumSamples();
    const int numChannels = jmin (2, buffer.getNumChannels(), jmax (1, getTotalNumOutputChannels()));
    if (numSamples == 0 || numChannels == 0)
        return;
    const auto settings = readSettings (t);
    const double sr = getProcessingSampleRate();
    for (int start = 0; start < numSamples; start += (int) beamScratch.size())
    {
        const int n = jmin ((int) beamScratch.size(), numSamples - start);
        scope::Transport tt = t;
        tt.ppq = t.ppq + start * (t.bpm > 1.0 ? t.bpm : 120.0) / 60.0 / sr;
        // Signal oder Figur (die der Klang bewegt) -> Strahl; der Block wird nur gelesen
        const AudioBuffer<float> view (buffer.getArrayOfWritePointers(), numChannels, start, n);
        dsp.process (view, settings, tt, beamScratch.data());
        if (dsp.beamBuilder().lastTriggered())
            triggerCount.fetch_add (1, std::memory_order_relaxed);
        ring.write (beamScratch.data(), n);
        link.write (beamScratch.data(), n);
    }
    link.setParams (scope::makeDisplayParams (currentLook(), sr));
    link.heartbeat();
}

//--- Formen ---------------------------------------------------------------------------------------------------
String ScopeProcessor::getGeneratorText() const
{
    return params.state.getProperty (textKey, "FADERHAUS").toString();
}

void ScopeProcessor::setGeneratorText (const String& text)
{
    params.state.setProperty (textKey, text.substring (0, 24), nullptr);
    rebuildShape();
}

String ScopeProcessor::loadCustomShape (const File& file)
{
    String error;
    auto w = scope::shapes::load (file, error);
    if (error.isNotEmpty())
        return error;
    params.state.setProperty (customKey, w.toText(), nullptr);
    params.state.setProperty (customNameKey, file.getFileNameWithoutExtension(), nullptr);
    setParam ("shape", (float) scope::ShapeKind::custom);
    rebuildShape();
    return {};
}

String ScopeProcessor::getCustomShapeName() const
{
    return params.state.getProperty (customNameKey, {}).toString();
}

void ScopeProcessor::rebuildShape()
{
    const int kind = jlimit (0, 5, (int) param ("shape"));
    const auto text = getGeneratorText();
    const auto custom = params.state.getProperty (customKey, {}).toString();
    if (kind == builtShape && text == builtText && custom == builtCustom)
        return;
    builtShape = kind;
    builtText = text;
    builtCustom = custom;

    scope::Wireframe w;
    switch ((scope::ShapeKind) kind)
    {
        case scope::ShapeKind::cube:    w = scope::shapes::cube(); break;
        case scope::ShapeKind::pyramid: w = scope::shapes::pyramid(); break;
        case scope::ShapeKind::sphere:  w = scope::shapes::sphere(); break;
        case scope::ShapeKind::car:     w = scope::shapes::car(); break;
        case scope::ShapeKind::text:    w = scope::shapes::text (text); break;
        case scope::ShapeKind::custom:  w = scope::Wireframe::fromText (custom); break;
    }
    dsp.generator().setShape (w);
}

void ScopeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    pb::Processor::setStateInformation (data, sizeInBytes);
    builtShape = -1;
    rebuildShape();
}

void ScopeProcessor::updateTrackProperties (const TrackProperties& props)
{
    const ScopedLock sl (trackLock);
    trackName = props.name.value_or (String());
    trackColour = props.colourARGB.has_value() ? Colour (*props.colourARGB) : Colour();
    trackChanged = true;
}

void ScopeProcessor::setParam (const String& id, float plainValue)
{
    if (auto* p = params.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
}

void ScopeProcessor::timerCallback()
{
    link.heartbeat();
    if (! link.stillOwned())
        link.open();   // nach langer Pause von einer anderen Instanz übernommen: neuen Platz holen
    rebuildShape();
    dsp.generator().collectGarbage();

    bool changed = false;
    String name;
    Colour colour;
    {
        const ScopedLock sl (trackLock);
        changed = trackChanged;
        trackChanged = false;
        name = trackName;
        colour = trackColour;
    }
    if (changed || ! link.isOpen())
    {
        const auto shown = name.isNotEmpty() ? name : String (JucePlugin_Name);
        link.setIdentity (shown.toRawUTF8(), colour.isTransparent() ? 0xff3dff8au : colour.getARGB());
    }
}

//--- Demo (Editor-Bilder, Tests) ------------------------------------------------------------------------------
void ScopeProcessor::runDemo (const String& which, double seconds)
{
    const double sr = getProcessingSampleRate();
    if (which == "xy")
    {
        setParam ("mode", 0.0f);
        setParam ("genOn", 1.0f);
        setParam ("shape", 0.0f);
        setParam ("spinY", 0.3f);
        setParam ("spinX", 0.0f);
        setParam ("genScale", 100.0f);
    }
    else if (which == "yt")
    {
        setParam ("mode", 1.0f);
        setParam ("genOn", 0.0f);
        setParam ("timebase", 1.0f);
        setParam ("voltsY", 0.3f);
    }
    else if (which == "gen")
    {
        setParam ("mode", 0.0f);
        setParam ("genOn", 1.0f);
        setParam ("shape", (float) scope::ShapeKind::car);
        setParam ("phosphor", 2.0f);
        setParam ("persist", 30.0f);
        setParam ("spinY", 0.3f);
        setParam ("genScale", 100.0f);
        setParam ("drawRate", 60.0f);
    }
    // Werks-Preset mit Testsignal: "preset:<n>:synth" (harter Synth, Stereo-Supersaw-Akkord) oder ":drums" (Drum-Loop)
    int signal = 0;   // 0 = wie oben, 1 = harter Synth, 2 = Drum-Loop
    if (which.startsWith ("preset:"))
    {
        auto parts = StringArray::fromTokens (which, ":", {});
        presets().loadFactory (parts[1].getIntValue());
        signal = parts[2] == "drums" ? 2 : 1;
    }
    rebuildShape();
    Random rng (3);
    // Formwechsel sofort übernehmen lassen: ein kurzer Block
    const int block = 512;
    AudioBuffer<float> buffer (2, block);
    MidiBuffer midi;
    const int total = (int) (seconds * sr);
    for (int done = 0; done < total; done += block)
    {
        for (int i = 0; i < block; ++i)
        {
            const double t = (done + i) / sr;
            float v = 0.0f, w = 0.0f;
            if (signal == 1)   // harter Synth: A2-E3-A3-C4, je 3 verstimmte Sägezähne, links/rechts gegenläufig verstimmt
            {
                const double notes[] { 110.0, 164.81, 220.0, 261.63 };
                double l = 0.0, r = 0.0;
                for (double f : notes)
                    for (double c : { -12.0, 0.0, 11.0 })
                        for (int h = 1; h <= 12; ++h)
                        {
                            const double a = ((h % 2) ? 1.0 : -1.0) / h;
                            l += a * std::sin (MathConstants<double>::twoPi * f * std::pow (2.0, c / 1200.0) * h * t + c * 0.3 * h);
                            r += a * std::sin (MathConstants<double>::twoPi * f * std::pow (2.0, -c / 1200.0) * h * t + c * 0.5 * h + 1.0);
                        }
                v = (float) (0.045 * l);
                w = (float) (0.045 * r);
            }
            else if (signal == 2)   // Drum-Loop 120 BPM: Kick auf 1/3, Snare auf 2/4, Achtel-Hi-Hats, kurzer Bass
            {
                const double beat = std::fmod (t, 0.5), bar = std::fmod (t, 1.0), eighth = std::fmod (t, 0.25);
                const double kick = bar < 0.5 ? std::exp (-beat * 14.0) * std::sin (MathConstants<double>::twoPi * (45.0 + 120.0 * std::exp (-beat * 30.0)) * beat) : 0.0;
                const double snareT = std::fmod (t + 0.5, 1.0);
                const double snare = std::exp (-snareT * 22.0) * ((rng.nextFloat() * 2.0 - 1.0) * 0.6 + 0.4 * std::sin (MathConstants<double>::twoPi * 190.0 * snareT));
                const double hat = std::exp (-eighth * 70.0) * (rng.nextFloat() * 2.0 - 1.0);
                const double bass = std::exp (-beat * 4.0) * 0.25 * std::sin (MathConstants<double>::twoPi * 55.0 * t);
                v = (float) (0.7 * kick + 0.5 * snare + 0.15 * hat + bass);
                w = (float) (0.7 * kick + 0.45 * snare - 0.12 * hat + bass);
            }
            else if (which == "yt")   // Klang mit Obertönen und leichter Hüllkurve
                v = w = (float) (0.55 * std::sin (MathConstants<double>::twoPi * 220.0 * t)
                                 + 0.22 * std::sin (MathConstants<double>::twoPi * 440.0 * t + 0.7)
                                 + 0.12 * std::sin (MathConstants<double>::twoPi * 660.0 * t + 1.9)
                                 + 0.06 * std::sin (MathConstants<double>::twoPi * 1320.0 * t));
            else   // Figur: kleine Musik (Kick 120 BPM, Bass, Akkord leicht breit), damit sie sich bewegt
            {
                const double beat = std::fmod (t, 0.5);
                const double kick = std::exp (-beat * 14.0) * std::sin (MathConstants<double>::twoPi * (45.0 + 120.0 * std::exp (-beat * 30.0)) * beat);
                const double bass = 0.3 * std::sin (MathConstants<double>::twoPi * 55.0 * t);
                const double chordL = 0.08 * (std::sin (MathConstants<double>::twoPi * 220.0 * t) + std::sin (MathConstants<double>::twoPi * 329.6 * t));
                const double chordR = 0.08 * (std::sin (MathConstants<double>::twoPi * 220.7 * t) + std::sin (MathConstants<double>::twoPi * 330.4 * t));
                v = (float) (0.6 * kick + bass + chordL);
                w = (float) (0.6 * kick + bass + chordR);
            }
            buffer.setSample (0, i, v);
            buffer.setSample (1, i, w);
        }
        processBlock (buffer, midi);
        dsp.generator().collectGarbage();
    }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ScopeProcessor(); }


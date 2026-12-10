// FH Oscilloscope: Prüfung am ganzen Plugin (gegen den Plugin-Code gelinkt).
//   - Audio läuft bitgenau durch den Processor (mit Bypass-Rahmen des Kits), Latenz 0
//   - Strahl erreicht Editor-Ring und Scope Link (Leser in einem "anderen Plugin")
//   - Zustand: Text der Text-Form und Parameter überleben Speichern/Laden
#include <juce_audio_processors/juce_audio_processors.h>
#include "ScopeProcessor.h"
#include <cstdio>

#ifdef _WIN32
extern "C" __declspec (dllimport) int __stdcall SetConsoleOutputCP (unsigned int);
#endif

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
    int failures = 0;
    bool check (bool ok, const juce::String& what)
    {
        std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what.toRawUTF8());
        failures += ok ? 0 : 1;
        return ok;
    }
}

int main()
{
   #ifdef _WIN32
    SetConsoleOutputCP (65001);
   #endif
    std::printf ("FH Oscilloscope - Plugin-Test\n\n");
    juce::ScopedJuceInitialiser_GUI gui;

    constexpr double sr = 48000.0;
    constexpr int block = 512;
    std::unique_ptr<juce::AudioProcessor> plugin (createPluginFilter());
    auto& sp = dynamic_cast<ScopeProcessor&> (*plugin);
    plugin->setPlayConfigDetails (2, 2, sr, block);
    plugin->prepareToPlay (sr, block);

    check (plugin->getLatencySamples() == 0, "Latenz 0");

    //--- Durchlauf bitgenau --------------------------------------------------------------------------------
    {
        juce::Random rng (3);
        juce::AudioBuffer<float> input (2, (int) sr);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < input.getNumSamples(); ++i)
                input.setSample (ch, i, rng.nextFloat() * 2.0f - 1.0f);
        input.setSample (0, 100, 1.0e-39f);
        input.setSample (1, 200, 4.0f);
        auto output = input;
        juce::MidiBuffer midi;
        const uint64_t before = sp.beamRing().position();
        for (int start = 0; start < output.getNumSamples(); start += block)
        {
            juce::AudioBuffer<float> view (output.getArrayOfWritePointers(), 2, start, juce::jmin (block, output.getNumSamples() - start));
            plugin->processBlock (view, midi);
        }
        bool exact = true;
        for (int ch = 0; ch < 2; ++ch)
            exact = exact && std::memcmp (input.getReadPointer (ch), output.getReadPointer (ch), sizeof (float) * (size_t) input.getNumSamples()) == 0;
        check (exact, "Processor: Audio bitgenau durch (Generator aus, auch Denormale und +12 dBFS)");
        check (sp.beamRing().position() - before == (uint64_t) input.getNumSamples(), "Editor-Ring bekommt einen Strahlpunkt pro Sample");
    }

    //--- Scope Link wie FH Viewer --------------------------------------------------------------------------
    {
        sp.setParam ("mode", 2.0f);
        sp.setParam ("phosphor", 2.0f);
        // Timer des Processors läuft im Test nicht: Herzschlag über einen Block Audio (setParams) und direkt
        fh::scopelink::Reader reader;
        juce::AudioBuffer<float> b (2, block);
        b.clear();
        juce::MidiBuffer midi;
        plugin->processBlock (b, midi);
        fh::scopelink::SlotInfo list[fh::scopelink::kMaxSlots];
        const int n = reader.list (list, fh::scopelink::kMaxSlots);
        int slot = -1;
        for (int i = 0; i < n; ++i)
            if (list[i].slot == sp.getLinkSlot())
                slot = list[i].slot;
        check (slot >= 0 && juce::String (list[0].name).isNotEmpty(), "Scope Link: Plugin ist als Quelle sichtbar (Slot " + juce::String (slot) + ")");

        fh::scopelink::Cursor cursor;
        std::vector<fh::scopelink::BeamSample> got (8192);
        reader.read (slot, cursor, got.data(), (int) got.size());
        juce::AudioBuffer<float> sine (2, block);
        for (int i = 0; i < block; ++i)
        {
            sine.setSample (0, i, 0.5f * std::sin ((float) i * 0.1f));
            sine.setSample (1, i, 0.5f * std::sin ((float) i * 0.1f));
        }
        plugin->processBlock (sine, midi);
        const int count = reader.read (slot, cursor, got.data(), (int) got.size());
        bool vertical = count == block;
        for (int i = 0; vertical && i < count; ++i)
            vertical = std::abs (got[(size_t) i].x) < 1.0e-6f && got[(size_t) i].z == 1.0f;
        fh::scopelink::DisplayParams p;
        check (vertical, "Scope Link: Viewer liest den Strahl des Blocks (M/S, Mono = senkrechte Linie)");
        check (reader.readParams (slot, p) && p.mode == 2 && p.phosphor == 2 && p.sampleRate == 48000.0f,
               "Scope Link: Viewer liest Betriebsart, Phosphor und Abtastrate");
        sp.setParam ("mode", 0.0f);
        sp.setParam ("phosphor", 0.0f);
    }

    //--- Zustand --------------------------------------------------------------------------------------------
    {
        sp.setGeneratorText ("HELLO");
        sp.setParam ("shape", 4.0f);
        sp.setParam ("genOn", 1.0f);
        sp.setParam ("voltsX", 0.5f);
        juce::MemoryBlock state;
        plugin->getStateInformation (state);

        std::unique_ptr<juce::AudioProcessor> other (createPluginFilter());
        auto& op = dynamic_cast<ScopeProcessor&> (*other);
        other->setStateInformation (state.getData(), (int) state.getSize());
        check (op.getGeneratorText() == "HELLO" && op.param ("shape") == 4.0f && op.param ("genOn") > 0.5f
               && std::abs (op.param ("voltsX") - 0.5f) < 1.0e-3f, "Zustand: Text, Form, Generator und Volt/Div werden gespeichert");
    }

    //--- Werks-Presets: alle laden, jeder Wert kommt an, Name/Kategorie übersetzt ------------------------------
    {
        const auto& factory = sp.presets().getFactoryPresets();
        bool allOk = factory.size() >= 6;
        juce::String bad;
        for (int i = 0; i < (int) factory.size(); ++i)
        {
            sp.presets().loadFactory (i);
            for (auto& v : factory[(size_t) i].values)
            {
                auto* p = sp.params.getParameter (v.id);
                float shown = p != nullptr ? sp.param (v.id) : -1.0e9f;
                if (dynamic_cast<juce::AudioParameterFloat*> (p) != nullptr
                    && (v.id == "intensity" || v.id == "focus" || v.id == "glow" || v.id == "graticule" || v.id == "detail" || v.id == "react"))
                    shown *= 100.0f;   // Prozent-Parameter: intern 0..1, im Preset 0..100
                if (p == nullptr || std::abs (shown - v.value) > 0.02f * std::max (1.0f, std::abs (v.value)))
                {
                    allOk = false;
                    bad << factory[(size_t) i].name << ":" << v.id << " ";
                }
            }
            allOk = allOk && pb::tr (factory[(size_t) i].name) != factory[(size_t) i].name && pb::tr (factory[(size_t) i].category) != factory[(size_t) i].category;
        }
        check (allOk, "Werks-Presets: " + juce::String ((int) factory.size()) + " laden mit allen Werten, Namen übersetzt " + bad);
        sp.presets().loadDefault();
    }

    //--- Demos (Editor-Bilder) ------------------------------------------------------------------------------
    for (auto which : { "xy", "yt", "gen" })
    {
        const uint64_t before = sp.beamRing().position();
        sp.runDemo (which, 0.5);
        check (sp.beamRing().position() - before >= (uint64_t) (0.5 * sr) - block, juce::String ("Demo ") + which + " füllt den Strahl");
    }

    plugin->releaseResources();
    std::printf ("\n%s\n", failures == 0 ? "ALLE PRUEFUNGEN BESTANDEN" : "PRUEFUNG(EN) FEHLGESCHLAGEN");
    return failures == 0 ? 0 : 1;
}

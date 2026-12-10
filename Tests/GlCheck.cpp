// FH Oscilloscope: Live-Prüfung der Bildröhre auf der GPU (nicht im CI - braucht einen Bildschirm).
//   GlCheck.exe [xy|yt|gen] [sekunden]
// Öffnet den Editor in einem Fenster, schickt laufend das Demo-Signal durch und meldet am Ende, ob OpenGL zeichnet
// (Bilder pro Sekunde) oder auf Software zurückgefallen ist. Exit 0 = OpenGL läuft.

#include <juce_audio_processors/juce_audio_processors.h>
#include "ScopeProcessor.h"
#include "ScopeGl.h"
#include <cstdio>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
    CrtScreen* findScreen (juce::Component& c)
    {
        if (auto* s = dynamic_cast<CrtScreen*> (&c))
            return s;
        for (auto* child : c.getChildren())
            if (auto* s = findScreen (*child))
                return s;
        return nullptr;
    }

    class Check : public juce::Timer
    {
    public:
        Check (juce::String which, double seconds) : demo (which), duration (seconds)
        {
            plugin.reset (createPluginFilter());
            plugin->setPlayConfigDetails (2, 2, 48000.0, 512);
            plugin->prepareToPlay (48000.0, 512);
            auto& sp = dynamic_cast<ScopeProcessor&> (*plugin);
            sp.runDemo (demo, 0.05);
            editor.reset (plugin->createEditorAndMakeActive());
            window = std::make_unique<juce::DocumentWindow> ("FH Oscilloscope GL check", juce::Colours::black, 0);
            window->setUsingNativeTitleBar (true);
            window->setContentNonOwned (editor.get(), true);
            window->setTopLeftPosition (40, 40);
            window->setVisible (true);
            window->toFront (true);
            start = juce::Time::getMillisecondCounterHiRes();
            startTimer (16);
        }

        ~Check() override
        {
            stopTimer();
            window = nullptr;
            plugin->editorBeingDeleted (editor.get());
            editor = nullptr;
        }

        void timerCallback() override
        {
            // ~16 ms Audio pro Takt (Echtzeit ungefähr)
            dynamic_cast<ScopeProcessor&> (*plugin).runDemo (demo, 0.016);
            const double t = (juce::Time::getMillisecondCounterHiRes() - start) * 0.001;
            if (t >= duration)
            {
                stopTimer();
                auto* s = findScreen (*editor);
                const int frames = s != nullptr ? s->getGlFrames() : 0;
                ok = s != nullptr && s->isUsingOpenGL() && frames > 10;
                std::printf ("OpenGL: %s, %d Bilder in %.1f s (%.0f fps)\n", ok ? "zeichnet" : "NICHT aktiv (Software)", frames, t,
                             frames / t);
                juce::JUCEApplicationBase::quit();
            }
        }

        bool ok = false;

    private:
        std::unique_ptr<juce::AudioProcessor> plugin;
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        std::unique_ptr<juce::DocumentWindow> window;
        juce::String demo;
        double duration, start = 0.0;
    };

    std::unique_ptr<Check> check;
    juce::String argDemo = "xy";
    double argSeconds = 4.0;
    bool result = false;

    class App : public juce::JUCEApplication
    {
    public:
        const juce::String getApplicationName() override    { return "GlCheck"; }
        const juce::String getApplicationVersion() override { return "1"; }
        void initialise (const juce::String&) override       { check = std::make_unique<Check> (argDemo, argSeconds); }
        void shutdown() override                             { result = check != nullptr && check->ok; check = nullptr; }
    };
}

int main (int argc, char** argv)
{
    if (argc > 1) argDemo = argv[1];
    if (argc > 2) argSeconds = juce::String (argv[2]).getDoubleValue();
    juce::JUCEApplicationBase::createInstance = [] () -> juce::JUCEApplicationBase* { return new App(); };
    juce::JUCEApplicationBase::main();   // Windows: Befehlszeile liest JUCE selbst
    return result ? 0 : 1;
}

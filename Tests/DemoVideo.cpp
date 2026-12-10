// FH Oscilloscope: Demo-Video und Vergleichsbild (nicht im CI). Rendert den Schirm der Röhre offline mit dem
// Software-Modell (dieselben Formeln wie die GPU) und den Ton in eine MP4 (MP4-Schreiber aus FH Viewer):
//   DemoVideo.exe <datei.mp4>
//       Szenen: X-Y-Würfel, Text, Saw-Synth (Y-T), dichter Mix (Y-T, X-Y), harscher Synth (X-Y, P11) - je 4 s, 30 fps, 960 x 768,
//       dazu das letzte Bild jeder Szene als <datei>-<szene>.png
//   DemoVideo.exe --still <bild.png> [glow] [persist ms] [intensity] [focus] [graticule]
//       nur das Synth-Bild (zum Abstimmen gegen ein Referenzbild), ohne Neubau verstellbar

#include <juce_audio_processors/juce_audio_processors.h>
#include "OscilloscopeDsp.h"
#include "Phosphor.h"
#include "Mp4Writer.h"
#include <cstdio>

namespace
{
    constexpr double sr = 48000.0;

    /** Harscher Synth in Stereo: Akkord (A2, E3, A3, C4, Eb4) aus je 5 verstimmten Sägezähnen (bandbegrenzt),
        links und rechts mit anderen Startphasen und gespiegelter Verstimmung, leicht tiefpassgefiltert. */
    juce::AudioBuffer<float> harshSynth (double seconds)
    {
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> b (2, n);
        b.clear();
        const double notes[] { 110.0, 164.81, 220.0, 261.63, 311.13 };   // A2 E3 A3 C4 Eb4: harsch
        const double cents[] { -14.0, -6.0, 0.0, 7.0, 15.0 };
        juce::Random rng (11);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = b.getWritePointer (ch);
            for (double note : notes)
                for (double c : cents)
                {
                    const double hz = note * std::pow (2.0, (ch == 0 ? c : -c * 0.9) / 1200.0);
                    const double phase0 = rng.nextDouble() * juce::MathConstants<double>::twoPi;
                    const int harmonics = juce::jmin (24, (int) (4000.0 / hz));
                    for (int h = 1; h <= harmonics; ++h)
                    {
                        const double w = juce::MathConstants<double>::twoPi * hz * h / sr, amp = 1.0 / h;
                        for (int i = 0; i < n; ++i)
                            d[i] += (float) (amp * std::sin (w * i + phase0 * h));
                    }
                }
            // Tiefpass 1,8 kHz (einpolig)
            const float a = (float) std::exp (-juce::MathConstants<double>::twoPi * 1800.0 / sr);
            float y = 0.0f;
            for (int i = 0; i < n; ++i)
                d[i] = y = d[i] * (1.0f - a) + y * a;
        }
        const float peak = juce::jmax (b.getMagnitude (0, 0, n), b.getMagnitude (1, 0, n), 1.0e-6f);
        b.applyGain (0.75f / peak);
        return b;
    }

    scope::Look synthLook()
    {
        scope::Look look;
        look.phosphor = 4;          // P11 blau
        look.graticule = 0.0f;
        look.glow = 0.5f;           // abgestimmt gegen das Referenzbild (shots\vergleich-referenz.png)
        look.persistence = 0.03f;
        look.intensity = 0.45f;
        look.focus = 1.0f;
        return look;
    }

    /** Band-limitierter Sägezahn (Summe der Harmonischen bis 8 kHz) in d hinein addieren. */
    void addSaw (float* d, int n, double hz, double phase0, float amp, int from = 0)
    {
        const int harmonics = juce::jmax (1, juce::jmin (60, (int) (8000.0 / hz)));
        for (int h = 1; h <= harmonics; ++h)
        {
            const double w = juce::MathConstants<double>::twoPi * hz * h / sr;
            const float a = amp * (float) (2.0 / juce::MathConstants<double>::pi / h) * ((h % 2) ? 1.0f : -1.0f);
            for (int i = from; i < n; ++i)
                d[i] += a * (float) std::sin (w * (i - from) + phase0 * h);
        }
    }

    /** (a) Einfacher Saw-Synth: eine Stimme, mono, Töne A2 - C3 - E3 je ~1,3 s, leichtes Tiefpassfilter. */
    juce::AudioBuffer<float> simpleSaw (double seconds)
    {
        const int n = (int) (seconds * sr), seg = (int) (sr * 1.33);
        juce::AudioBuffer<float> b (2, n);
        b.clear();
        const double notes[] { 110.0, 130.81, 164.81 };
        auto* l = b.getWritePointer (0);
        for (int s = 0; s * seg < n; ++s)
        {
            std::vector<float> tmp ((size_t) juce::jmin (seg, n - s * seg), 0.0f);
            addSaw (tmp.data(), (int) tmp.size(), notes[s % 3], 0.0, 0.6f);
            for (size_t i = 0; i < tmp.size(); ++i)
                l[(size_t) s * (size_t) seg + i] = tmp[i];
        }
        const float a = (float) std::exp (-juce::MathConstants<double>::twoPi * 3000.0 / sr);
        float y = 0.0f;
        for (int i = 0; i < n; ++i)
            l[i] = y = l[i] * (1.0f - a) + y * a;
        b.copyFrom (1, 0, b, 0, 0, n);
        return b;
    }

    /** (b) Dichter Mix: Kick (4/4, 120 BPM), Bass-Saw, breites Supersaw-Pad (Stereo), Hi-Hat-Rauschen, Lead. */
    juce::AudioBuffer<float> denseMix (double seconds)
    {
        const int n = (int) (seconds * sr);
        juce::AudioBuffer<float> b (2, n);
        b.clear();
        juce::Random rng (5);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = b.getWritePointer (ch);
            addSaw (d, n, 55.0, 0.0, 0.35f);                                   // Bass
            const double pad[] { 220.0, 261.63, 329.63, 392.0 };
            for (double note : pad)
                for (double c : { -11.0, 0.0, 9.0 })
                    addSaw (d, n, note * std::pow (2.0, (ch == 0 ? c : -c) / 1200.0), rng.nextDouble() * 6.28, 0.06f);
            addSaw (d, n, 659.25 * (ch == 0 ? 1.002 : 0.998), 0.5, 0.10f);       // Lead
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr, beat = std::fmod (t, 0.5);
                const double kick = std::exp (-beat * 14.0) * std::sin (juce::MathConstants<double>::twoPi * (45.0 + 120.0 * std::exp (-beat * 30.0)) * beat);
                const double hatT = std::fmod (t + 0.25, 0.5);
                const double hat = std::exp (-hatT * 60.0) * (rng.nextFloat() * 2.0 - 1.0);
                d[i] += (float) (0.7 * kick + 0.12 * hat);
            }
        }
        const float peak = juce::jmax (b.getMagnitude (0, 0, n), b.getMagnitude (1, 0, n), 1.0e-6f);
        b.applyGain (0.9f / peak);
        return b;
    }

    /** Strahl wie die Standard-Einstellung des Plugins: Auto-Pegel, Auto-Zeit, stabiler Trigger; X-Y mit Detail 60 %. */
    scope::BeamSettings readable (bool yt)
    {
        scope::BeamSettings bs;
        bs.mode = yt ? scope::Mode::yt : scope::Mode::xy;
        bs.autoGain = true;
        bs.autoTime = yt;
        bs.trigFilter = yt;
        bs.detail = yt ? 1.0f : 0.6f;
        return bs;
    }

    void savePng (const juce::Image& img, const juce::File& f)
    {
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
}

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("Aufruf: DemoVideo <datei.mp4> | --still <synth|saw-yt|mix-yt|mix-xy> <bild.png> [glow] [persist ms] [intensity] [focus] [graticule]\n");
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI gui;
    constexpr int fps = 30, W = 960, H = 768;

    // Abstimmen ohne Neubau: FH_TONE=exposure,contrast,whiteFrom,whiteAmount,narrow,wide,wideSigma
    if (auto tune = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("FH_TONE", {}), ",", {}); tune.size() == 7)
    {
        auto& tm = scope::toneMap();
        float* fields[] { &tm.exposure, &tm.contrast, &tm.whiteFrom, &tm.whiteAmount, &tm.narrow, &tm.wide, &tm.wideSigma };
        for (int i = 0; i < 7; ++i)
            *fields[i] = tune[i].getFloatValue();
    }
    const int perFrame = (int) sr / fps;
    auto argFile = [] (const char* a) { return juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (a)); };

    //--- nur das Synth-Standbild ----------------------------------------------------------------------------
    if (juce::String (argv[1]) == "--still" && argc >= 4)
    {
        // --still <szene> <bild.png> [glow] [persist ms] [intensity] [focus] [graticule]
        const juce::String scene (argv[2]);
        scope::Look look;
        scope::BeamSettings bs;
        juce::AudioBuffer<float> audio;
        if (scene == "synth")      { look = synthLook(); audio = harshSynth (1.0); bs.autoGain = true; }
        else if (scene == "saw-yt") { audio = simpleSaw (1.2); bs = readable (true); look.mode = 1; }
        else if (scene == "mix-yt") { audio = denseMix (1.2); bs = readable (true); look.mode = 1; }
        else                        { audio = denseMix (1.2); bs = readable (false); }   // mix-xy
        if (argc > 4) look.glow = juce::String (argv[4]).getFloatValue();
        if (argc > 5) look.persistence = juce::String (argv[5]).getFloatValue() * 0.001f;
        if (argc > 6) look.intensity = juce::String (argv[6]).getFloatValue();
        if (argc > 7) look.focus = juce::String (argv[7]).getFloatValue();
        if (argc > 8) look.graticule = juce::String (argv[8]).getFloatValue();
        argv[2] = argv[3];   // Bildpfad für den Rest
        const auto params = scope::makeDisplayParams (look, sr);
        scope::BeamBuilder bb;
        bb.prepare (sr);
        std::vector<scope::BeamSample> beam ((size_t) audio.getNumSamples());
        bb.process (audio.getReadPointer (0), audio.getReadPointer (1), audio.getNumSamples(), bs, {}, beam.data());
        scope::PhosphorCpu cpu;
        cpu.setSize (W, H);
        for (int at = 0; at + perFrame <= (int) beam.size(); at += perFrame)
        {
            cpu.decay (1.0f / fps, params);
            cpu.addBeam (beam.data() + at, perFrame, params);
        }
        savePng (cpu.render (params, 1), argFile (argv[2]));
        std::printf ("%s\n", argFile (argv[2]).getFullPathName().toRawUTF8());
        return 0;
    }

    //--- Video ----------------------------------------------------------------------------------------------
    const auto out = argFile (argv[1]);
    out.deleteFile();
    Mp4Writer mp4;
    Mp4Writer::Options o;
    o.width = W; o.height = H; o.fps = fps; o.sampleRate = (int) sr;
    if (! mp4.open (out, o))
    {
        std::printf ("MP4: %s\n", mp4.error().toRawUTF8());
        return 1;
    }

    scope::PhosphorCpu cpu;
    cpu.setSize (W, H);
    std::vector<scope::BeamSample> beam ((size_t) perFrame);
    juce::Image frame (juce::Image::ARGB, W, H, true);
    const auto synth = harshSynth (4.0), saw = simpleSaw (4.0), mix = denseMix (4.0);

    struct Scene { const char* name; int shape; juce::String text; bool yt; const juce::AudioBuffer<float>* audio; };
    const Scene scenes[] { { "cube", 0, {}, false, &mix }, { "text", 4, "FADERHAUS", false, &mix },
                           { "saw-yt", -1, {}, true, &saw }, { "mix-yt", -1, {}, true, &mix },
                           { "mix-xy", -1, {}, false, &mix }, { "synth", -1, {}, false, &synth } };

    for (auto& sc : scenes)
    {
        OscilloscopeDsp dsp;
        dsp.prepare (sr, perFrame, 2);
        if (sc.shape == 0) dsp.generator().setShape (scope::shapes::cube());
        if (sc.shape == 4) dsp.generator().setShape (scope::shapes::text (sc.text));
        OscilloscopeDsp::Settings s;
        s.generatorOn = sc.shape >= 0;
        s.generator.level = 0.8f;
        s.generator.scale = sc.shape == 4 ? 1.2f : 1.0f;
        s.generator.spinY = sc.shape == 4 ? 0.08f : 0.3f;   // Drehung x Klang-Aktivität (Stille = steht)
        s.generator.spinX = sc.shape == 4 ? 0.0f : 0.05f;
        s.generator.drawRate = sc.shape == 4 ? 50.0f : 80.0f;
        s.beam.mode = sc.yt ? scope::Mode::yt : scope::Mode::xy;
        if ((sc.audio == &saw || sc.audio == &mix) && sc.shape < 0)
            s.beam = readable (sc.yt);
        s.beam.timebaseMs = 1.0;
        s.beam.voltsY = sc.yt ? 0.3f : 0.25f;

        scope::Look look = sc.audio == &synth ? synthLook() : scope::Look {};
        look.mode = sc.yt ? 1 : 0;
        look.generatorOn = s.generatorOn;
        const auto params = scope::makeDisplayParams (look, sr);
        cpu.clear();

        juce::AudioBuffer<float> buffer (2, perFrame);
        for (int f = 0; f < fps * 4; ++f)
        {
            for (int i = 0; i < perFrame; ++i)
            {
                float l = 0.0f, r = 0.0f;
                if (sc.audio != nullptr && ! (sc.shape >= 0 && f < fps))   // Figur: erste Sekunde still -> steht
                {
                    l = sc.audio->getSample (0, f * perFrame + i);
                    r = sc.audio->getSample (1, f * perFrame + i);
                }
                buffer.setSample (0, i, l);
                buffer.setSample (1, i, r);
            }
            dsp.process (buffer, s, {}, beam.data());
            cpu.decay (1.0f / fps, params);
            cpu.addBeam (beam.data(), perFrame, params);
            const auto img = cpu.render (params, (uint32_t) f + 1);
            {
                juce::Graphics g (frame);
                g.drawImageAt (img, 0, 0);
            }
            juce::Image::BitmapData bd (frame, juce::Image::BitmapData::readOnly);
            mp4.writeFrame (bd.data, bd.lineStride);
            const float* ch[2] { buffer.getReadPointer (0), buffer.getReadPointer (1) };
            mp4.writeAudio (ch, 2, perFrame);
        }
        savePng (frame, out.getSiblingFile (out.getFileNameWithoutExtension() + "-" + sc.name + ".png"));
        std::printf ("Szene %s fertig\n", sc.name);
    }
    if (! mp4.finish())
    {
        std::printf ("MP4: %s\n", mp4.error().toRawUTF8());
        return 1;
    }
    std::printf ("%s\n", out.getFullPathName().toRawUTF8());
    return 0;
}

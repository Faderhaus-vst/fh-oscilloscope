// Messprogramm für FH Oscilloscope - läuft im Release-CI, Release nur wenn alles grün ist.
//   - Durchlauf bitgenau (Generator aus), Stille bleibt still
//   - Strahl: X-Y-, M/S- und Y-T-Abbildung, Trigger, keine NaN bei kaputtem Eingang
//   - Figur: zeichnet genau den erwarteten Rahmen (Quadrat, Würfel, Text); folgt dem Klang, Audio bleibt bitgleich
//   - Scope Link: Schreiben/Lesen über das Shared Memory (Werte, Parameter, Name, Überlauf, Freigabe)
//   - Phosphor (Software): endliche Werte, Bild entsteht
#include "OscilloscopeDsp.h"
#include "Phosphor.h"
#include "FhScopeLink.h"
#include "PbTest.h"
#include <juce_gui_basics/juce_gui_basics.h>

using namespace scope;

namespace
{
    struct Box
    {
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        void add (float x, float y)
        {
            minX = std::min (minX, x); maxX = std::max (maxX, x);
            minY = std::min (minY, y); maxY = std::max (maxY, y);
        }
    };

    Box boxOf (const pbtest::Buffer& b, int start)
    {
        Box box;
        for (int i = start; i < b.getNumSamples(); ++i)
            box.add (b.getSample (0, i), b.getSample (1, i));
        return box;
    }

    juce::String boxText (const Box& b)
    {
        return "x " + pbtest::fmt (b.minX, 3) + ".." + pbtest::fmt (b.maxX, 3) + ", y " + pbtest::fmt (b.minY, 3) + ".." + pbtest::fmt (b.maxY, 3);
    }

    /** Figur allein (ohne Klang-Modulation): Strahlweg als L = x, R = y. */
    pbtest::Buffer generate (const Wireframe& w, Generator::Settings g, double seconds, double sr)
    {
        Generator gen;
        gen.prepare (sr);
        gen.setShape (w);
        auto x = pbtest::silence (seconds, sr);
        for (int start = 0; start < x.getNumSamples(); start += 512)
        {
            const int n = std::min (512, x.getNumSamples() - start);
            gen.process (x.getWritePointer (0, start), x.getWritePointer (1, start), n, g, {});
        }
        return x;
    }

    /** Kleine Musik: Kick alle 0,5 s (120 BPM), Bass 55 Hz, Akkord leicht breit. */
    pbtest::Buffer music (double seconds, double sr)
    {
        auto b = pbtest::silence (seconds, sr);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / sr, beat = std::fmod (t, 0.5);
            const double kick = std::exp (-beat * 14.0) * std::sin (juce::MathConstants<double>::twoPi * (45.0 + 120.0 * std::exp (-beat * 30.0)) * beat);
            const double bass = 0.3 * std::sin (juce::MathConstants<double>::twoPi * 55.0 * t);
            b.setSample (0, i, (float) (0.6 * kick + bass + 0.08 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)));
            b.setSample (1, i, (float) (0.6 * kick + bass + 0.08 * std::sin (juce::MathConstants<double>::twoPi * 220.7 * t)));
        }
        return b;
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;   // Schriften für die Text-Form
    pbtest::Report r ("FH Oscilloscope");
    constexpr double sr = 48000.0;

    //--- Durchlauf ------------------------------------------------------------------------------------------
    {
        OscilloscopeDsp dsp;
        dsp.prepare (sr, 512, 2);
        OscilloscopeDsp::Settings s;
        std::vector<BeamSample> beam (512);
        auto in = pbtest::noise (1.0, sr, 1.0f);
        in.setSample (0, 10, 1.0e-39f);   // Denormal
        in.setSample (1, 20, 3.5f);       // über Vollaussteuerung
        auto out = in;
        bool exact = true;
        for (int start = 0; start < out.getNumSamples(); start += 512)
        {
            const int n = std::min (512, out.getNumSamples() - start);
            juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, start, n);
            dsp.process (view, s, {}, beam.data());
        }
        for (int ch = 0; ch < 2; ++ch)
            exact = exact && std::memcmp (in.getReadPointer (ch), out.getReadPointer (ch), sizeof (float) * (size_t) in.getNumSamples()) == 0;
        r.check (exact, "Generator aus: Audio bitgenau durch (auch Denormale, Werte über 0 dBFS), Latenz 0");

        auto x = pbtest::silence (0.5, sr);
        dsp.process (x, s);
        r.check (pbtest::peak (x) == 0.0f, "Stille bleibt still");
    }

    //--- Strahl ---------------------------------------------------------------------------------------------
    {
        BeamBuilder b;
        b.prepare (sr);
        BeamSettings s;
        s.voltsX = 0.25f;
        s.voltsY = 0.5f;
        float l[4] { 0.25f, -0.5f, 0.0f, 1.0f }, rr[4] { 0.5f, 0.0f, -1.0f, 2.0f };
        BeamSample out[4];
        b.process (l, rr, 4, s, {}, out);
        r.check (pbtest::near (out[0].x, 0.2f, 1e-6f) && pbtest::near (out[0].y, 0.25f, 1e-6f) && out[0].z == 1.0f,
                 "X-Y: L 0.25 V bei 0.25 V/Div = 1 Teilung rechts (x 0.2), R 0.5 V bei 0.5 V/Div = 1 Teilung hoch (y 0.25)");
        r.check (pbtest::near (out[2].y, -0.5f, 1e-6f), "X-Y: -1 V bei 0.5 V/Div = 2 Teilungen nach unten");

        s.mode = Mode::midSide;
        s.voltsY = 0.25f;
        float mono[1] { 0.5f };
        b.process (mono, mono, 1, s, {}, out);
        r.check (pbtest::near (out[0].x, 0.0f, 1e-6f) && out[0].y > 0.5f, "M/S: Mono steht senkrecht (Seite 0)");

        // kaputter Eingang
        float bad[3] { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0e30f };
        s.mode = Mode::xy;
        b.process (bad, bad, 3, s, {}, out);
        bool finite = true;
        for (int i = 0; i < 3; ++i)
            finite = finite && std::isfinite (out[i].x) && std::isfinite (out[i].y) && std::abs (out[i].x) <= 8.0f;
        r.check (finite, "Strahl: NaN/Inf/riesige Werte im Eingang ergeben endliche Punkte");
    }

    // Y-T: 1 kHz Sinus, 0.1 ms/Div = genau eine Periode pro Durchlauf, Trigger steigend bei 0 V
    {
        BeamBuilder b;
        b.prepare (sr);
        BeamSettings s;
        s.mode = Mode::yt;
        s.timebaseMs = 0.1;
        s.voltsY = 0.25f;
        s.trigAuto = false;
        auto x = pbtest::sine (1000.0, 0.1, sr, 0.5f);
        std::vector<BeamSample> out ((size_t) x.getNumSamples());
        b.process (x.getReadPointer (0), x.getReadPointer (1), x.getNumSamples(), s, {}, out.data());

        int sweeps = 0, startsNearZero = 0;
        bool monotonic = true;
        for (size_t i = 1; i < out.size(); ++i)
        {
            if (out[i].z > 0.0f && out[i - 1].z == 0.0f)
            {
                ++sweeps;
                startsNearZero += std::abs (out[i].y) < 0.07f ? 1 : 0;   // höchstens ein Sample nach dem Nulldurchgang
            }
            if (out[i].z > 0.0f && out[i - 1].z > 0.0f && out[i].x <= out[i - 1].x)
                monotonic = false;
        }
        r.check (sweeps >= 40 && startsNearZero == sweeps,
                 "Y-T: Trigger steigend bei 0 V - jeder Durchlauf beginnt beim Nulldurchgang (" + juce::String (sweeps) + " Durchläufe)");
        r.check (monotonic, "Y-T: Strahl läuft während des Durchlaufs stetig nach rechts");

        // Normal-Trigger ohne Signal: dunkel; Auto: läuft frei
        auto quiet = pbtest::silence (0.2, sr);
        std::vector<BeamSample> q ((size_t) quiet.getNumSamples());
        s.trigLevel = 0.5f;
        b.reset();
        b.process (quiet.getReadPointer (0), quiet.getReadPointer (1), quiet.getNumSamples(), s, {}, q.data());
        bool dark = true;
        for (auto& p : q) dark = dark && p.z == 0.0f;
        s.trigAuto = true;
        b.reset();
        b.process (quiet.getReadPointer (0), quiet.getReadPointer (1), quiet.getNumSamples(), s, {}, q.data());
        int lit = 0;
        for (auto& p : q) lit += p.z > 0.0f ? 1 : 0;
        r.check (dark && lit > (int) q.size() / 2, "Y-T: Normal ohne Trigger bleibt dunkel, Auto läuft frei");

        // im Takt: 4 Schläge bei 120 BPM = 2 s pro Durchlauf, Phase folgt der Host-Position
        s.sync = true;
        s.syncBeats = 4.0;
        Transport t;
        t.playing = true;
        t.hasPosition = true;
        t.bpm = 120.0;
        t.ppq = 2.0;   // halber Takt
        float zero[1] { 0.0f };
        BeamSample p;
        b.reset();
        b.process (zero, zero, 1, s, t, &p);
        r.check (pbtest::near (p.x, 0.0f, 1e-3f), "Y-T im Takt: Schlag 3 von 4 steht in der Bildmitte");
    }

    //--- Lesbarkeit: stehende Figur, Auto-Pegel, Detail -----------------------------------------------------
    {
        // (a) einfacher Saw-Synth 110 Hz mit Obertönen: Y-T mit Auto-Zeit + stabilem Trigger -> jeder Durchlauf deckt
        //     den vorigen (stehende Figur), Grundfrequenz erkannt, Figur passt in den Schirm
        const int n = (int) (1.5 * sr);
        pbtest::Buffer saw (2, n);
        for (int i = 0; i < n; ++i)
        {
            float v = 0.0f;
            for (int h = 1; h <= 40; ++h)
                v += (float) (std::sin (juce::MathConstants<double>::twoPi * 110.0 * h * i / sr) / h) * ((h % 2) ? 1.0f : -1.0f);
            saw.setSample (0, i, 0.4f * v);
            saw.setSample (1, i, 0.4f * v);
        }
        BeamBuilder b;
        b.prepare (sr);
        BeamSettings s;
        s.mode = Mode::yt;
        s.autoGain = s.autoTime = s.trigFilter = true;
        std::vector<BeamSample> out ((size_t) n);
        b.process (saw.getReadPointer (0), saw.getReadPointer (1), n, s, {}, out.data());

        // Durchläufe nach 0,5 s auf 64 x-Stellen abtasten und vergleichen
        std::vector<std::vector<float>> sweeps;
        std::vector<float> cur (64, 0.0f);
        std::vector<int> hits (64, 0);
        float maxY = 0.0f;
        for (int i = (int) (0.5 * sr); i < n; ++i)
        {
            const auto& p = out[(size_t) i];
            if (p.z == 0.0f && i > 0 && out[(size_t) i - 1].z > 0.0f)
            {
                bool full = true;
                for (int k = 0; k < 64; ++k)
                    full = full && hits[(size_t) k] > 0;
                if (full)
                {
                    for (int k = 0; k < 64; ++k)
                        cur[(size_t) k] /= (float) hits[(size_t) k];
                    sweeps.push_back (cur);
                }
                std::fill (cur.begin(), cur.end(), 0.0f);
                std::fill (hits.begin(), hits.end(), 0);
            }
            if (p.z > 0.0f)
            {
                const int k = juce::jlimit (0, 63, (int) ((p.x + 1.0f) * 32.0f));
                cur[(size_t) k] += p.y;
                ++hits[(size_t) k];
                maxY = std::max (maxY, std::abs (p.y));
            }
        }
        float worst = 0.0f;
        for (size_t j = 1; j < sweeps.size(); ++j)
        {
            float diff = 0.0f;
            for (int k = 0; k < 64; ++k)
                diff += std::abs (sweeps[j][(size_t) k] - sweeps[j - 1][(size_t) k]);
            worst = std::max (worst, diff / 64.0f);
        }
        r.check (sweeps.size() >= 20 && worst < 0.03f,
                 "Saw-Synth Y-T: Figur steht (" + juce::String ((int) sweeps.size()) + " Durchläufe, größte Abweichung "
                     + pbtest::fmt (worst, 4) + ")");
        r.check (pbtest::near (b.getDetectedHz(), 110.0f, 2.0f) && pbtest::near (b.getAutoMsPerDiv(), 2000.0f / 110.0f / 10.0f, 0.05f),
                 "Auto-Zeit: Grundton " + pbtest::fmt (b.getDetectedHz(), 1) + " Hz erkannt, 2 Perioden auf dem Schirm ("
                     + pbtest::fmt (b.getAutoMsPerDiv(), 3) + " ms/Div)");
        r.check (maxY > 0.6f && maxY <= 1.0f, "Auto-Pegel: Figur füllt den Schirm, ohne anzustoßen (Spitze y " + pbtest::fmt (maxY, 2) + ")");

        // (b) dichter Mix (Rauschen + Bass, laut): X-Y mit Auto-Pegel bleibt im Schirm; Detail beruhigt die Figur
        pbtest::Buffer mix = pbtest::noise (1.0, sr, 0.9f, 2, 7);
        for (int i = 0; i < mix.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                mix.setSample (ch, i, juce::jlimit (-1.0f, 1.0f, mix.getSample (ch, i) * 0.6f
                                                    + 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 55.0 * i / sr + ch)));
        auto pathLength = [&] (float detail, float& peak)
        {
            BeamBuilder bx;
            bx.prepare (sr);
            BeamSettings sx;
            sx.autoGain = true;
            sx.detail = detail;
            std::vector<BeamSample> o ((size_t) mix.getNumSamples());
            bx.process (mix.getReadPointer (0), mix.getReadPointer (1), mix.getNumSamples(), sx, {}, o.data());
            double len = 0.0;
            peak = 0.0f;
            for (size_t i = (size_t) (0.5 * sr); i < o.size(); ++i)
            {
                len += std::hypot (o[i].x - o[i - 1].x, o[i].y - o[i - 1].y);
                peak = std::max ({ peak, std::abs (o[i].x), std::abs (o[i].y) });
            }
            return len;
        };
        float peakFull = 0.0f, peakCalm = 0.0f;
        const double full = pathLength (1.0f, peakFull), calm = pathLength (0.35f, peakCalm);
        r.check (peakFull <= 1.0f && peakFull > 0.5f, "Dichter Mix X-Y: Auto-Pegel hält die Figur im Schirm (Spitze " + pbtest::fmt (peakFull, 2) + ")");
        r.check (calm < full * 0.4, "Detail 35 %: Strahlweg " + juce::String ((int) (100.0 * calm / full)) + " % von voll - weniger Knäuel");
    }

    //--- Generator ------------------------------------------------------------------------------------------
    {
        Generator::Settings g;
        g.tiltX = g.tiltY = 0.0f;
        g.spinX = g.spinY = 0.0f;
        g.scale = 0.8f;
        g.level = 1.0f;
        auto square = shapes::fromObj ("v -1 -1 0\nv 1 -1 0\nv 1 1 0\nv -1 1 0\nl 1 2 3 4 1\n");
        r.check (square.numPoints() >= 5, "OBJ-Form gelesen (Quadrat aus einer l-Zeile)");
        auto x = generate (square, g, 0.5, sr);
        const auto box = boxOf (x, 2400);
        r.check (pbtest::near (box.minX, -0.8f, 0.005f) && pbtest::near (box.maxX, 0.8f, 0.005f)
                 && pbtest::near (box.minY, -0.8f, 0.005f) && pbtest::near (box.maxY, 0.8f, 0.005f),
                 "Generator: Quadrat, Größe 80 % -> Rahmen genau +-0.8 (" + boxText (box) + ")");

        // Würfel gedreht: Rahmen = Rahmen der projizierten Ecken (Kanten bleiben gerade)
        Generator::Settings c;
        c.spinX = c.spinY = 0.0f;
        c.scale = 0.7f;
        c.level = 1.0f;
        auto cube = shapes::cube();
        Box expected;
        for (auto& stroke : cube.strokes)
            for (auto& v : stroke)
            {
                float px, py;
                Generator::project (v, c.tiltX, c.tiltY, c.perspective, px, py);
                expected.add (px * c.scale, py * c.scale);
            }
        const auto cubeBox = boxOf (generate (cube, c, 0.5, sr), 2400);
        r.check (std::abs (cubeBox.minX - expected.minX) < 0.004f && std::abs (cubeBox.maxX - expected.maxX) < 0.004f
                 && std::abs (cubeBox.minY - expected.minY) < 0.004f && std::abs (cubeBox.maxY - expected.maxY) < 0.004f,
                 "Generator: Würfel geneigt zeichnet genau den Rahmen seiner Ecken (" + boxText (cubeBox) + ", erwartet "
                     + boxText (expected) + ")");

        // Text: größte Ausdehnung waagrecht = Größe
        auto text = shapes::text ("FADERHAUS");
        Generator::Settings tg = g;
        const auto textBox = boxOf (generate (text, tg, 0.5, sr), 2400);
        r.check (! text.empty() && pbtest::near (textBox.maxX - textBox.minX, 1.6f, 0.01f) && textBox.maxY - textBox.minY < 0.6f,
                 "Generator: Text \"FADERHAUS\" füllt die Breite (" + boxText (textBox) + ")");

        // alle Formen endlich und im Bild
        OscilloscopeDsp::Settings defaults;
        Generator::Settings d = defaults.generator;
        bool allFinite = true;
        float peak = 0.0f;
        for (auto w : { shapes::cube(), shapes::pyramid(), shapes::sphere(), shapes::car(), text })
        {
            auto y = generate (w, d, 0.3, sr);
            allFinite = allFinite && pbtest::allFinite (y);
            peak = std::max (peak, pbtest::peak (y));
        }
        r.check (allFinite && peak <= 1.001f, "Figur: alle Formen ohne NaN/Inf und im Bild (Spitze " + pbtest::fmt (peak, 2) + ")");

        // Zeichenrate: die Figur wird 100-mal pro Sekunde abgefahren
        Generator::Settings p = g;
        p.drawRate = 100.0f;
        auto tone = generate (square, p, 1.0, sr);
        const float at100 = pbtest::magnitudeAt (tone, 100.0, sr, 0, 4800);
        const float at137 = pbtest::magnitudeAt (tone, 137.0, sr, 0, 4800);
        r.check (at100 > 0.3f && at137 < 0.02f, "Figur: wird 100-mal pro Sekunde gezeichnet");
    }

    //--- Figur folgt dem Klang (Audio bleibt unberührt) -----------------------------------------------------
    {
        auto runFigure = [&] (const pbtest::Buffer& input, std::vector<BeamSample>& beam, std::vector<float>& sizes,
                              std::vector<float>& angles, bool& unchanged)
        {
            OscilloscopeDsp dsp;
            dsp.prepare (sr, 512, 2);
            dsp.generator().setShape (shapes::cube());
            OscilloscopeDsp::Settings s;
            s.generatorOn = true;
            s.generator.spinY = 0.3f;
            s.generator.spinX = 0.05f;
            auto x = input;
            beam.assign ((size_t) x.getNumSamples(), {});
            for (int start = 0; start < x.getNumSamples(); start += 480)   // 10-ms-Blöcke
            {
                const int n = std::min (480, x.getNumSamples() - start);
                juce::AudioBuffer<float> view (x.getArrayOfWritePointers(), 2, start, n);
                dsp.process (view, s, {}, beam.data() + start);
                sizes.push_back (dsp.lastModulation().size);
                angles.push_back (dsp.generator().getAngleY());
            }
            unchanged = true;
            for (int ch = 0; ch < 2; ++ch)
                unchanged = unchanged && std::memcmp (input.getReadPointer (ch), x.getReadPointer (ch), sizeof (float) * (size_t) x.getNumSamples()) == 0;
        };

        // Nulltest: Figur an, Musik durch -> Ausgang bitgleich zum Eingang
        const auto song = music (3.0, sr);
        std::vector<BeamSample> beamSong, beamQuiet;
        std::vector<float> sizesSong, sizesQuiet, anglesSong, anglesQuiet;
        bool songUnchanged = false, quietUnchanged = false;
        runFigure (song, beamSong, sizesSong, anglesSong, songUnchanged);
        r.check (songUnchanged, "Figur an: Audio bitgleich (Nulltest), die Figur erzeugt keinen Ton");

        // Stille: Figur steht ruhig (keine Drehung, keine Größenänderung, gleicher Rahmen über die Zeit)
        runFigure (pbtest::silence (3.0, sr), beamQuiet, sizesQuiet, anglesQuiet, quietUnchanged);
        auto boxIn = [] (const std::vector<BeamSample>& b, int from, int to)
        {
            Box box;
            for (int i = from; i < to; ++i)
                box.add (b[(size_t) i].x, b[(size_t) i].y);
            return box;
        };
        const auto q1 = boxIn (beamQuiet, (int) (0.5 * sr), (int) (0.6 * sr)), q2 = boxIn (beamQuiet, (int) (2.8 * sr), (int) (2.9 * sr));
        const bool still = std::abs (q1.maxX - q2.maxX) < 1.0e-4f && std::abs (q1.minY - q2.minY) < 1.0e-4f
                           && anglesQuiet.back() == 0.0f && sizesQuiet.back() == 1.0f;
        r.check (still, "Stille: Figur steht ruhig (Rahmen gleich, keine Drehung, Größe 1)");

        // Musik: Figur dreht sich und pulsiert im Takt (Puls direkt nach jedem Kick, 120 BPM = alle 0,5 s)
        float onBeat = 0.0f, offBeat = 0.0f;
        int nOn = 0, nOff = 0;
        for (size_t k = 100; k < sizesSong.size(); ++k)   // ab 1 s
        {
            const double t = (double) k * 0.01, beat = std::fmod (t, 0.5);
            if (beat > 0.02 && beat < 0.08) { onBeat += sizesSong[k]; ++nOn; }
            if (beat > 0.35 && beat < 0.48) { offBeat += sizesSong[k]; ++nOff; }
        }
        onBeat /= (float) std::max (1, nOn);
        offBeat /= (float) std::max (1, nOff);
        r.check (onBeat > offBeat * 1.05f, "Musik: Figur pulsiert im Takt (Größe nach dem Kick " + pbtest::fmt (onBeat, 3)
                                               + ", vor dem nächsten " + pbtest::fmt (offBeat, 3) + ")");
        r.check (std::abs (anglesSong.back()) > 0.3f, "Musik: Figur dreht sich (Winkel " + pbtest::fmt (anglesSong.back(), 2) + " rad)");
        bool finite = true;
        for (auto& p : beamSong)
            finite = finite && std::isfinite (p.x) && std::isfinite (p.y) && std::abs (p.x) <= 8.0f;
        r.check (finite, "Musik: Strahl der Figur endlich, ohne NaN");
    }
    //--- Scope Link -----------------------------------------------------------------------------------------
    {
        using namespace fh::scopelink;
        Writer w;
        const bool opened = w.open();
        r.check (opened, "Scope Link: Platz im Shared Memory belegt (Slot " + juce::String (w.getSlot()) + ")");
        w.setIdentity (juce::String::fromUTF8 ("Bass Größe").toRawUTF8(), 0xff112233u);
        DisplayParams p;
        p.mode = 2;
        p.phosphor = 3;
        p.intensity = 0.77f;
        p.persistence = 0.5f;
        w.setParams (p);

        Reader rd;
        SlotInfo list[kMaxSlots];
        int n = rd.list (list, kMaxSlots);
        int idx = -1;
        for (int i = 0; i < n; ++i)
            if (list[i].token == w.getToken())
                idx = i;
        r.check (idx >= 0 && juce::String::fromUTF8 (list[idx].name) == juce::String::fromUTF8 ("Bass Größe")
                 && list[idx].colourArgb == 0xff112233u, "Scope Link: Leser findet die Instanz mit Name (UTF-8) und Farbe");

        Cursor cur;
        std::vector<BeamSample> got ((size_t) kRingSize);
        const int slot = idx >= 0 ? list[idx].slot : 0;
        rd.read (slot, cur, got.data(), kRingSize);   // Startpunkt
        std::vector<BeamSample> sent (10000);
        for (size_t i = 0; i < sent.size(); ++i)
            sent[i] = { (float) i * 1.0e-4f, -(float) i * 2.0e-4f, (i % 7) == 0 ? 0.0f : 1.0f };
        w.write (sent.data(), 4000);
        w.write (sent.data() + 4000, 6000);
        const int count = rd.read (slot, cur, got.data(), kRingSize);
        bool same = count == 10000;
        for (int i = 0; same && i < count; ++i)
            same = std::memcmp (&got[(size_t) i], &sent[(size_t) i], sizeof (BeamSample)) == 0;
        r.check (same, "Scope Link: 10000 Strahlpunkte kommen bitgleich und in Reihenfolge an");

        DisplayParams q;
        r.check (rd.readParams (slot, q) && std::memcmp (&q, &p, sizeof (DisplayParams)) == 0, "Scope Link: Anzeige-Parameter kommen an");

        // Überlauf: Leser zu langsam -> nur die neuesten kRingSize Punkte, keine alten/kaputten
        std::vector<BeamSample> big ((size_t) kRingSize * 3);
        for (size_t i = 0; i < big.size(); ++i)
            big[i] = { (float) i, 0.0f, 1.0f };
        for (size_t at = 0; at < big.size(); at += 1000)
            w.write (big.data() + at, (int) std::min<size_t> (1000, big.size() - at));
        const int c2 = rd.read (slot, cur, got.data(), kRingSize);
        r.check (c2 == kRingSize && got[0].x == (float) (big.size() - (size_t) kRingSize) && got[(size_t) c2 - 1].x == (float) (big.size() - 1)
                     && cur.dropped > 0,
                 "Scope Link: Überlauf liefert genau die neuesten Punkte und zählt verlorene");

        // zweiter Schreiber bekommt einen anderen Platz; Freigabe
        Writer w2;
        r.check (w2.open() && w2.getSlot() != w.getSlot(), "Scope Link: zweite Instanz bekommt einen eigenen Platz");
        w2.close();
        w.close();
        n = rd.list (list, kMaxSlots);
        bool gone = true;
        for (int i = 0; i < n; ++i)
            gone = gone && list[i].token != w.getToken();
        r.check (gone, "Scope Link: nach dem Schließen ist der Platz frei");
    }

    //--- Phosphor (Software) --------------------------------------------------------------------------------
    {
        PhosphorCpu cpu;
        cpu.setSize (300, 240);
        Look look;
        const auto p = makeDisplayParams (look, sr);
        Generator::Settings g;
        auto x = generate (shapes::cube(), g, 0.3, sr);
        BeamBuilder b;
        b.prepare (sr);
        std::vector<BeamSample> beam ((size_t) x.getNumSamples());
        b.process (x.getReadPointer (0), x.getReadPointer (1), x.getNumSamples(), {}, {}, beam.data());
        for (int at = 0; at + 800 <= (int) beam.size(); at += 800)
        {
            cpu.decay (1.0f / 60.0f, p);
            cpu.addBeam (beam.data() + at, 800, p);
        }
        auto img = cpu.render (p, 1);
        if (auto dump = juce::SystemStats::getEnvironmentVariable ("FH_OSC_DUMP", {}); dump.isNotEmpty())
        {
            juce::File f (dump);
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (img, out);
        }
        int brightGreen = 0;
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < img.getHeight(); ++y)
            for (int xx = 0; xx < img.getWidth(); ++xx)
            {
                auto c = bd.getPixelColour (xx, y);
                brightGreen += (c.getGreen() > 140 && c.getGreen() > c.getRed()) ? 1 : 0;
            }
        r.check (brightGreen > 500 && brightGreen < 300 * 240 / 3, "Phosphor: Würfel leuchtet grün auf dem Schirm (" + juce::String (brightGreen) + " Pixel)");
    }

    return r.finish();
}

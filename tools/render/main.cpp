// Spindeck - verification sous Linux : analyse BPM, moteur audio (lecture, cue, scratch MIDI), capture de l'interface.
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ColourPicker.h"
#include <cmath>
#include <iostream>

static void writeTestTrack (const juce::File& f, double bpm, double seconds, double phaseSec, float tone)
{
    const double sr = 44100.0;
    const int n = (int) (sr * seconds);
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    const double beat = 60.0 / bpm;
    juce::Random rnd (42);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const double tb = std::fmod (t - phaseSec + 1000 * beat, beat);
        double x = 0;
        if (tb < 0.25) x += 0.8 * std::exp (-tb * 18.0) * std::sin (2 * M_PI * (50.0 + 90.0 * std::exp (-tb * 40.0)) * tb);   // grosse caisse
        const double th = std::fmod (tb + beat * 0.5, beat);
        if (th < 0.05) x += 0.15 * std::exp (-th * 90.0) * (rnd.nextFloat() * 2 - 1);                                 // charleston
        x += 0.12 * std::sin (2 * M_PI * tone * t) * (0.6 + 0.4 * std::sin (2 * M_PI * t / (beat * 4)));              // nappe
        b.setSample (0, i, (float) x); b.setSample (1, i, (float) x);
    }
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 2, 16, {}, 0));
    if (w) { os.release(); w->writeFromAudioSampleBuffer (b, 0, n); }
}

extern int gLayout;
juce::Image spinRenderSpokeMap (const spin::Track& t, const juce::String& title);
void spinOpenDialEditor (juce::Component* from, int deck);
void spinDialSelect (juce::Component* from, int l, int k);
juce::Image spinRenderMenuPreview (const juce::String& title, const juce::String& sub, const juce::StringArray& items, int highlight);
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File out (argc > 1 ? argv[1] : "/tmp/spin");
    out.createDirectory();
    const auto music = out.getChildFile ("music");
    music.createDirectory();
    writeTestTrack (music.getChildFile ("Nine Hands - Groove 124.wav"), 124.0, 90.0, 0.37, 220.0f);
    writeTestTrack (music.getChildFile ("Test Artist - Beat 128.wav"), 128.0, 90.0, 0.12, 330.0f);
    writeTestTrack (music.getChildFile ("Crate Digger - Slow Jam 92.wav"), 92.0, 40.0, 0.0, 165.0f);
    {   // dossiers de samples de la bibliotheque SPOKES (editeur du disque)
        const auto sm = out.getChildFile ("samples");
        sm.getChildFile ("Scratch").createDirectory(); sm.getChildFile ("Drums").createDirectory();
        writeTestTrack (sm.getChildFile ("Scratch").getChildFile ("Ahh fresh.wav"), 100.0, 3.0, 0.0, 440.0f);
        writeTestTrack (sm.getChildFile ("Scratch").getChildFile ("Baby scratch tone.wav"), 100.0, 2.0, 0.0, 550.0f);
        writeTestTrack (sm.getChildFile ("Scratch").getChildFile ("Fresh fly.wav"), 100.0, 2.0, 0.0, 660.0f);
        writeTestTrack (sm.getChildFile ("Drums").getChildFile ("Kick 01.wav"), 100.0, 1.0, 0.0, 60.0f);
        writeTestTrack (sm.getChildFile ("Drums").getChildFile ("Snare 01.wav"), 100.0, 1.0, 0.0, 200.0f);
        auto pf = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("NINE HANDS").getChildFile ("Spindeck").getChildFile ("spokes_prefs.xml");
        pf.getParentDirectory().createDirectory();
        juce::XmlElement x ("SPOKESPREFS");
        x.createNewChildElement ("FOLDER")->setAttribute ("path", sm.getChildFile ("Scratch").getFullPathName());
        x.createNewChildElement ("FOLDER")->setAttribute ("path", sm.getChildFile ("Drums").getFullPathName());
        x.writeTo (pf);
    }

    // MIDI Learn par defaut : sauvegarde, rappel dans une nouvelle instance, priorite au projet
    {
        auto a = std::make_unique<SpinProcessor>();
        for (auto& c : a->ccMap) c = -1;
        a->ccMap[21] = spin::pXf; a->ccMap[22] = spin::pVolA;
        a->saveDefaultMapping();
        auto b = std::make_unique<SpinProcessor>();
        std::cout << "default midi learn: new instance has " << b->mappingCount() << " (expected 2), cc21->" << b->ccMap[21].load() << std::endl;
        juce::MemoryBlock st;
        b->ccMap[22] = -1; b->ccMap[30] = spin::pMaster;               // le projet a ses propres assignations
        b->getStateInformation (st);
        auto c = std::make_unique<SpinProcessor>();
        c->setStateInformation (st.getData(), (int) st.getSize());
        std::cout << "project mapping wins: " << c->mappingToString() << std::endl;
        a->clearDefaultMapping();
        auto d = std::make_unique<SpinProcessor>();
        std::cout << "after delete default: " << d->mappingCount() << " (expected 0)" << std::endl;
    }

    // niveaux : gain unite aux reglages par defaut, faders du controleur en butee = 0 dB, limiteur sans saturation
    {
        auto sine = [&] (const juce::File& f, float amp, float hz)
        {
            const int n = 44100 * 8; juce::AudioBuffer<float> b (2, n);
            for (int i = 0; i < n; ++i) { const float v = amp * (float) std::sin (2 * M_PI * hz * i / 44100.0); b.setSample (0, i, v); b.setSample (1, i, v); }
            f.deleteFile(); juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), 44100, 2, 24, {}, 0));
            if (w) { os.release(); w->writeFromAudioSampleBuffer (b, 0, n); }
        };
        const auto lv = out.getChildFile ("levels"); lv.createDirectory();
        sine (lv.getChildFile ("half.wav"), 0.5f, 441.0f);
        sine (lv.getChildFile ("hot.wav"), 0.99f, 441.0f);
        auto measure = [&] (const char* fa, const char* fb, std::vector<juce::MidiMessage> pre) -> float
        {
            auto p = std::make_unique<SpinProcessor>();
            p->prepareToPlay (44100.0, 256);
            p->loadFile (0, lv.getChildFile (fa));
            if (fb) p->loadFile (1, lv.getChildFile (fb));
            auto* m = juce::MessageManager::getInstance();
            for (int i = 0; i < 400 && (p->track (0) == nullptr || (fb && p->track (1) == nullptr)); ++i) m->runDispatchLoopUntil (20);
            juce::AudioBuffer<float> bb (2, 256); juce::MidiBuffer mb;
            for (auto& e : pre) mb.addEvent (e, 0);
            mb.addEvent (juce::MidiMessage::noteOn (1, 0x4A, (juce::uint8) 127), 1);
            if (fb) mb.addEvent (juce::MidiMessage::noteOn (1, 0x4C, (juce::uint8) 127), 1);
            float pk = 0;
            for (int k = 0; k < 600; ++k)
            {
                p->processBlock (bb, mb); mb.clear();
                if (k > 200) pk = std::max (pk, bb.getMagnitude (0, 0, 256));
            }
            return pk;
        };
        auto cc = [] (int n, int v) { return juce::MidiMessage::controllerEvent (1, n, v); };
        std::cout << "levels: half sine default -> " << measure ("half.wav", nullptr, {}) << " (expected 0.5)" << std::endl;
        std::cout << "levels: half sine, Discover faders+master at max -> "
                  << measure ("half.wav", nullptr, { cc (0x08, 127), cc (0x17, 127) }) << " (expected 0.5)" << std::endl;
        std::cout << "levels: 0.99 sine -> " << measure ("hot.wav", nullptr, {}) << " (limited <= 0.966)" << std::endl;
        std::cout << "levels: two 0.99 sines at centre -> " << measure ("hot.wav", "hot.wav", {}) << " (<= 0.966)" << std::endl;
        // ancien projet : volume enregistre a 0,8 (0 dB d'avant) -> 1,0 maintenant
        auto p = std::make_unique<SpinProcessor>();
        juce::MemoryBlock st; p->getStateInformation (st);
        auto xml = juce::AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
        xml->removeAttribute ("unityFaders");
        for (auto* c : xml->getChildIterator()) if (c->getStringAttribute ("id") == "volA") c->setAttribute ("value", 0.8);
        juce::AudioProcessor::copyXmlToBinary (*xml, st);
        auto q = std::make_unique<SpinProcessor>(); q->setStateInformation (st.getData(), (int) st.getSize());
        std::cout << "levels: old project volA 0.8 -> " << q->apvts.getRawParameterValue ("volA")->load() << " (expected 1)" << std::endl;
    }

    auto proc = std::make_unique<SpinProcessor>();
    proc->setLibraryFolder (music);
    proc->prepareToPlay (44100.0, 256);
    auto* mm = juce::MessageManager::getInstance();
    for (int i = 0; i < 100 && proc->library.size() < 3; ++i) mm->runDispatchLoopUntil (30);
    std::cout << "library: " << proc->library.size() << " tracks" << std::endl;

    proc->loadFile (0, music.getChildFile ("Nine Hands - Groove 124.wav"));
    for (int i = 0; i < 400 && (proc->track (0) == nullptr); ++i) mm->runDispatchLoopUntil (30);
    proc->loadFile (1, music.getChildFile ("Test Artist - Beat 128.wav"));
    for (int i = 0; i < 400 && (proc->track (1) == nullptr); ++i) mm->runDispatchLoopUntil (30);
    for (int d = 0; d < 2; ++d)
        if (auto t = proc->track (d))
            std::cout << "deck " << d << ": bpm=" << t->bpm << " firstBeat=" << t->firstBeat / t->sampleRate << " s  cue=" << t->initialCue << std::endl;

    // --- moteur audio : PLAY A + B via les notes de la Discover DJ, puis sync, scratch
    juce::AudioBuffer<float> buf (2, 256);
    juce::MidiBuffer midi;
    double maxAbs = 0, sum = 0; long long cnt = 0; bool bad = false;
    double worstMs = 0;
    auto run = [&] (int blocks, std::vector<juce::MidiMessage> msgs = {})
    {
        for (int b = 0; b < blocks; ++b)
        {
            midi.clear();
            if (b == 0) for (auto& m : msgs) midi.addEvent (m, 10);
            const auto t0 = juce::Time::getHighResolutionTicks();
            proc->processBlock (buf, midi);
            const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
            worstMs = std::max (worstMs, ms);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 256; ++i)
                {
                    const float v = buf.getSample (c, i);
                    if (! std::isfinite (v)) bad = true;
                    maxAbs = std::max (maxAbs, (double) std::abs (v)); sum += v * v; ++cnt;
                }
            if ((b & 31) == 0) mm->runDispatchLoopUntil (1);
        }
    };
    run (1, { juce::MidiMessage::noteOn (1, 0x4A, (juce::uint8) 127) });            // play A
    run (400);
    std::cout << "A playing=" << proc->view[0].playing.load() << " pos=" << proc->view[0].pos.load() / 44100.0 << " s" << std::endl;
    run (1, { juce::MidiMessage::noteOn (1, 0x4C, (juce::uint8) 127) });            // play B
    run (200);
    run (1, { juce::MidiMessage::noteOn (1, 0x47, (juce::uint8) 127), juce::MidiMessage::noteOn (1, 0x47, (juce::uint8) 0) });   // sync B
    run (100);
    std::cout << "B rate after sync=" << proc->view[1].rate.load() << " (expected " << 124.0 / 128.0 << ")" << std::endl;

    // scratch : mode scratch, toucher A, ticks avant/arriere
    run (1, { juce::MidiMessage::noteOn (1, 0x48, (juce::uint8) 127) });
    run (1, { juce::MidiMessage::noteOn (1, 0x4D, (juce::uint8) 127) });
    const double p0 = proc->view[0].pos.load();
    for (int k = 0; k < 40; ++k) run (1, { juce::MidiMessage::controllerEvent (1, 0x19, 6) });
    run (20);
    const double p1 = proc->view[0].pos.load();
    for (int k = 0; k < 40; ++k) run (1, { juce::MidiMessage::controllerEvent (1, 0x19, 0x7A) });
    run (20);
    const double p2 = proc->view[0].pos.load();
    run (1, { juce::MidiMessage::noteOn (1, 0x4D, (juce::uint8) 0) });
    run (60);
    std::cout << "scratch: forward " << (p1 - p0) / 44100.0 << " s, back " << (p2 - p1) / 44100.0 << " s, playing after release="
              << proc->view[0].playing.load() << " scratching=" << proc->view[0].scratching.load() << std::endl;

    // cue A (a l'arret)
    run (1, { juce::MidiMessage::noteOn (1, 0x3B, (juce::uint8) 127) });
    run (40);
    std::cout << "cue while playing -> playing=" << proc->view[0].playing.load() << " pos=" << proc->view[0].pos.load() << " cue=" << proc->view[0].cue.load() << std::endl;
    run (1, { juce::MidiMessage::noteOn (1, 0x3B, (juce::uint8) 0), juce::MidiMessage::controllerEvent (1, 0x0A, 30) });
    run (200);
    mm->runDispatchLoopUntil (50);
    {   // les deux platines a l'arret : le master doit etre silencieux
        run (1, { juce::MidiMessage::noteOn (1, 0x4C, (juce::uint8) 127) });   // stop B
        run (300);
        maxAbs = 0; run (50);
        std::cout << "stopped decks: master peak=" << maxAbs << " (expected 0)" << std::endl;
    }
    std::cout << "crossfader param=" << proc->apvts.getRawParameterValue ("xfader")->load() << std::endl;
    std::cout << "audio: peak=" << maxAbs << " rms=" << std::sqrt (sum / std::max (1LL, cnt)) << " nan=" << bad
              << " worst block=" << worstMs << " ms (budget 5.8 ms)" << std::endl;

    // --- capture de l'interface (platines en lecture)
    run (1, { juce::MidiMessage::noteOn (1, 0x4A, (juce::uint8) 127) });
    run (300);
    proc->post (0, spin::cmdScratchMode, 0.0);
    run (2);
    for (int theme = 0; theme < 4; ++theme)
    {
        proc->theme = theme;
        proc->libraryToggle = false;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        for (int i = 0; i < 12; ++i) { run (4); mm->runDispatchLoopUntil (40); }
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        auto f = out.getChildFile ("ui_theme_" + juce::String (theme) + ".png");
        f.deleteFile();
        if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        // gros plan de la platine A en 2x
        auto zoom = ed->createComponentSnapshot ({ 0, 210, 520, 380 }, true, 2.0f);
        auto fz = out.getChildFile ("deck_zoom_" + juce::String (theme) + ".png");
        fz.deleteFile();
        if (auto os = fz.createOutputStream()) png.writeImageToStream (zoom, *os);
        auto armz = ed->createComponentSnapshot ({ 260, 300, 190, 230 }, true, 4.0f);
        auto fa = out.getChildFile ("arm_zoom_" + juce::String (theme) + ".png");
        fa.deleteFile();
        if (auto os = fa.createOutputStream()) png.writeImageToStream (armz, *os);
    }
    // maquettes : 4 dispositions avec platines agrandies
    for (int v = 2; v <= 2; ++v)
    {
        gLayout = v;
        proc->theme = 0;
        proc->libraryToggle = false;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        for (int i = 0; i < 12; ++i) { run (4); mm->runDispatchLoopUntil (40); }
        juce::PNGImageFormat png;
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto f = out.getChildFile ("layout_" + juce::String (v) + ".png");
        f.deleteFile();
        if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        if (v == 2)
        {
            proc->libraryToggle = true;
            for (int i = 0; i < 6; ++i) { run (2); mm->runDispatchLoopUntil (40); }
            auto li = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            auto fl = out.getChildFile ("layout_library.png");
            fl.deleteFile();
            if (auto os = fl.createOutputStream()) png.writeImageToStream (li, *os);
            proc->libraryToggle = false;
        }
    }
    gLayout = 2;

    // --- SPOKES : outils de scratch facon SpokeBank
    {
        auto snd = out.getChildFile ("sounds"); snd.createDirectory();
        auto mk = [&] (const juce::String& name, double sec, float f0, bool noise)
        {
            juce::AudioBuffer<float> b (2, (int) (sec * 44100) + 4410);
            b.clear();
            juce::Random rnd (7);
            for (int i = 4410; i < b.getNumSamples(); ++i)        // 0,1 s de silence en tete (retire par TRIM)
            {
                const double t = (i - 4410) / 44100.0;
                // sons proches de vrais samples : syllabes, vibrato, attaques
                const double syl = 0.55 + 0.45 * std::sin (2 * M_PI * (noise ? 9.0 : 5.5) * t);
                const float env = (float) (std::exp (-t * (noise ? 4.0 : 1.2)) * (1.0 - std::exp (-t * 300.0)) * syl);
                const double vib = f0 * (1.0 + 0.01 * std::sin (2 * M_PI * 6.0 * t));
                float v = noise ? (rnd.nextFloat() * 2 - 1) * 0.6f * env
                                : (float) ((std::sin (2 * M_PI * vib * t) + 0.5 * std::sin (4 * M_PI * vib * t) + 0.25 * std::sin (6 * M_PI * vib * t)) * 0.4 * env);
                if (! noise && f0 < 100) v = (float) (std::sin (2 * M_PI * (f0 + 150 * std::exp (-t * 30)) * t) * std::exp (-t * 18) * 0.9);   // kick
                b.setSample (0, i, v); b.setSample (1, i, v);
            }
            auto f = snd.getChildFile (name + ".wav"); f.deleteFile();
            std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
            juce::WavAudioFormat wf;
            auto w = wf.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (2).withBitsPerSample (16));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            return f.getFullPathName();
        };
        const auto ahh = mk ("Ahh", 0.45, 440, false), fresh = mk ("Fresh", 0.30, 0, true), kick = mk ("Kick", 0.12, 60, false),
                   horn = mk ("Horn stab", 0.9, 330, false), pad = mk ("Long pad", 2.6, 220, false);

        // arret des platines
        for (int d = 0; d < 2; ++d) if (proc->view[d].playing.load()) { proc->post (d, spin::cmdPlay); }
        run (40);
        auto& A = proc->spokes[0];
        A = {}; A.mode = 0; A.spokes = 12; A.lanes = 3; A.offsetDeg = 30; A.master = 2;
        A.set (0, 0, ahh); A.set (0, 3, fresh); A.set (0, 6, ahh); A.set (0, 9, kick);
        A.set (1, 0, horn); A.set (1, 6, fresh);
        A.set (2, 0, pad); A.set (2, 8, kick);
        proc->buildSpokes (0);
        for (int i = 0; i < 400 && ! proc->isSpokeTrack (0); ++i) { mm->runDispatchLoopUntil (30); }
        run (2);
        auto t = proc->track (0);
        const double turn = t ? t->turnFrames : 0;
        std::cout << "spokes ABS: built=" << (t != nullptr) << " frames=" << (t ? t->numFrames : 0) << " turn=" << turn
                  << " report=" << proc->spokeReport (0) << std::endl;
        // lecture 5 s : la tete reste dans l'anneau 1
        proc->post (0, spin::cmdPlay); run (2);
        double mn = 1e18, mx = -1;
        for (int b = 0; b < 860; ++b) { run (1); const double p = proc->view[0].pos.load(); mn = std::min (mn, p); mx = std::max (mx, p); }
        std::cout << "ABS ring1 5 s: pos range " << mn << " .. " << mx << " (turn " << turn << ") ok=" << (mn >= 0 && mx < turn) << std::endl;
        // RING + (bouton PITCH +) : anneau 2, meme phase
        const double before = std::fmod (proc->view[0].pos.load(), turn);
        proc->post (0, spin::cmdPitchUp); run (3);
        const double after = proc->view[0].pos.load();
        std::cout << "ring+ : lane=" << proc->view[0].lane.load() << " pos=" << after << " in ring2=" << (after >= turn && after < 2 * turn)
                  << " phase drift=" << (std::fmod (after, turn) - before) / 44.1 << " ms" << std::endl;
        mn = 1e18; mx = -1;
        for (int b = 0; b < 600; ++b) { run (1); const double p = proc->view[0].pos.load(); mn = std::min (mn, p); mx = std::max (mx, p); }
        std::cout << "ABS ring2: " << mn << " .. " << mx << " ok=" << (mn >= turn && mx < 2 * turn) << std::endl;
        // scratch arriere au jog : jamais hors de l'anneau
        proc->post (0, spin::cmdTouchDown);
        for (int k = 0; k < 60; ++k) { proc->post (0, spin::cmdTicks, -20.0); run (2); }
        mn = 1e18; mx = -1;
        for (int b = 0; b < 100; ++b) { run (1); const double p = proc->view[0].pos.load(); mn = std::min (mn, p); mx = std::max (mx, p); }
        proc->post (0, spin::cmdTouchUp); run (2);
        std::cout << "ABS scratch back: " << mn << " .. " << mx << " ok=" << (mn >= turn && mx < 2 * turn) << std::endl;

        // REL sur la platine B
        auto& B = proc->spokes[1];
        B = {}; B.mode = 1; B.spokes = 8; B.lanes = 6; B.offsetDeg = 0;
        B.set (0, 0, ahh); B.set (0, 4, fresh); B.set (1, 0, horn); B.set (2, 0, kick); B.set (2, 2, kick); B.set (2, 4, ahh);
        B.set (3, 0, pad); B.set (5, 0, fresh);
        proc->buildSpokes (1);
        for (int i = 0; i < 400 && ! proc->isSpokeTrack (1); ++i) { mm->runDispatchLoopUntil (30); }
        run (2);
        auto tb = proc->track (1);
        std::cout << "spokes REL: frames=" << (tb ? tb->numFrames : 0) << " (6 turns = " << 6 * 79380 << ") " << proc->spokeReport (1) << std::endl;
        proc->post (1, spin::cmdPlay); run (2);
        proc->post (1, spin::cmdLaneSet, 3); run (4);
        std::cout << "REL jump turn 4: lane=" << proc->view[1].lane.load() << " pos=" << proc->view[1].pos.load() / 79380.0 << " turns" << std::endl;
        proc->post (1, spin::cmdPitchDown); run (4);
        std::cout << "REL turn - : lane=" << proc->view[1].lane.load() << std::endl;
        run (200);

        // export .wav + carte
        auto r = proc->spokeResult (0);
        auto wav = out.getChildFile ("spokes_abs.wav");
        const bool ok = r && spin::exportSpokesWav (proc->spokes[0], *r, wav);
        std::unique_ptr<juce::AudioFormatReader> rd (proc->audioFormats().createReaderFor (wav));
        std::cout << "export wav ok=" << ok << " length=" << (rd ? rd->lengthInSamples / 44100.0 : 0) << " s (3 rings x 16 turns = " << 3 * 16 * 1.8 << ")" << std::endl;
        juce::PNGImageFormat png;
        for (int d = 0; d < 2; ++d)
        {
            auto img = spinRenderSpokeMap (*proc->track (d), d == 0 ? "Spokes ABS demo" : "Spokes REL routine");
            auto f = out.getChildFile (d == 0 ? "spokes_map_abs.png" : "spokes_map_rel.png"); f.deleteFile();
            if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        }

        // reglage sur le disque pendant la lecture : la platine continue a la meme place
        {
            const double before = proc->view[0].pos.load();
            const bool wasPlaying = proc->view[0].playing.load();
            const int id0 = proc->track (0)->id;
            proc->spokes[0].setLength (0, 0, 1.5f, false);       // Ahh coupe a 1,5 rayon
            proc->spokes[0].setLength (0, 6, 5.0f, true);        // Ahh etire sur 5 rayons
            proc->buildSpokes (0, true);
            for (int i = 0; i < 400 && proc->track (0)->id == id0; ++i) { run (1); mm->runDispatchLoopUntil (5); }
            run (2);
            auto t2 = proc->track (0);
            std::cout << "hot rebuild: playing " << wasPlaying << "->" << proc->view[0].playing.load() << " pos " << before << " -> " << proc->view[0].pos.load()
                      << "  spans " << t2->spokeSpan[0] << " / " << t2->spokeSpan[6] << " (1.5 / 5)" << std::endl;
            // bras pose sur l'anneau 3, meme angle
            const double ph = std::fmod (proc->view[0].pos.load(), turn);
            proc->post (0, spin::cmdLaneDrop, 2); run (3);
            std::cout << "arm drop ring 3: lane=" << proc->view[0].lane.load() << " phase " << ph << " -> " << std::fmod (proc->view[0].pos.load(), turn) << std::endl;
            proc->post (1, spin::cmdLaneDrop, 4); run (4);
            std::cout << "REL arm drop turn 5: lane=" << proc->view[1].lane.load() << std::endl;
            proc->post (0, spin::cmdLaneDrop, 1); run (3);
        }

        // chops pris dans un morceau complet, deplacement d'un son, vinyle enregistre puis rouvert
        {
            const auto full = music.getChildFile ("Nine Hands - Groove 124.wav").getFullPathName();
            auto& P = proc->spokes[0];
            P.setChop (0, 4, full, 10.0, 10.35, "Groove 0:10.0");
            P.setChop (2, 3, full, 21.5, 21.8, "Groove 0:21.5");
            const bool mv = P.move (0, 9, 1, 9, false);                 // Kick : anneau 1 -> anneau 2
            proc->spokeResult (0);
            proc->buildSpokes (0, true);
            const int id0 = proc->track (0)->id;
            for (int i = 0; i < 400 && proc->track (0)->id == id0; ++i) { run (1); mm->runDispatchLoopUntil (5); }
            auto t3 = proc->track (0);
            std::cout << "chops: move=" << mv << " R1/5 '" << t3->spokeNames[4] << "' span " << t3->spokeNames.size() << " kick now R2/10 '" << t3->spokeNames[12 + 9] << "'" << std::endl;
            auto vf = out.getChildFile ("test.spokes");
            const bool sv = spin::saveSpokesFile (P, vf);
            spin::SpokeProject back;
            const bool ld = spin::loadSpokesFile (back, vf);
            const auto* c = back.find (2, 3);
            std::cout << "vinyl file: save=" << sv << " load=" << ld << " slots=" << back.slots.size() << "/" << P.slots.size()
                      << " chop " << (c ? c->startSec : -1) << "-" << (c ? c->endSec : -1) << " len " << (P.find (0, 0) ? P.find (0, 0)->lengthSpokes : -1) << std::endl;
            proc->chopSource = juce::File (full);

            // pads (banque A), decoupe auto, separation grossiere
            for (int i = 0; i < 6; ++i)
            {
                spin::SpokePad pd; pd.path = full; pd.startSec = 30.0 + i * 0.4838; pd.endSec = pd.startSec + 0.3; pd.label = "Groove cut " + juce::String (i + 1);
                pd.stems = i == 5 ? 4 : 0;
                P.pads[0].push_back (pd);
            }
            spin::SpokePad whole; whole.path = ahh; whole.label = "Ahh"; P.pads[1].push_back (whole);
            {
                std::unique_ptr<juce::AudioFormatReader> rd (proc->audioFormats().createReaderFor (juce::File (full)));
                juce::AudioBuffer<float> b (2, 44100 * 4);
                rd->read (&b, 0, b.getNumSamples(), 44100 * 10, true, true);
                std::vector<float> pk;
                for (int i = 0; i < b.getNumSamples(); i += 256) pk.push_back (b.getMagnitude (0, i, 256));
                const auto on = spin::autoCutOnsets (pk, 256.0 / 44100.0);
                juce::AudioBuffer<float> c; c.makeCopyOf (b);
                spin::applyStems (c, 44100.0, 7);
                juce::AudioBuffer<float> lowOff; lowOff.makeCopyOf (b);
                spin::applyStems (lowOff, 44100.0, 4);
                std::cout << "auto-cut: " << on.size() << " onsets in 4 s at 124 BPM (about 8 beats)  stems all-muted rms=" << c.getRMSLevel (0, 0, c.getNumSamples())
                          << " / " << b.getRMSLevel (0, 0, b.getNumSamples()) << "  low-muted rms=" << lowOff.getRMSLevel (0, 0, lowOff.getNumSamples()) << std::endl;
            }
            spin::saveSpokesFile (P, vf);
            spin::SpokeProject back2; spin::loadSpokesFile (back2, vf);
            std::cout << "pads saved: A=" << back2.pads[0].size() << " B=" << back2.pads[1].size() << " stems=" << back2.pads[0][5].stems << std::endl;
        }

        // banques de vinyles : deux vinyles enregistres dans la banque 1
        {
            auto vd = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("NINE HANDS").getChildFile ("Spindeck").getChildFile ("Vinyls");
            vd.createDirectory();
            spin::saveSpokesFile (proc->spokes[0], vd.getChildFile ("Baby scratch kit.spokes"));
            spin::saveSpokesFile (proc->spokes[1], vd.getChildFile ("Battle routine 1.spokes"));
            juce::XmlElement x ("VINYLBANKS");
            auto* e1 = x.createNewChildElement ("SLOT"); e1->setAttribute ("i", 0); e1->setAttribute ("name", "Baby scratch kit"); e1->setAttribute ("file", vd.getChildFile ("Baby scratch kit.spokes").getFullPathName());
            auto* e2 = x.createNewChildElement ("SLOT"); e2->setAttribute ("i", 1); e2->setAttribute ("name", "Battle routine 1"); e2->setAttribute ("file", vd.getChildFile ("Battle routine 1.spokes").getFullPathName());
            x.writeTo (vd.getChildFile ("banks.xml"));
            proc->vinylFile[0] = vd.getChildFile ("Baby scratch kit.spokes").getFullPathName();
        }

        // interface : platines SPOKES puis panneau
        proc->theme = 0;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        for (int i = 0; i < 10; ++i) { run (4); mm->runDispatchLoopUntil (40); }
        auto snap = [&] (const juce::String& n, juce::Rectangle<int> r, float sc)
        {
            auto img = ed->createComponentSnapshot (r, true, sc);
            auto f = out.getChildFile (n); f.deleteFile();
            if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        };
        // etiquette personnalisee (platine B) : titre, couleur, image importee
        {
            juce::Image pic (juce::Image::RGB, 400, 400, true);
            { juce::Graphics pg (pic); juce::ColourGradient gr (juce::Colour (0xff6a00ff), 0, 0, juce::Colour (0xffff3d7f), 400, 400, false); pg.setGradientFill (gr); pg.fillAll();
              pg.setColour (juce::Colours::white.withAlpha (0.25f)); for (int i = 0; i < 12; ++i) pg.drawEllipse (200 - i * 16.0f, 200 - i * 16.0f, i * 32.0f, i * 32.0f, 3.0f); }
            auto pf = out.getChildFile ("label_pic.png"); pf.deleteFile();
            if (auto os = pf.createOutputStream()) png.writeImageToStream (pic, *os);
            proc->labels[1].title = "MY BATTLE"; proc->labels[1].sub = "DJ WIGA"; proc->labels[1].side = "SIDE B"; proc->labels[1].image = pf.getFullPathName();
            proc->labels[0].colour = 0xffe8e2d0; proc->labels[0].title = "SCRATCH TOOL";
            ++proc->labelVersion;
            for (int i = 0; i < 6; ++i) { run (2); mm->runDispatchLoopUntil (40); }
            snap ("label_custom.png", ed->getLocalBounds(), 1.0f);
            auto mimg = spinRenderMenuPreview ("Groove cut 1", "Pad, bank A", { "Rename...", "-", "Move to bank B", "Move to bank C", "Move to bank D", "-", "Delete pad", "Clear bank" }, 0);
            auto mf = out.getChildFile ("menu_pad.png"); mf.deleteFile();
            if (auto os = mf.createOutputStream()) png.writeImageToStream (mimg, *os);
            auto limg = spinRenderMenuPreview ("Label", "Deck B", { "Title...  (MY BATTLE)", "Subtitle...  (DJ WIGA)", "Side...  (SIDE B)", "Speed...  (33 1/3 RPM)", "Hide text", "-", "Label colour...", "!Deck colour (default)", "-", "Import image...", "Remove image", "-", "Reset label" }, 9);
            auto lf = out.getChildFile ("menu_label.png"); lf.deleteFile();
            if (auto os = lf.createOutputStream()) png.writeImageToStream (limg, *os);
        }
        snap ("spokes_decks.png", ed->getLocalBounds(), 1.0f);
        snap ("spokes_deck_zoom.png", { 12, 300, 640, 600 }, 2.0f);
        snap ("vinyl_banks.png", { 664, 600, 272, 300 }, 2.0f);
        snap ("lift_zoom.png", { 380, 560, 230, 200 }, 4.0f);
        proc->spokesToggle = true;
        for (int i = 0; i < 6; ++i) { run (2); mm->runDispatchLoopUntil (40); }
        snap ("spokes_panel.png", ed->getLocalBounds(), 1.0f);
        proc->spokesDeck = 1;
        for (int i = 0; i < 6; ++i) { run (2); mm->runDispatchLoopUntil (40); }
        snap ("spokes_panel_rel.png", ed->getLocalBounds(), 1.0f);
        proc->spokesToggle = false; proc->spokesDeck = 0;
        {   // editeur du disque (double-clic sur la platine A)
            juce::Component* leaf = ed.get();
            while (leaf->getNumChildComponents() > 0) leaf = leaf->getChildComponent (0);
            // vinyle nomme, centre colore, sons colores ; un son de la bibliotheque se lit dans CHOP
            proc->spokes[0].name = "Baby scratch kit";
            proc->spokes[0].labelColour = 0xffd55e00;
            if (! proc->spokes[0].slots.empty()) proc->spokes[0].slots[0].colour = 0xfff0e442;
            if (proc->spokes[0].slots.size() > 1) proc->spokes[0].slots[1].colour = 0xffcc79a7;
            if (! proc->spokes[0].pads[0].empty()) proc->spokes[0].pads[0][0].colour = 0xfff0e442;
            proc->applyVinylLabel (0);
            spin::saveSpokesFile (proc->spokes[0], juce::File (proc->vinylFile[0].isNotEmpty() ? proc->vinylFile[0] : juce::String ("/tmp/x.spokes")));
            proc->buildSpokes (0, true);
            spinOpenDialEditor (leaf, 0);
            proc->previewRegion (proc->chopSource, 30.0, 90.0);
            for (int i = 0; i < 30; ++i) { run (4); mm->runDispatchLoopUntil (40); }
            snap ("dial_editor.png", ed->getLocalBounds(), 1.0f);
            snap ("inspector_empty.png", { 1316, 532, 270, 358 }, 2.0f);
            {
                const auto& sl = proc->spokes[0].slots[1];
                spinDialSelect (leaf, sl.lane, sl.spoke);
                if (sl.isChop()) proc->previewRegion (juce::File (sl.path), sl.startSec, sl.endSec); else proc->startPreview (juce::File (sl.path));
                for (int i = 0; i < 4; ++i) { run (1); mm->runDispatchLoopUntil (40); }
                snap ("inspector_sound.png", { 1316, 532, 270, 358 }, 2.0f);
                snap ("dial_editor_sel.png", ed->getLocalBounds(), 1.0f);
            }
            std::cout << "preview file " << proc->previewFile().getFileName() << " chop " << proc->chopSource.getFileName() << " active " << (int) proc->isPreviewing() << std::endl;
            std::cout << "preview pos " << proc->previewPosSec.load() << " playing " << proc->previewPlaying.load() << std::endl;
            spinOpenDialEditor (leaf, 1);
            for (int i = 0; i < 6; ++i) { run (2); mm->runDispatchLoopUntil (40); }
            snap ("dial_editor_rel.png", ed->getLocalBounds(), 1.0f);
            if (auto* k = juce::Component::getCurrentlyFocusedComponent()) k->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        }
        for (int i = 0; i < 4; ++i) { run (2); mm->runDispatchLoopUntil (40); }

        // projet sauvegarde puis rouvert : la piste SPOKES est reconstruite
        juce::MemoryBlock st;
        proc->getStateInformation (st);
        auto q = std::make_unique<SpinProcessor>();
        q->prepareToPlay (44100.0, 256);
        q->setStateInformation (st.getData(), (int) st.getSize());
        for (int i = 0; i < 400 && ! (q->isSpokeTrack (0) && q->isSpokeTrack (1)); ++i) mm->runDispatchLoopUntil (30);
        std::cout << "state restore: A spokes=" << q->isSpokeTrack (0) << " slots=" << q->spokes[0].slots.size()
                  << "  B spokes=" << q->isSpokeTrack (1) << " mode=" << q->spokes[1].mode << std::endl;
    }

    // animation : 36 images de la platine A en lecture (1/30 s entre deux images)
    {
        proc->theme = 0;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        for (int i = 0; i < 8; ++i) { run (4); mm->runDispatchLoopUntil (40); }
        double worst = 0;
        for (int fr = 0; fr < 36; ++fr)
        {
            run (6);
            mm->runDispatchLoopUntil (5);
            const auto t0 = juce::Time::getHighResolutionTicks();
            auto img = ed->createComponentSnapshot ({ 70, 300, 300, 240 }, true, 2.0f);
            worst = std::max (worst, juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0);
            juce::PNGImageFormat png;
            auto f = out.getChildFile ("anim_" + juce::String (fr).paddedLeft ('0', 2) + ".png");
            f.deleteFile();
            if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        }
        std::cout << "platter frame (2x) worst " << worst << " ms" << std::endl;
    }
    // icone du mode scratch (main pleine)
    {
        proc->theme = 0;
        proc->post (0, spin::cmdScratchMode, 1.0);
        run (4);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        for (int i = 0; i < 6; ++i) { run (2); mm->runDispatchLoopUntil (40); }
        juce::PNGImageFormat png;
        auto img = ed->createComponentSnapshot ({ 70, 360, 330, 270 }, true, 2.0f);
        auto f = out.getChildFile ("icon_final.png");
        f.deleteFile();
        if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        auto full = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto ff = out.getChildFile ("ui_final.png");
        ff.deleteFile();
        if (auto os = ff.createOutputStream()) png.writeImageToStream (full, *os);
        // captures 2x pour la notice : interface en mode scratch, puis bibliotheque agrandie
        auto big = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        auto fb = out.getChildFile ("manual_ui_2x.png");
        fb.deleteFile();
        if (auto os = fb.createOutputStream()) png.writeImageToStream (big, *os);
        proc->post (0, spin::cmdScratchMode, 0.0);
        proc->libraryToggle = true;
        for (int i = 0; i < 6; ++i) { run (2); mm->runDispatchLoopUntil (40); }
        auto lib = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto fl = out.getChildFile ("manual_library.png");
        fl.deleteFile();
        if (auto os = fl.createOutputStream()) png.writeImageToStream (lib, *os);
        proc->libraryToggle = false;
    }
    // fin de morceau : le bras retourne au repos
    {
        proc->theme = 0;
        proc->post (0, spin::cmdScratchMode, 0.0);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        if (! proc->view[0].playing.load()) run (1, { juce::MidiMessage::noteOn (1, 0x4A, (juce::uint8) 127) });
        proc->post (0, spin::cmdSeekNorm, 0.993);
        for (int i = 0; i < 4; ++i) { run (4); mm->runDispatchLoopUntil (35); }
        const auto tStart = juce::Time::getMillisecondCounterHiRes();
        for (int fr = 0; fr < 160; ++fr)                         // ~1 image d'interface (30 Hz) par capture : GIF en temps reel
        {
            run (6);
            mm->runDispatchLoopUntil (34);
            auto img = ed->createComponentSnapshot ({ 70, 360, 330, 270 }, true, 1.5f);
            juce::PNGImageFormat png;
            auto f = out.getChildFile ("end_" + juce::String (fr).paddedLeft ('0', 2) + ".png");
            f.deleteFile();
            if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        }
        std::cout << "end: playing=" << proc->view[0].playing.load() << " frame_ms=" << (juce::Time::getMillisecondCounterHiRes() - tStart) / 160.0 << std::endl;
    }
    // souris sur la forme d'onde defilante de la platine A : clic puis glisser
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        for (int i = 0; i < 4; ++i) { run (2); mm->runDispatchLoopUntil (30); }
        if (proc->view[0].playing.load()) run (1, { juce::MidiMessage::noteOn (1, 0x4A, (juce::uint8) 127) });
        proc->post (0, spin::cmdSeekNorm, 0.5);
        run (40);
        ed->setVisible (true);
        auto* lane = ed->getComponentAt (400, 100);
        if (lane == nullptr) { std::cout << "lane not found" << std::endl; return 1; }
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        auto ev = [&] (float x, float y, bool drag)
        {
            return juce::MouseEvent (src, { x, y }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                     lane, lane, juce::Time::getCurrentTime(), { 1200.0f, 40.0f }, juce::Time::getCurrentTime(), 1, drag);
        };
        const double p0 = proc->view[0].pos.load();
        // clic simple a droite de la tete de lecture (centre de la voie)
        const float cx = lane->getWidth() * 0.5f;
        lane->mouseDown (ev (cx + 200.0f, 40.0f, false)); lane->mouseUp (ev (cx + 200.0f, 40.0f, false));
        run (40);
        const double p1 = proc->view[0].pos.load();
        // glisser de 300 px vers la droite : retour en arriere
        lane->mouseDown (ev (cx, 40.0f, false));
        for (int k = 1; k <= 10; ++k) { lane->mouseDrag (ev (cx + 30.0f * k, 40.0f, true)); run (4); }
        lane->mouseUp (ev (cx + 300.0f, 40.0f, true));
        run (40);
        const double p2 = proc->view[0].pos.load();
        const double fpp = 10.0 * 44100.0 / lane->getWidth();
        std::cout << "lane click: +" << (p1 - p0) / fpp << " px (expected 200)  drag: " << (p2 - p1) / fpp << " px (expected -300)" << std::endl;
    }
    // pre-ecoute : ligne selectionnee, lecture, deplacement, suivi de la selection, arret
    {
        while (proc->view[0].playing.load()) run (1, { juce::MidiMessage::noteOn (1, 0x4A, (juce::uint8) 127) });
        if (proc->view[1].playing.load()) run (1, { juce::MidiMessage::noteOn (1, 0x4C, (juce::uint8) 127) });
        run (400);
        proc->selected = 0;
        proc->togglePreviewSelected();
        maxAbs = 0; run (200);
        std::cout << "preview: active=" << proc->isPreviewing() << " pos=" << proc->previewPosSec.load() << " s peak=" << maxAbs
                  << " file=" << proc->previewFile().getFileName() << std::endl;
        proc->seekPreview (0.5);
        run (40);
        std::cout << "preview seek 50%: pos=" << proc->previewPosSec.load() << " / " << proc->previewLenSec.load() << std::endl;
        proc->selected = 1;
        for (int i = 0; i < 6; ++i) { mm->runDispatchLoopUntil (20); run (4); }
        std::cout << "preview follows selection: " << proc->previewFile().getFileName() << " pos=" << proc->previewPosSec.load() << std::endl;
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        for (int i = 0; i < 6; ++i) { run (4); mm->runDispatchLoopUntil (30); }
        auto img = ed->createComponentSnapshot ({ 0, 630, 1600, 270 }, true, 1.5f);
        juce::PNGImageFormat png;
        auto f = out.getChildFile ("preview_strip.png");
        f.deleteFile();
        if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        proc->stopPreview();
        maxAbs = 0; run (60); maxAbs = 0; run (40);
        std::cout << "preview stopped: active=" << proc->isPreviewing() << " peak=" << maxAbs << std::endl;

        // plein ecran sur l'ecran virtuel
        auto* se = dynamic_cast<SpinEditor*> (ed.get());
        se->toggleFullScreen();
        for (int i = 0; i < 4; ++i) { run (2); mm->runDispatchLoopUntil (30); }
        const auto* disp = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        std::cout << "fullscreen: screen " << disp->userArea.toString() << " -> editor " << ed->getWidth() << "x" << ed->getHeight() << std::endl;
        auto fsImg = ed->createComponentSnapshot (ed->getLocalBounds(), true, 0.5f);
        auto ff = out.getChildFile ("fullscreen.png");
        ff.deleteFile();
        if (auto os = ff.createOutputStream()) png.writeImageToStream (fsImg, *os);
        se->toggleFullScreen();
        std::cout << "fullscreen off -> " << ed->getWidth() << "x" << ed->getHeight() << std::endl;
    }
    // barre du haut et en-tete de la bibliotheque (pre-ecoute en cours)
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1600, 900);
        if (! proc->view[0].playing.load()) run (1, { juce::MidiMessage::noteOn (1, 0x4A, (juce::uint8) 127) });
        proc->selected = 0;
        if (! proc->isPreviewing()) proc->togglePreviewSelected();
        run (300);
        for (int i = 0; i < 6; ++i) { run (4); mm->runDispatchLoopUntil (35); }
        juce::PNGImageFormat png;
        auto full = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto ff = out.getChildFile ("topbar_full_ui.png");
        ff.deleteFile();
        if (auto os = ff.createOutputStream()) png.writeImageToStream (full, *os);
        auto lib = ed->createComponentSnapshot ({ 0, 636, 1600, 264 }, true, 1.25f);
        auto fl = out.getChildFile ("libbar_final.png");
        fl.deleteFile();
        if (auto os = fl.createOutputStream()) png.writeImageToStream (lib, *os);
        // recherche ouverte avec du texte
        std::function<juce::TextEditor* (juce::Component*)> findTe = [&] (juce::Component* c) -> juce::TextEditor*
        {
            if (auto* t = dynamic_cast<juce::TextEditor*> (c)) return t;
            for (auto* k : c->getChildren()) if (auto* t = findTe (k)) return t;
            return nullptr;
        };
        if (auto* te = findTe (ed.get()))
        {
            te->setText ("groove", true);
            te->getParentComponent()->resized();
            for (int i = 0; i < 4; ++i) { run (4); mm->runDispatchLoopUntil (35); }
            auto lib2 = ed->createComponentSnapshot ({ 0, 636, 1600, 264 }, true, 1.25f);
            auto f2 = out.getChildFile ("libbar_search.png");
            f2.deleteFile();
            if (auto os = f2.createOutputStream()) png.writeImageToStream (lib2, *os);
            te->setText ({}, true);
            te->getParentComponent()->resized();
        }
        proc->stopPreview();
    }
    // couleurs personnalisees : defaut, nuancier ouvert, couleurs perso + halo fort, halo coupe
    {
        auto setc = [] (const char* k, juce::uint32 v) { SpinSettings::setColourAttr (SpinProcessor::settingsName(), k, v); };
        for (const char* k : { "deckAColour", "deckBColour", "strobeColour" }) setc (k, 0);
        SpinSettings::setGlowAttr (SpinProcessor::settingsName(), "glow", 1.0f);
        if (! proc->view[1].playing.load()) run (1, { juce::MidiMessage::noteOn (1, 0x4C, (juce::uint8) 127) });
        auto shot = [&] (const char* name, std::function<void (SpinEditor&)> prep)
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
            ed->setSize (1600, 900);
            ed->setVisible (true);
            if (prep) prep (*dynamic_cast<SpinEditor*> (ed.get()));
            for (int i = 0; i < 10; ++i) { run (4); mm->runDispatchLoopUntil (35); }
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            auto f = out.getChildFile (name);
            f.deleteFile();
            if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os);
        };
        shot ("colours_default.png", nullptr);
        shot ("colours_picker.png", [] (SpinEditor& e) { e.openColourPicker (0); });
        setc ("deckAColour", 0xff45e070); setc ("deckBColour", 0xffff5fb4); setc ("strobeColour", 0xff4fc3f7);
        SpinSettings::setGlowAttr (SpinProcessor::settingsName(), "glow", 1.6f);
        shot ("colours_custom.png", nullptr);
        SpinSettings::setGlowAttr (SpinProcessor::settingsName(), "glow", 0.0f);
        shot ("colours_noglow.png", nullptr);
        for (const char* k : { "deckAColour", "deckBColour", "strobeColour" }) setc (k, 0);
        SpinSettings::setGlowAttr (SpinProcessor::settingsName(), "glow", 1.0f);
    }
    proc.reset();
    return 0;
}

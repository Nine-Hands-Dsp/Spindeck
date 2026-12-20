#pragma once
#include <thread>
// Spindeck - panneau SPOKES : construire un outil de scratch (ABS, disque skipless) ou une routine (REL) facon SpokeBank.
// Inclus dans PluginEditor.cpp (utilise Pad, Live, col::, fnt(), spokesview).

// enveloppe d'un son (crete par tranche de 2,5 ms depuis l'attaque) ; cache partage par le panneau et l'editeur du disque
inline const std::vector<float>* spokeEnvelope (SpinProcessor& proc, const spin::SpokeSlot& sl, bool trim)
{
    static std::map<juce::String, std::vector<float>> envelopes;
        const auto& path = sl.path;
        const auto key = path + (trim ? "|t|" : "|n|") + juce::String (sl.startSec, 4) + "|" + juce::String (sl.endSec, 4);
        auto it = envelopes.find (key);
        if (it != envelopes.end()) return &it->second;
        std::vector<float> e;
        if (std::unique_ptr<juce::AudioFormatReader> r { proc.audioFormats().createReaderFor (juce::File (path)) })
        {
            if (r->sampleRate > 0 && r->lengthInSamples > 0)
            {
                const juce::int64 from = sl.isChop() ? (juce::int64) juce::jlimit<long long> (0, r->lengthInSamples - 1, (juce::int64) (sl.startSec * r->sampleRate)) : 0;
                const juce::int64 to = sl.isChop() ? (juce::int64) juce::jlimit<long long> (from + 1, r->lengthInSamples, (juce::int64) (sl.endSec * r->sampleRate)) : r->lengthInSamples;
                const int len = (int) std::min<juce::int64> (to - from, (juce::int64) (r->sampleRate * spin::kTurnSec * 4));
                juce::AudioBuffer<float> b ((int) juce::jmin (2u, juce::jmax (1u, r->numChannels)), len);
                r->read (&b, 0, len, from, true, b.getNumChannels() > 1);
                int start = 0;
                if (trim)
                {
                    const float thr = std::pow (10.0f, -48.0f / 20.0f);
                    auto loud = [&] (int i) { for (int c = 0; c < b.getNumChannels(); ++c) if (std::abs (b.getSample (c, i)) >= thr) return true; return false; };
                    while (start < len && ! loud (start)) ++start;
                    if (start >= len) start = 0;
                }
                const double binLen = r->sampleRate * spin::kTurnSec / spokesview::kBins;
                for (double f = start; f < len; f += binLen)
                {
                    float pk = 0;
                    for (int c = 0; c < b.getNumChannels(); ++c)
                        pk = juce::jmax (pk, b.getMagnitude (c, (int) f, juce::jmin ((int) binLen + 1, len - (int) f)));
                    e.push_back (pk);
                }
            }
        }
        return &(envelopes[key] = std::move (e));
    }


// reglages SPOKES gardes sur l'ordinateur : dossiers de samples de la bibliotheque, dossier des vinyles
namespace spokeprefs
{
    struct Data { juce::StringArray sampleFolders; juce::String vinylFolder; };
    inline juce::File file()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("NINE HANDS").getChildFile ("Spindeck").getChildFile ("spokes_prefs.xml");
    }
    inline Data& get()
    {
        static Data d;
        static bool loaded = false;
        if (! loaded)
        {
            loaded = true;
            if (auto x = juce::XmlDocument::parse (file()))
            {
                d.vinylFolder = x->getStringAttribute ("vinyls");
                for (auto* e : x->getChildWithTagNameIterator ("FOLDER")) d.sampleFolders.addIfNotAlreadyThere (e->getStringAttribute ("path"));
            }
        }
        return d;
    }
    inline void save()
    {
        juce::XmlElement x ("SPOKESPREFS");
        auto& d = get();
        x.setAttribute ("vinyls", d.vinylFolder);
        for (auto& f : d.sampleFolders) x.createNewChildElement ("FOLDER")->setAttribute ("path", f);
        file().getParentDirectory().createDirectory();
        x.writeTo (file());
    }
    inline juce::File vinylFolder()
    {
        const auto& d = get();
        if (d.vinylFolder.isNotEmpty() && juce::File::isAbsolutePath (d.vinylFolder) && juce::File (d.vinylFolder).isDirectory()) return juce::File (d.vinylFolder);
        return vinylbank::folder();
    }
}

// couleur d'un son (pad ou son pose sur le vinyle) : 8 couleurs lisibles + couleur libre + automatique
namespace spokecolours
{
    inline const juce::uint32* palette() { static const juce::uint32 c[8] = { 0xffe69f00, 0xff56b4e9, 0xff009e73, 0xfff0e442, 0xff0072b2, 0xffd55e00, 0xffcc79a7, 0xffd9d9d9 }; return c; }
    inline const char* name (int i) { static const char* n[8] = { "Orange", "Sky blue", "Green", "Yellow", "Blue", "Vermilion", "Pink", "Grey" }; return n[i]; }
    // ids base .. base + 7 : palette, base + 8 : couleur libre, base + 9 : automatique
    inline juce::PopupMenu menu (int base, juce::uint32 cur)
    {
        juce::PopupMenu m;
        for (int i = 0; i < 8; ++i)
        {
            juce::PopupMenu::Item it (name (i));
            it.itemID = base + i; it.colour = juce::Colour (palette()[i]); it.isTicked = cur == palette()[i];
            m.addItem (it);
        }
        m.addSeparator();
        bool custom = cur != 0;
        for (int i = 0; i < 8; ++i) if (cur == palette()[i]) custom = false;
        juce::PopupMenu::Item c ("Custom colour...");
        c.itemID = base + 8; c.isTicked = custom; if (custom) c.colour = juce::Colour (cur);
        m.addItem (c);
        m.addItem (base + 9, "Automatic", true, cur == 0);
        return m;
    }
    inline bool handle (int r, int base, juce::Component* from, const juce::String& title, juce::uint32 cur, juce::Colour autoC, std::function<void (juce::uint32)> set)
    {
        if (r < base || r > base + 9) return false;
        if (r < base + 8) set (palette()[r - base]);
        else if (r == base + 8) spinPickColour (from, title, cur != 0 ? juce::Colour (cur) : autoC, std::move (set));
        else set (0);
        return true;
    }
}

// decoupeur : un fichier complet (break, acapella, disque entier), on choisit un morceau a la souris, on l'ecoute,
// puis on le glisse sur l'anneau / le tour et le rayon voulus
class Chopper : public Live
{
public:
    Chopper (SpinProcessor& p, std::function<const spin::SpokeProject&()> project)
        : proc (p), prj (std::move (project)), loadB ("WAV...", col::text), playB ("PLAY", col::cue), fitB ("FIT", col::dim),
          cutB ("CUT TO PAD", col::cue), autoB ("AUTO-CUT", col::text), vocB ("- VOCALS", col::deckB), instB ("- INSTR.", col::deckB), lowB ("- LOW", col::deckB)
    {
        for (auto* b : buttons()) { addAndMakeVisible (b); b->setCompact (true); b->setFlat (true); }
        loadB.onDown = [this] { chooseFile(); };
        playB.onDown = [this]
        {
            if (playingHere()) { proc.stopPreview(); return; }
            if (hasSelection()) playSelection(); else playFrom (v0);
        };
        playB.isLit = [this] { return playingHere(); };
        fitB.onDown = [this] { v0 = 0; v1 = lenSec; repaint(); };
        cutB.onDown = [this] { if (hasSelection() && onCut) onCut (file, s0, s1, stems); };
        autoB.onDown = [this] { autoOn = ! autoOn; if (autoOn) onsets = spin::autoCutOnsets (peaks, hopSec); repaint(); };
        autoB.isLit = [this] { return autoOn; };
        // separation grossiere : on coupe la voix, les instruments ou les basses (ecoute + pads coupes)
        auto stemPad = [this] (Pad& b, int bit)
        {
            b.onDown = [this, bit] { stems ^= bit; proc.previewStems = stems; };
            b.isLit = [this, bit] { return (stems & bit) != 0; };
        };
        stemPad (vocB, 1); stemPad (instB, 2); stemPad (lowB, 4);
    }

    std::function<void (const juce::File&, double, double, int)> onCut;      // selection -> pad

    juce::File source() const { return file; }
    bool hasSelection() const { return s1 > s0 + 0.005; }
    double selStart() const { return s0; }
    double selEnd() const { return s1; }

    void load (const juce::File& f)
    {
        if (! f.existsAsFile()) return;
        proc.chopSource = f;
        file = f; peaks.clear(); onsets.clear(); lenSec = 0; s0 = s1 = 0; loading = true;
        auto job = std::make_shared<Job>();
        pending = job;
        auto* fm = &proc.audioFormats();
        std::thread ([job, f, fm]
        {
            if (std::unique_ptr<juce::AudioFormatReader> r { fm->createReaderFor (f) })
            {
                const juce::int64 n = std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 60 * 20));
                job->len = n / r->sampleRate;
                job->hop = 256.0 / r->sampleRate;
                juce::AudioBuffer<float> b ((int) juce::jmax (1u, juce::jmin (2u, r->numChannels)), 65536);
                for (juce::int64 pos = 0; pos < n; pos += 65536)
                {
                    const int cnt = (int) std::min<juce::int64> (65536, n - pos);
                    r->read (&b, 0, cnt, pos, true, b.getNumChannels() > 1);
                    for (int i = 0; i < cnt; i += 256)
                    {
                        float pk = 0;
                        for (int c = 0; c < b.getNumChannels(); ++c) pk = juce::jmax (pk, b.getMagnitude (c, i, juce::jmin (256, cnt - i)));
                        job->peaks.push_back (pk);
                    }
                }
            }
            job->done = true;
        }).detach();
        repaint();
    }

    void tick()
    {
        for (auto* b : buttons()) b->tick();
        if (proc.chopSource != file && proc.chopSource.existsAsFile()) load (proc.chopSource);   // projet rouvert
        if (pending != nullptr && pending->done.load())
        {
            peaks = std::move (pending->peaks); lenSec = pending->len; hopSec = pending->hop;
            pending = nullptr; loading = false; v0 = 0; v1 = lenSec;
            if (autoOn) onsets = spin::autoCutOnsets (peaks, hopSec);
            repaint();
        }
        const double ph = proc.isPreviewing() && proc.previewFile() == file ? proc.previewPosSec.load() : -1.0;
        if (std::abs (ph - shownPlay) > 0.004)
        {
            shownPlay = ph;
            // la vue suit la lecture (pour reperer ou couper)
            if (ph >= 0 && mode == None && lenSec > 0 && (ph > v1 || ph < v0))
            {
                const double span = v1 - v0;
                v0 = juce::jlimit (0.0, juce::jmax (0.0, lenSec - span), ph - span * 0.1); v1 = v0 + span;
                repaint();
            }
            repaint (wave);
        }
        const int v = (int) prj().slots.size() * 7 + (int) prj().spokes;
        if (v != shownProj) { shownProj = v; repaint(); }
    }

    void resized() override
    {
        auto b = getLocalBounds();
        auto head = b.removeFromTop (22);
        titleArea = head.removeFromLeft (70);
        loadB.setBounds (head.removeFromLeft (62).reduced (2, 1));
        playB.setBounds (head.removeFromLeft (52).reduced (2, 1));
        fitB.setBounds (head.removeFromLeft (42).reduced (2, 1));
        cutB.setBounds (head.removeFromLeft (88).reduced (2, 1));
        autoB.setBounds (head.removeFromLeft (76).reduced (2, 1));
        head.removeFromLeft (6);
        vocB.setBounds (head.removeFromLeft (74).reduced (2, 1));
        instB.setBounds (head.removeFromLeft (70).reduced (2, 1));
        lowB.setBounds (head.removeFromLeft (58).reduced (2, 1));
        infoArea = head.reduced (8, 0);
        b.removeFromTop (3);
        wave = b;
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        g.setColour (col::text); g.setFont (fnt (12.0f, true));
        g.drawText ("CHOP", titleArea, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff15171a)); g.fillRoundedRectangle (wave.toFloat(), 4.0f);
        // (pas de cadre : le fond suffit)
        g.setFont (fnt (11.0f));
        g.setColour (col::dim);
        juce::String info;
        if (file == juce::File()) info = "Load a long track (WAV..., click it in the library or drop it here), click to play from there, drag over the wave, CUT TO PAD (or drag it onto a spoke)";
        else if (loading) info = file.getFileName() + "  -  reading...";
        else
        {
            info = file.getFileName() + "  |  " + spin::formatTime (lenSec);
            if (hasSelection()) info << "  |  chop " << spin::formatTime (s0, true) << " - " << spin::formatTime (s1, true)
                                      << "  (" << juce::String ((s1 - s0) / (spin::kTurnSec / prj().spokes), 2) << " spokes)";
        }
        g.drawFittedText (info, infoArea, juce::Justification::centredLeft, 1, 0.8f);
        if (peaks.empty() || lenSec <= 0) return;

        // forme d'onde de la partie visible
        const auto r = wave.toFloat().reduced (1.0f, 3.0f);
        const float cy = r.getCentreY(), hh = r.getHeight() * 0.48f;
        juce::Path p;
        const int W = (int) r.getWidth();
        std::vector<float> col ((size_t) W);
        for (int x = 0; x < W; ++x)
        {
            const double t0 = v0 + (v1 - v0) * x / W, t1 = v0 + (v1 - v0) * (x + 1) / W;
            const int a = (int) (t0 / hopSec), b = juce::jmax (a + 1, (int) (t1 / hopSec));
            float pk = 0;
            for (int i = a; i < b && i < (int) peaks.size(); ++i) pk = juce::jmax (pk, peaks[(size_t) juce::jmax (0, i)]);
            col[(size_t) x] = pk;
        }
        p.startNewSubPath (r.getX(), cy);
        for (int x = 0; x < W; ++x) p.lineTo (r.getX() + x, cy - col[(size_t) x] * hh);
        for (int x = W - 1; x >= 0; --x) p.lineTo (r.getX() + x, cy + col[(size_t) x] * hh);
        p.closeSubPath();
        g.setColour (juce::Colour (0xff8fa3b8)); g.fillPath (p);
        if (autoOn)                                            // decoupe automatique : un repere par attaque
        {
            g.setColour (col::cue.withAlpha (0.8f));
            for (double o : onsets)
            {
                const float x = xOf (o);
                if (x >= r.getX() && x <= r.getRight()) g.fillRect (x, r.getY(), 1.0f, r.getHeight());
            }
        }

        // chops deja poses sur le vinyle : bandes de couleur avec leur place (R1 3, T2 5...)
        const auto& pr = prj();
        juce::StringArray uniq;
        for (const auto& sl : pr.slots)
        {
            const auto id = sl.path + "|" + juce::String (sl.startSec, 4);
            uniq.addIfNotAlreadyThere (id);
            if (! sl.isChop() || juce::File (sl.path) != file) continue;
            const float xa = xOf (sl.startSec), xb = xOf (sl.endSec);
            if (xb < r.getX() || xa > r.getRight()) continue;
            const auto c = spokesview::soundColour (spin::displayColour (sl.colour, uniq.indexOf (id)));
            g.setColour (c.withAlpha (0.22f)); g.fillRect (juce::Rectangle<float> (xa, r.getY(), juce::jmax (2.0f, xb - xa), r.getHeight()));
            g.setColour (c); g.fillRect (juce::Rectangle<float> (xa, r.getY(), juce::jmax (2.0f, xb - xa), 4.0f));
            g.setFont (fnt (10.0f, true));
            g.drawText ((pr.mode == 0 ? "R" : "T") + juce::String (sl.lane + 1) + " " + juce::String (sl.spoke + 1),
                        juce::Rectangle<float> (xa + 2, r.getY() + 5, 60, 12), juce::Justification::centredLeft);
        }
        // selection
        if (hasSelection())
        {
            const float xa = xOf (s0), xb = xOf (s1);
            g.setColour (col::cue.withAlpha (0.22f)); g.fillRect (juce::Rectangle<float> (xa, r.getY(), xb - xa, r.getHeight()));
            g.setColour (col::cue);
            g.fillRect (xa - 1.0f, r.getY(), 2.0f, r.getHeight());
            g.fillRect (xb - 1.0f, r.getY(), 2.0f, r.getHeight());
            g.setFont (fnt (10.0f, true));
            g.drawText ("drag onto a spoke", juce::Rectangle<float> (xa + 3, r.getBottom() - 14, juce::jmax (40.0f, xb - xa - 6), 12), juce::Justification::centredLeft);
        }
        if (shownPlay >= 0)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (xOf (shownPlay) - 0.5f, r.getY(), 1.5f, r.getHeight());
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (peaks.empty() || ! wave.contains (e.getPosition())) return;
        const double t = tOf ((float) e.x);
        const float tol = 5.0f;
        if (hasSelection() && std::abs (e.x - xOf (s0)) < tol) mode = EdgeA;
        else if (hasSelection() && std::abs (e.x - xOf (s1)) < tol) mode = EdgeB;
        else if (hasSelection() && t > s0 && t < s1) mode = Grab;
        else { mode = Select; anchor = t; s0 = s1 = t; }
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const double t = juce::jlimit (0.0, lenSec, tOf ((float) e.x));
        switch (mode)
        {
            case Select: s0 = juce::jmin (anchor, t); s1 = juce::jmax (anchor, t); break;
            case EdgeA:  s0 = juce::jmin (t, s1 - 0.005); break;
            case EdgeB:  s1 = juce::jmax (t, s0 + 0.005); break;
            case Grab:
                if (e.getDistanceFromDragStart() > 5)
                    if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
                    {
                        mode = None;
                        dc->startDragging ("chop:" + juce::String (s0, 5) + "|" + juce::String (s1, 5) + "|" + juce::String (stems), this);
                    }
                return;
            default: return;
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (mode == Select && autoOn && e.getDistanceFromDragStart() < 3 && ! onsets.empty())     // clic sur un morceau trouve par AUTO-CUT
        {
            const double t = tOf ((float) e.x);
            auto it = std::upper_bound (onsets.begin(), onsets.end(), t);
            if (it != onsets.begin())
            {
                s0 = *(it - 1);
                s1 = it != onsets.end() ? *it : lenSec;
                // fin du son : quand il retombe (sous 4 % de sa crete) avant le morceau suivant
                const int a = (int) (s0 / hopSec), b = juce::jmin ((int) peaks.size(), (int) (s1 / hopSec));
                float pk = 0; for (int i = a; i < b; ++i) pk = juce::jmax (pk, peaks[(size_t) i]);
                int end = b;
                for (int i = a + (int) (0.03 / hopSec); i < b; ++i) if (peaks[(size_t) i] < pk * 0.04f) { end = i; break; }
                s1 = juce::jmax (s0 + 0.02, end * hopSec);
                repaint();
            }
        }
        if ((mode == Select || mode == EdgeA || mode == EdgeB || mode == Grab) && hasSelection()) playSelection();
        else if (mode == Select && e.getDistanceFromDragStart() < 3 && ! hasSelection()) playFrom (juce::jlimit (0.0, lenSec, tOf ((float) e.x)));   // clic : lecture depuis ce point
        mode = None;
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        auto c = juce::MouseCursor::NormalCursor;
        if (hasSelection() && wave.contains (e.getPosition()))
        {
            if (std::abs (e.x - xOf (s0)) < 5 || std::abs (e.x - xOf (s1)) < 5) c = juce::MouseCursor::LeftRightResizeCursor;
            else if (tOf ((float) e.x) > s0 && tOf ((float) e.x) < s1) c = juce::MouseCursor::DraggingHandCursor;
        }
        setMouseCursor (c);
    }
    // molette : zoom autour de la souris ; Maj + molette : defilement
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (lenSec <= 0) return;
        const double span = v1 - v0;
        if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        {
            const double d = -(std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * span * 0.5;
            const double nv0 = juce::jlimit (0.0, juce::jmax (0.0, lenSec - span), v0 + d);
            v0 = nv0; v1 = nv0 + span;
        }
        else
        {
            const double at = tOf ((float) e.x), f = std::pow (0.8, w.deltaY * 4.0);
            const double ns = juce::jlimit (0.05, lenSec, span * f);
            v0 = juce::jlimit (0.0, juce::jmax (0.0, lenSec - ns), at - (at - v0) * ns / span);
            v1 = v0 + ns;
        }
        repaint();
    }

    bool playingHere() const { return file != juce::File() && proc.isPreviewing() && proc.previewPlaying.load() && proc.previewFile() == file; }
    void playFrom (double t)
    {
        proc.previewStems = stems;
        if (file.existsAsFile() && lenSec > 0) proc.previewRegion (file, t, lenSec);
    }
    void playSelection()
    {
        proc.previewStems = stems;
        if (file.existsAsFile() && hasSelection()) proc.previewRegion (file, s0, s1);
    }

private:
    struct Job { std::vector<float> peaks; double len = 0, hop = 0.01; std::atomic<bool> done { false }; };
    SpinProcessor& proc;
    std::function<const spin::SpokeProject&()> prj;
    Pad loadB, playB, fitB, cutB, autoB, vocB, instB, lowB;
    std::vector<Pad*> buttons() { return { &loadB, &playB, &fitB, &cutB, &autoB, &vocB, &instB, &lowB }; }
    std::vector<double> onsets;
    bool autoOn = false;
    int stems = 0;
    juce::Rectangle<int> titleArea, infoArea, wave;
    juce::File file;
    std::vector<float> peaks;
    std::shared_ptr<Job> pending;
    double lenSec = 0, hopSec = 0.01, v0 = 0, v1 = 1, s0 = 0, s1 = 0, anchor = 0, shownPlay = -1;
    bool loading = false;
    int shownProj = -1;
    enum Mode { None, Select, EdgeA, EdgeB, Grab } mode = None;
    std::unique_ptr<juce::FileChooser> chooser;

    float xOf (double t) const { const auto r = wave.toFloat().reduced (1.0f, 0.0f); return (float) (r.getX() + (t - v0) / juce::jmax (1e-6, v1 - v0) * r.getWidth()); }
    double tOf (float x) const { const auto r = wave.toFloat().reduced (1.0f, 0.0f); return v0 + (x - r.getX()) / r.getWidth() * (v1 - v0); }

    void chooseFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Full WAV to chop", file.getParentDirectory(), proc.audioFormats().getWildcardForAllFormats());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) load (fc.getResult()); });
    }
};

// pads : les sons coupes (ou entiers) de la banque A, B, C ou D, a glisser sur un rayon ; gardes avec le projet
class PadBoard : public Live
{
public:
    PadBoard (SpinProcessor& p, std::function<spin::SpokeProject&()> project)
        : proc (p), prj (std::move (project)), pullB ("PULL ALL ONTO THE DIAL", col::cue)
    {
        addAndMakeVisible (pullB); pullB.setCompact (true); pullB.setFlat (true);
        pullB.onDown = [this] { if (onPull) onPull (bank); };
    }
    std::function<void (int)> onPull;
    std::function<void()> onChange;
    int bank = 0;

    void addPad (const spin::SpokePad& pd) { prj().pads[bank].push_back (pd); sel = (int) prj().pads[bank].size() - 1; ensureVisible(); repaint(); }

    void tick()
    {
        pullB.tick();
        const int v = (int) prj().pads[bank].size() * 31 + (int) prj().slots.size();
        if (v != shown) { shown = v; repaint(); }
    }
    void resized() override
    {
        auto b = getLocalBounds();
        auto head = b.removeFromTop (22);
        titleArea = head.removeFromLeft (46);
        for (int i = 0; i < spin::kPadBanks; ++i) tabs[i] = head.removeFromLeft (26).reduced (2, 2);
        pullB.setBounds (b.removeFromBottom (24).reduced (0, 1));
        b.removeFromBottom (4); b.removeFromTop (3);
        list = b;
    }
    void paint (juce::Graphics& g) override
    {
        painted();
        g.setColour (col::text); g.setFont (fnt (12.0f, true));
        g.drawText ("PADS", titleArea, juce::Justification::centredLeft);
        for (int i = 0; i < spin::kPadBanks; ++i)
        {
            const bool on = i == bank;
            g.setColour (on ? col::cue : col::padBottom); g.fillRoundedRectangle (tabs[i].toFloat(), 3.0f);
            g.setColour (on ? juce::Colours::black : col::dim); g.setFont (fnt (11.0f, true));
            g.drawText (juce::String::charToString ((juce::juce_wchar) ('A' + i)) + (prj().pads[i].empty() ? "" : ""), tabs[i], juce::Justification::centred);
        }
        g.setColour (juce::Colour (0xff15171a)); g.fillRoundedRectangle (list.toFloat(), 4.0f);
        // (pas de cadre : le fond suffit)
        const auto& pads = prj().pads[bank];
        if (pads.empty())
        {
            g.setColour (col::dim); g.setFont (fnt (11.0f));
            g.drawFittedText ("CUT TO PAD in CHOP, or drop sounds here.\nThen drag a pad onto a spoke, or PULL ALL.", list.reduced (8), juce::Justification::centred, 4);
            return;
        }
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (list.reduced (1));
        for (int i = top; i < (int) pads.size(); ++i)
        {
            auto r = rowRect (i);
            if (r.getY() > list.getBottom()) break;
            const auto& pd = pads[(size_t) i];
            if (i == sel) { g.setColour (col::cue.withAlpha (0.25f)); g.fillRect (r); }
            else if (i == hover) { g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRect (r); }
            const bool used = isUsed (pd);
            if (pd.colour != 0)                                  // couleur choisie : pastille pleine si le son est sur le vinyle, anneau sinon
            {
                g.setColour (juce::Colour (pd.colour));
                g.fillRect (r.getX(), r.getY() + 2, 3, r.getHeight() - 4);
                if (used) g.fillEllipse ((float) r.getX() + 6, r.getCentreY() - 4.0f, 8, 8);
                else g.drawEllipse ((float) r.getX() + 6.5f, r.getCentreY() - 3.5f, 7, 7, 1.5f);
            }
            else
            {
                g.setColour (used ? col::cue : col::dim.withAlpha (0.5f));
                g.fillEllipse ((float) r.getX() + 6, r.getCentreY() - 3.0f, 6, 6);
            }
            g.setColour (col::text); g.setFont (fnt (11.5f, i == sel));
            g.drawText (pd.label, r.withTrimmedLeft (18).withTrimmedRight (52), juce::Justification::centredLeft, true);
            g.setColour (col::dim); g.setFont (fnt (11.0f));
            const double len = pd.endSec > pd.startSec ? pd.endSec - pd.startSec : lengthOf (pd.path);
            g.drawText (juce::String (len, 3) + (pd.stems ? " *" : ""), r.withTrimmedRight (6), juce::Justification::centredRight);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override { const int h = rowAt (e.getPosition()); if (h != hover) { hover = h; repaint (list); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint (list); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < spin::kPadBanks; ++i)
            if (tabs[i].contains (e.getPosition())) { bank = i; sel = -1; top = 0; repaint(); return; }
        const int i = rowAt (e.getPosition());
        if (i < 0) return;
        sel = i; repaint();
        if (e.mods.isPopupMenu()) { padMenu (i); return; }
        const auto& pd = prj().pads[bank][(size_t) i];               // ecoute du pad
        proc.previewStems = pd.stems;
        if (pd.endSec > pd.startSec) proc.previewRegion (juce::File (pd.path), pd.startSec, pd.endSec);
        else proc.startPreview (juce::File (pd.path));
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (sel < 0 || e.getDistanceFromDragStart() < 5) return;
        if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! dc->isDragAndDropActive()) dc->startDragging ("pad:" + juce::String (bank) + ":" + juce::String (sel), this);
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        top = juce::jlimit (0, juce::jmax (0, (int) prj().pads[bank].size() - visibleRows()), top - (int) std::round (w.deltaY * 6.0f));
        repaint();
    }
    bool deleteSelected()
    {
        auto& pads = prj().pads[bank];
        if (sel < 0 || sel >= (int) pads.size()) return false;
        pads.erase (pads.begin() + sel); sel = juce::jmin (sel, (int) pads.size() - 1); repaint();
        return true;
    }

private:
    SpinProcessor& proc;
    std::function<spin::SpokeProject&()> prj;
    Pad pullB;
    juce::Rectangle<int> titleArea, tabs[spin::kPadBanks], list;
    int sel = -1, hover = -1, top = 0, shown = -1;
    std::map<juce::String, double> lengths;
    static constexpr int kRow = 20;

    juce::Rectangle<int> rowRect (int i) const { return { list.getX() + 1, list.getY() + 2 + (i - top) * kRow, list.getWidth() - 2, kRow }; }
    int visibleRows() const { return juce::jmax (1, (list.getHeight() - 4) / kRow); }
    int rowAt (juce::Point<int> p) const
    {
        if (! list.contains (p)) return -1;
        const int i = top + (p.y - list.getY() - 2) / kRow;
        return i >= 0 && i < (int) prj().pads[bank].size() ? i : -1;
    }
    void ensureVisible() { if (sel >= top + visibleRows()) top = sel - visibleRows() + 1; if (sel < top) top = juce::jmax (0, sel); }
    bool isUsed (const spin::SpokePad& pd) const
    {
        for (auto& s : prj().slots) if (s.path == pd.path && std::abs (s.startSec - pd.startSec) < 1e-4 && std::abs (s.endSec - pd.endSec) < 1e-4) return true;
        return false;
    }
    double lengthOf (const juce::String& path)
    {
        auto it = lengths.find (path);
        if (it != lengths.end()) return it->second;
        double l = 0;
        if (std::unique_ptr<juce::AudioFormatReader> r { proc.audioFormats().createReaderFor (juce::File (path)) })
            if (r->sampleRate > 0) l = r->lengthInSamples / r->sampleRate;
        return lengths[path] = l;
    }
    // la couleur suit aussi sur le disque (sons poses depuis ce pad)
    void setPadColour (int bk, int i, juce::uint32 c)
    {
        auto& pp = prj().pads[bk];
        if (i < 0 || i >= (int) pp.size()) return;
        for (auto& s : prj().slots)
            if (s.path == pp[(size_t) i].path && std::abs (s.startSec - pp[(size_t) i].startSec) < 1e-4 && std::abs (s.endSec - pp[(size_t) i].endSec) < 1e-4) s.colour = c;
        pp[(size_t) i].colour = c;
        repaint();
        if (onChange) onChange();
    }
    void padMenu (int i)
    {
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoPreset, col::cue, prj().pads[bank][(size_t) i].label,
                        juce::String ("Pad, bank ") + juce::String::charToString ((juce::juce_wchar) ('A' + bank)));
        m.addItem (3, "Rename...");
        m.addSubMenu ("Colour", spokecolours::menu (100, prj().pads[bank][(size_t) i].colour));
        m.addSeparator();
        for (int b = 0; b < spin::kPadBanks; ++b)
            if (b != bank) m.addItem (10 + b, juce::String ("Move to bank ") + juce::String::charToString ((juce::juce_wchar) ('A' + b)));
        m.addSeparator();
        m.addItem (1, "Delete pad");
        m.addItem (2, "Clear bank");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, i] (int r)
        {
            auto& pads = prj().pads[bank];
            if (i >= (int) pads.size()) return;
            const int bk0 = bank;
            if (spokecolours::handle (r, 100, this, "Pad colour  -  " + pads[(size_t) i].label, pads[(size_t) i].colour, col::cue,
                                      [this, bk0, i] (juce::uint32 c) { setPadColour (bk0, i, c); }))
                return;
            if (r == 3)
            {
                const int bk = bank;
                spinAskName ("Rename pad", pads[(size_t) i].label, [this, bk, i] (const juce::String& t)
                {
                    auto& pp = prj().pads[bk];
                    if (i >= (int) pp.size()) return;
                    // le nom suit aussi sur le disque (sons poses depuis ce pad)
                    for (auto& s : prj().slots)
                        if (s.path == pp[(size_t) i].path && std::abs (s.startSec - pp[(size_t) i].startSec) < 1e-4 && s.label == pp[(size_t) i].label) s.label = t;
                    pp[(size_t) i].label = t;
                    repaint();
                    if (onChange) onChange();
                });
                return;
            }
            if (r == 1) { pads.erase (pads.begin() + i); sel = -1; }
            else if (r == 2) { pads.clear(); sel = -1; top = 0; }
            else if (r >= 10 && r < 10 + spin::kPadBanks) { prj().pads[r - 10].push_back (pads[(size_t) i]); pads.erase (pads.begin() + i); sel = -1; }
            repaint();
            if (onChange) onChange();
        });
    }
};

class SpokesPanel : public Live, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
    explicit SpokesPanel (SpinProcessor& p)
        : proc (p),
          deckA ("DECK A", col::deckA), deckB ("DECK B", col::deckB),
          absB ("ABS", col::text), relB ("REL", col::text),
          spkDn ("-", col::dim), spkUp ("+", col::dim), lanDn ("-", col::dim), lanUp ("+", col::dim),
          offDn ("-", col::dim), offUp ("+", col::dim), master ("MASTER OFF", col::text), trim ("TRIM", col::text),
          build ("BUILD & LOAD", col::cue), exportB ("EXPORT WAV + MAP", col::text), clearB ("CLEAR", col::dim),
          openB ("OPEN", col::text), saveB ("SAVE", col::text),
          chopper (p, [this] () -> const spin::SpokeProject& { return prj(); }),
          padBoard (p, [this] () -> spin::SpokeProject& { return prj(); })
    {
        addAndMakeVisible (chopper);
        addAndMakeVisible (padBoard);
        chopper.onCut = [this] (const juce::File& f, double s0, double s1, int st)
        {
            spin::SpokePad pd;
            pd.path = f.getFullPathName(); pd.startSec = s0; pd.endSec = s1; pd.stems = st;
            pd.label = f.getFileNameWithoutExtension().substring (0, 12) + " " + spin::formatTime (s0, true);
            padBoard.addPad (pd);
            exportMsg = "Pad added to bank " + juce::String::charToString ((juce::juce_wchar) ('A' + padBoard.bank)) + " : " + pd.label;
            repaint();
        };
        padBoard.onPull = [this] (int bk) { pullAll (bk); };
        padBoard.onChange = [this] { edited(); };
        openB.onDown = [this] { openVinyl(); };
        saveB.onDown = [this] { saveVinyl(); };
        for (auto* c : pads()) addAndMakeVisible (c);
        deckA.onDown = [this] { proc.spokesDeck = 0; changed(); };
        deckB.onDown = [this] { proc.spokesDeck = 1; changed(); };
        deckA.isLit = [this] { return proc.spokesDeck.load() == 0; };
        deckB.isLit = [this] { return proc.spokesDeck.load() == 1; };
        absB.onDown = [this] { setMode (0); };
        relB.onDown = [this] { setMode (1); };
        absB.isLit = [this] { return prj().mode == 0; };
        relB.isLit = [this] { return prj().mode == 1; };
        spkDn.onDown = [this] { setSpokes (prevSpokes (prj().spokes)); };
        spkUp.onDown = [this] { setSpokes (nextSpokes (prj().spokes)); };
        lanDn.onDown = [this] { setLanes (prj().lanes - 1); };
        lanUp.onDown = [this] { setLanes (prj().lanes + 1); };
        offDn.onDown = [this] { prj().offsetDeg = (prj().offsetDeg + 360 - 15) % 360; changed(); };
        offUp.onDown = [this] { prj().offsetDeg = (prj().offsetDeg + 15) % 360; changed(); };
        master.onDown = [this] { prj().master = (prj().master + 1) % 4; changed(); };
        trim.onDown = [this] { prj().trimSilence = ! prj().trimSilence; changed(); };
        trim.isLit = [this] { return prj().trimSilence; };
        build.onDown = [this] { proc.buildSpokes (deckIdx()); };
        exportB.onDown = [this] { exportFiles(); };
        clearB.onDown = [this]
        {
            prj().slots.clear(); edited();
        };
    }

    void tick()
    {
        for (auto* c : pads()) c->tick();
        chopper.tick();
        padBoard.tick();
        static const char* M[4] = { "MASTER OFF", "MASTER -18", "MASTER -14", "MASTER -10" };
        master.setText (M[juce::jlimit (0, 3, prj().master)]);
        const auto st = proc.deckStatus (deckIdx()) + "|" + proc.spokeReport (deckIdx()) + "|" + juce::String ((int) proc.isSpokeTrack (deckIdx()));
        if (st != shownStatus || proc.spokesDeck.load() != shownDeck) { shownStatus = st; shownDeck = proc.spokesDeck.load(); changed(); }
        const int ln = proc.isSpokeTrack (deckIdx()) ? proc.view[deckIdx()].lane.load() : -1;
        if (ln != shownLane) { shownLane = ln; repaint(); }
        float px = -1.0f;                        // tete de lecture dans l'anneau / le tour joue
        if (auto t = proc.track (deckIdx()); t != nullptr && t->spokeMode > 0 && t->turnFrames > 0)
        {
            const double turn = t->turnFrames, off = t->spokeOffsetDeg / 360.0 * turn;
            double rel = proc.view[deckIdx()].pos.load() - juce::jmax (0, ln) * turn - off;
            if (t->spokeMode == 1) rel = std::fmod (std::fmod (rel, turn) + turn, turn);
            px = (float) juce::jlimit (0.0, 1.0, rel / turn);
        }
        if (std::abs (px - playX) > 0.0005f) { playX = px; repaint (gridArea.expanded (2)); }
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        auto b = getLocalBounds().toFloat();
        g.setColour (col::panel); g.fillRoundedRectangle (b, col::radius);
        g.setColour (col::line); g.drawRoundedRectangle (b.reduced (0.5f), col::radius, 1.0f);

        auto& p = prj();
        g.setColour (col::text); g.setFont (fnt (17.0f, true));
        g.drawText ("SPOKES", titleArea, juce::Justification::centredLeft);
        g.setColour (col::dim); g.setFont (fnt (11.0f));
        g.drawText (juce::String (p.spokes) + " spokes  =  " + juce::String (360 / p.spokes) + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")) + " / "
                    + juce::String ((int) std::lround (1800.0 / p.spokes)) + " ms per stroke", titleArea.withTrimmedLeft (78), juce::Justification::centredLeft);

        auto value = [&] (juce::Rectangle<int> r, const juce::String& name, const juce::String& v)
        {
            g.setColour (col::dim); g.setFont (fnt (9.0f, true));
            g.drawText (name, r.removeFromTop (11), juce::Justification::centred);
            g.setColour (col::text); g.setFont (fnt (14.0f, true));
            g.drawText (v, r, juce::Justification::centred);
        };
        value (spkVal, "SPOKES", juce::String (p.spokes));
        value (lanVal, p.mode == 0 ? "RINGS" : "TURNS", juce::String (p.lanes));
        value (offVal, "OFFSET", juce::String (p.offsetDeg) + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")));

        // une forme d'onde par anneau / tour, decoupee par les rayons (on y depose les sons)
        const int n = p.spokes, L = p.lanes;
        const auto& map = currentMap();
        const int curLane = proc.isSpokeTrack (deckIdx()) ? shownLane : -1;
        g.setFont (fnt (10.0f, true));
        for (int k = 0; k < n; ++k)
        {
            auto c = cellRect (0, k);
            g.setColour (col::dim);
            g.drawText (juce::String (k + 1), c.withY (gridArea.getY() - 15).withHeight (14).withWidth (24), juce::Justification::centredLeft);
        }
        for (int l = 0; l < L; ++l)
        {
            auto row = juce::Rectangle<float> ((float) gridArea.getX(), gridArea.getY() + l * cellH, (float) gridArea.getWidth(), cellH).reduced (0, 1.5f);
            const bool playingLane = curLane == l;
            g.setColour (playingLane ? col::deck (deckIdx()).withAlpha (0.10f) : juce::Colour (0xff15171a));
            g.fillRoundedRectangle (row, 3.0f);
            g.setColour (playingLane ? col::deck (deckIdx()).withAlpha (0.7f) : col::line);
            g.drawRoundedRectangle (row, 3.0f, playingLane ? 1.4f : 1.0f);
            g.setColour (playingLane ? col::deck (deckIdx()) : col::dim);
            g.setFont (fnt (11.0f, true));
            g.drawText ((p.mode == 0 ? "R" : "T") + juce::String (l + 1), row.withX ((float) gridArea.getX() - 34).withWidth (30).toNearestInt(), juce::Justification::centredRight);

            spokesview::drawStrip (g, row.reduced (0, 2), map, l, curLane < 0 || playingLane ? 0.95f : 0.55f);

            // rayons
            for (int k = 0; k < n; ++k)
            {
                const float x = (float) cellRect (l, k).getX();
                g.setColour (juce::Colours::white.withAlpha (k == 0 ? 0.55f : 0.22f));
                g.drawVerticalLine ((int) x, row.getY(), row.getBottom());
            }
            // case survolee / choisie
            for (int k = 0; k < n; ++k)
            {
                const bool sel = l == selLane && k == selSpoke, hov = l == hoverLane && k == hoverSpoke;
                if (! sel && ! hov) continue;
                auto c = cellRect (l, k).toFloat().withY (row.getY()).withHeight (row.getHeight()).reduced (1.0f);
                g.setColour ((sel ? col::cue : col::text).withAlpha (0.14f)); g.fillRoundedRectangle (c, 3.0f);
                g.setColour (sel ? col::cue : col::text.withAlpha (0.6f));
                g.drawRoundedRectangle (c, 3.0f, sel ? 2.0f : 1.2f);
            }
            // son tenu a la souris : sa case d'arrivee (une case occupee echange les deux sons ; Alt / Ctrl = copie)
            if (moving && hoverLane == l && hoverSpoke >= 0)
            {
                auto c = cellRect (l, hoverSpoke).toFloat().withY (row.getY()).withHeight (row.getHeight()).reduced (1.0f);
                const auto* from = p.find (selLane, selSpoke);
                g.setColour (col::cue.withAlpha (0.30f)); g.fillRoundedRectangle (c, 3.0f);
                g.setColour (col::cue); g.drawRoundedRectangle (c, 3.0f, 2.0f);
                if (from != nullptr)
                {
                    g.setFont (fnt (11.0f, true)); g.setColour (juce::Colours::white);
                    g.drawFittedText ((moveCopy ? "+ " : "") + spin::slotLabel (*from)
                                      + (p.find (l, hoverSpoke) != nullptr && ! moveCopy ? "  <>" : ""),
                                      c.toNearestInt().reduced (3, 0), juce::Justification::centred, 1, 0.6f);
                }
            }
            // nom du son a son attaque
            for (int k = 0; k < n; ++k)
            {
                const auto* sl = p.find (l, k);
                if (sl == nullptr) continue;
                const auto sc = spokesview::soundColour (map.colours[(size_t) (l * n + k)]);
                juce::String t = spin::slotLabel (*sl);
                if (std::abs (sl->gainDb) > 0.05f) t << " " << (sl->gainDb > 0 ? "+" : "") << juce::String (sl->gainDb, 0);
                const float fh = juce::jlimit (8.0f, 11.0f, row.getHeight() * 0.32f);
                g.setFont (fnt (fh, true));
                const float tw = juce::jmin (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), t) + 6.0f, cellW * 2.5f);
                juce::Rectangle<float> tr ((float) cellRect (l, k).getX() + 2.0f, row.getY() + 2.0f, tw, fh + 2.0f);
                g.setColour (juce::Colours::black.withAlpha (0.65f)); g.fillRoundedRectangle (tr, 2.0f);
                g.setColour (sc.brighter (0.4f));
                g.drawFittedText (t, tr.toNearestInt(), juce::Justification::centred, 1, 0.7f);
            }
            // tete de lecture
            if (playingLane && playX >= 0.0f)
            {
                const float x = gridArea.getX() + playX * gridArea.getWidth();
                g.setColour (juce::Colours::white);
                g.fillRect (x - 1.0f, row.getY() - 2.0f, 2.0f, row.getHeight() + 4.0f);
            }
        }
        if (p.slots.empty())
        {
            g.setColour (col::dim); g.setFont (fnt (13.0f));
            g.drawFittedText ("Drag sounds from the library below or from the Explorer onto a spoke (several files fill the next spokes).\n"
                              "Double-click a spoke to pick a file, right-click for gain / clear.  ABS = skipless rings (scratch tool), REL = one block per turn (battle routine).",
                              gridArea.withHeight (juce::jmax (60, (int) (cellH * L))).reduced (8), juce::Justification::centred, 4);
        }

        // apercu : carte du disque
        g.setColour (juce::Colour (0xff15171a));
        g.fillEllipse (dialArea.toFloat().reduced (2));
        const auto dc = dialArea.toFloat().getCentre();
        const float r = dialArea.getWidth() * 0.5f;
        {
            const int dl = p.mode == 0 ? curLane : juce::jmax (0, shownLane);
            spokesview::Dial dial;
            dial.build (map, dc, r * 0.80f, r * 0.30f, 1.0f, p.mode == 1);
            dial.paint (g, 0.0f, dl, map);
            spokesview::drawSpokesAndNames (g, dc, r * 0.80f, r * 0.30f, 0.0f, 1.0f, map, dl, p.mode == 1, false, 0.9f);
        }
        g.setColour (col::text); g.setFont (fnt (11.0f, true));
        g.drawText (p.mode == 0 ? "ABS" : "REL T" + juce::String (juce::jmax (0, shownLane) + 1), juce::Rectangle<float> (r * 0.6f, 16).withCentre (dc), juce::Justification::centred);

        // etat
        g.setFont (fnt (11.5f));
        auto st = proc.deckStatus (deckIdx());
        if (st.isEmpty()) st = exportMsg;
        if (st.isEmpty()) st = proc.spokeReport (deckIdx());
        if (st.isEmpty()) st = juce::String (p.used()) + " sounds  |  BUILD & LOAD puts the result on deck " + (deckIdx() == 0 ? "A" : "B")
                             + ", PITCH - / + change " + (p.mode == 0 ? "ring" : "turn") + (p.mode == 1 ? ", keys 1-4 / 7-0 jump to turns" : "");
        g.setColour (col::dim);
        g.drawFittedText (st, statusArea, juce::Justification::centredLeft, 1);
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (12, 8);
        auto top = b.removeFromTop (30);
        titleArea = top.removeFromLeft (390);
        auto put = [&] (Pad& p, int w) { p.setBounds (top.removeFromLeft (w).reduced (2, 0)); };
        put (deckA, 76); put (deckB, 76); top.removeFromLeft (10);
        put (absB, 50); put (relB, 50); top.removeFromLeft (10);
        auto step = [&] (Pad& dn, juce::Rectangle<int>& val, Pad& up)
        {
            dn.setBounds (top.removeFromLeft (26).reduced (1, 3));
            val = top.removeFromLeft (40);
            up.setBounds (top.removeFromLeft (26).reduced (1, 3));
            top.removeFromLeft (8);
        };
        step (spkDn, spkVal, spkUp); step (lanDn, lanVal, lanUp); step (offDn, offVal, offUp);
        put (master, 100); put (trim, 54);
        for (auto* p : pads()) p->setCompact (true);

        auto bottom = b.removeFromBottom (30);
        openB.setBounds (bottom.removeFromLeft (64).reduced (2, 0));
        saveB.setBounds (bottom.removeFromLeft (64).reduced (2, 0));
        bottom.removeFromLeft (6);
        clearB.setBounds (bottom.removeFromRight (70).reduced (2, 0));
        exportB.setBounds (bottom.removeFromRight (150).reduced (2, 0));
        build.setBounds (bottom.removeFromRight (130).reduced (2, 0));
        statusArea = bottom.reduced (4, 0);
        b.removeFromBottom (6);
        b.removeFromTop (8);

        auto right = b.removeFromRight (270);                // a droite : apercu du disque puis pads
        const int d = juce::jmin (right.getWidth(), right.getHeight() / 2);
        dialArea = right.removeFromTop (d).withSizeKeepingCentre (d, d);
        right.removeFromTop (6);
        padBoard.setBounds (right);
        b.removeFromRight (12);
        chopper.setBounds (b.removeFromBottom (juce::jmin (100, b.getHeight() / 3)));
        b.removeFromBottom (8);
        b.removeFromTop (16);                  // numeros des rayons
        b.removeFromLeft (36);                 // R1, R2...
        gridArea = b;
        layoutGrid();
    }

    // ----------------------------------------------------------------- glisser-deposer
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void fileDragMove (const juce::StringArray&, int x, int y) override { dragOver = true; hoverAt ({ x, y }); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; hoverLane = hoverSpoke = -1; repaint(); }
    void filesDropped (const juce::StringArray& files, int x, int y) override
    {
        dragOver = false;
        if (chopper.getBounds().contains (x, y)) { chopper.load (juce::File (files[0])); return; }   // fichier complet a decouper
        if (padBoard.getBounds().contains (x, y))                                                          // sons entiers -> pads
        {
            for (auto& f : files)
                if (juce::File (f).existsAsFile())
                {
                    spin::SpokePad pd; pd.path = f; pd.label = juce::File (f).getFileNameWithoutExtension().substring (0, 18);
                    padBoard.addPad (pd);
                }
            return;
        }
        if (files.size() == 1 && files[0].endsWithIgnoreCase (".spokes")) { openVinylFile (juce::File (files[0])); return; }
        int l, k;
        if (! cellAt ({ x, y }, l, k)) return;
        juce::StringArray audio;
        for (auto& f : files)
        {
            juce::File fl (f);
            if (fl.isDirectory())
            {
                auto kids = fl.findChildFiles (juce::File::findFiles, false, proc.audioFormats().getWildcardForAllFormats());
                std::sort (kids.begin(), kids.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
                for (auto& c : kids) audio.add (c.getFullPathName());
            }
            else audio.add (f);
        }
        placeFrom (l, k, audio);
    }
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        const auto t = d.description.toString();
        return t.startsWith ("lib:") || t.startsWith ("chop:") || t.startsWith ("pad:");
    }
    void itemDragMove (const SourceDetails& d) override { dragOver = true; hoverAt (d.localPosition.toInt()); }
    void itemDragExit (const SourceDetails&) override { dragOver = false; hoverLane = hoverSpoke = -1; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dragOver = false;
        const auto desc = d.description.toString();
        if (desc.startsWith ("lib:") && chopper.getBounds().contains (d.localPosition.toInt()))      // morceau de la bibliotheque a decouper
        {
            const int row = desc.fromFirstOccurrenceOf ("lib:", false, false).getIntValue();
            if (row >= 0 && row < (int) proc.visible.size()) chopper.load (proc.library[(size_t) proc.visible[(size_t) row]].file);
            return;
        }
        if (desc.startsWith ("lib:") && padBoard.getBounds().contains (d.localPosition.toInt()))       // morceau de la bibliotheque -> pad
        {
            const int row = desc.fromFirstOccurrenceOf ("lib:", false, false).getIntValue();
            if (row >= 0 && row < (int) proc.visible.size())
            {
                const auto f = proc.library[(size_t) proc.visible[(size_t) row]].file;
                spin::SpokePad pd; pd.path = f.getFullPathName(); pd.label = f.getFileNameWithoutExtension().substring (0, 18);
                padBoard.addPad (pd);
            }
            return;
        }
        int l, k;
        if (! cellAt (d.localPosition.toInt(), l, k)) return;
        if (desc.startsWith ("chop:"))                      // chop pose sur la ligne et la case choisies
        {
            const auto r = juce::StringArray::fromTokens (desc.fromFirstOccurrenceOf ("chop:", false, false), "|", "");
            const double s0 = r[0].getDoubleValue(), s1 = r[1].getDoubleValue();
            const auto f = chopper.source();
            spin::SpokePad pd;
            pd.path = f.getFullPathName(); pd.startSec = s0; pd.endSec = s1; pd.stems = r[2].getIntValue();
            pd.label = f.getFileNameWithoutExtension().substring (0, 12) + " " + spin::formatTime (s0, true);
            prj().placePad (l, k, pd);
            selLane = l; selSpoke = k;
            edited();
            return;
        }
        if (desc.startsWith ("pad:"))                       // pad pose sur la ligne et la case choisies
        {
            const auto r = juce::StringArray::fromTokens (desc.fromFirstOccurrenceOf ("pad:", false, false), ":", "");
            const int bk = juce::jlimit (0, spin::kPadBanks - 1, r[0].getIntValue()), i = r[1].getIntValue();
            if (i >= 0 && i < (int) prj().pads[bk].size()) { prj().placePad (l, k, prj().pads[bk][(size_t) i]); selLane = l; selSpoke = k; edited(); }
            return;
        }
        const int row = d.description.toString().fromFirstOccurrenceOf ("lib:", false, false).getIntValue();
        if (row >= 0 && row < (int) proc.visible.size())
            placeFrom (l, k, { proc.library[(size_t) proc.visible[(size_t) row]].file.getFullPathName() });
    }

    // ----------------------------------------------------------------- souris
    void mouseMove (const juce::MouseEvent& e) override { hoverAt (e.getPosition()); }
    void mouseExit (const juce::MouseEvent&) override { hoverLane = hoverSpoke = -1; repaint (gridArea.expanded (2)); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        int l, k;
        if (! cellAt (e.getPosition(), l, k)) return;
        selLane = l; selSpoke = k; repaint();
        if (e.mods.isPopupMenu()) { cellMenu (l, k); return; }
        movePending = prj().find (l, k) != nullptr;               // un son : on peut le glisser sur une autre ligne / case
        moving = false;
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! movePending) return;
        if (! moving && e.getDistanceFromDragStart() > 4) moving = true;
        if (moving) { moveCopy = e.mods.isAltDown() || e.mods.isCtrlDown(); hoverAt (e.getPosition()); setMouseCursor (juce::MouseCursor::DraggingHandCursor); repaint(); }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        const bool wasMoving = moving;
        moving = movePending = false;
        int l, k;
        if (wasMoving && cellAt (e.getPosition(), l, k) && prj().move (selLane, selSpoke, l, k, e.mods.isAltDown() || e.mods.isCtrlDown()))
        {
            selLane = l; selSpoke = k;
            edited();
        }
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        int l, k;
        if (! cellAt (e.getPosition(), l, k) || e.mods.isPopupMenu()) return;
        openChooser (l, k);
    }

    // touche Suppr : vide la case choisie
    bool deleteSelected()
    {
        if (selLane < 0 || prj().find (selLane, selSpoke) == nullptr) return false;
        prj().clear (selLane, selSpoke); edited();
        return true;
    }

private:
    SpinProcessor& proc;
    Pad deckA, deckB, absB, relB, spkDn, spkUp, lanDn, lanUp, offDn, offUp, master, trim, build, exportB, clearB, openB, saveB;
    Chopper chopper;
    PadBoard padBoard;

    // PULL ALL : les pads de la banque sur les rayons libres, dans l'ordre (anneau 1 rayon 1, puis la suite)
    void pullAll (int bk)
    {
        auto& p = prj();
        int placed = 0, i = 0;
        const auto& list = p.pads[bk];
        for (int l = 0; l < p.lanes && i < (int) list.size(); ++l)
            for (int k = 0; k < p.spokes && i < (int) list.size(); ++k)
                if (p.find (l, k) == nullptr) { p.placePad (l, k, list[(size_t) i++]); ++placed; }
        exportMsg = juce::String (placed) + " pads on the dial" + (i < (int) list.size() ? "  |  " + juce::String ((int) list.size() - i) + " left: add rings / turns or spokes" : juce::String());
        edited();
    }
    juce::Rectangle<int> titleArea, spkVal, lanVal, offVal, gridArea, dialArea, statusArea;
    float cellW = 10, cellH = 10;
    int selLane = -1, selSpoke = -1, hoverLane = -1, hoverSpoke = -1, shownLane = -2, shownDeck = -1;
    bool dragOver = false, movePending = false, moving = false, moveCopy = false;
    juce::String shownStatus;
    spokesview::Map map;
    bool mapDirty = true;
    float playX = -1.0f;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastDir;

    std::vector<Pad*> pads() { return { &deckA, &deckB, &absB, &relB, &spkDn, &spkUp, &lanDn, &lanUp, &offDn, &offUp, &master, &trim, &build, &exportB, &clearB, &openB, &saveB }; }

    // vinyle SPOKES (.spokes) : tous les sons, chops, longueurs et reglages, a rouvrir plus tard
    static juce::File vinylDir()
    {
        auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("NINE HANDS").getChildFile ("Spindeck").getChildFile ("Vinyls");
        d.createDirectory();
        return d;
    }
    void saveVinyl()
    {
        chooser = std::make_unique<juce::FileChooser> ("Save SPOKES vinyl", lastVinyl.existsAsFile() ? lastVinyl : vinylDir().getChildFile ("My vinyl.spokes"), "*.spokes");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            f = f.withFileExtension ("spokes");
            lastVinyl = f;
            exportMsg = spin::saveSpokesFile (prj(), f) ? "Vinyl saved: " + f.getFileName() : juce::String ("Could not save the vinyl");
            repaint();
        });
    }
    void openVinyl()
    {
        chooser = std::make_unique<juce::FileChooser> ("Open SPOKES vinyl", vinylDir(), "*.spokes");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult().existsAsFile()) openVinylFile (fc.getResult());
        });
    }
    void openVinylFile (const juce::File& f)
    {
        spin::SpokeProject p;
        if (! spin::loadSpokesFile (p, f)) { exportMsg = "Not a SPOKES vinyl: " + f.getFileName(); repaint(); return; }
        if (p.name.isEmpty()) p.name = f.getFileNameWithoutExtension();
        prj() = p;
        proc.vinylFile[deckIdx()] = f.getFullPathName();
        proc.applyVinylLabel (deckIdx());
        lastVinyl = f;
        exportMsg = "Vinyl opened: " + f.getFileName() + "  -  BUILD & LOAD to put it on the deck";
        edited();
    }
    int deckIdx() const { return juce::jlimit (0, 1, proc.spokesDeck.load()); }
    spin::SpokeProject& prj() { return proc.spokes[deckIdx()]; }

    static int nextSpokes (int s) { static const int v[] = { 2, 3, 4, 6, 8, 12, 16, 24 }; for (int x : v) if (x > s) return x; return 24; }
    static int prevSpokes (int s) { static const int v[] = { 24, 16, 12, 8, 6, 4, 3, 2 }; for (int x : v) if (x < s) return x; return 2; }

    void changed() { mapDirty = true; layoutGrid(); repaint(); }
    // son pose, deplace, retire, gain : si la platine joue deja ce projet, le vinyle suit sans s'arreter
    void edited()
    {
        changed();
        if (proc.isSpokeTrack (deckIdx())) proc.buildSpokes (deckIdx(), true);
    }
    void setMode (int m)
    {
        auto& p = prj();
        if (p.mode == m) return;
        p.mode = m;
        p.lanes = juce::jlimit (1, m == 0 ? spin::kMaxRings : spin::kMaxTurns, p.lanes);
        p.dropOutside(); changed();
    }
    void setSpokes (int s) { auto& p = prj(); p.spokes = juce::jlimit (2, spin::kMaxSpokes, s); p.dropOutside(); changed(); }
    void setLanes (int l) { auto& p = prj(); p.lanes = juce::jlimit (1, p.mode == 0 ? spin::kMaxRings : spin::kMaxTurns, l); p.dropOutside(); changed(); }

    void layoutGrid()
    {
        auto& p = prj();
        cellW = (float) gridArea.getWidth() / (float) p.spokes;
        cellH = juce::jmin (54.0f, (float) gridArea.getHeight() / (float) p.lanes);
    }
    juce::Rectangle<int> cellRect (int l, int k) const
    {
        return juce::Rectangle<float> (gridArea.getX() + k * cellW, gridArea.getY() + l * cellH, cellW, cellH).toNearestInt();
    }
    bool cellAt (juce::Point<int> pt, int& l, int& k)
    {
        auto& p = prj();
        if (! gridArea.contains (pt)) return false;
        k = (int) ((pt.x - gridArea.getX()) / cellW);
        l = (int) ((pt.y - gridArea.getY()) / cellH);
        return k >= 0 && k < p.spokes && l >= 0 && l < p.lanes;
    }
    void hoverAt (juce::Point<int> pt)
    {
        int l = -1, k = -1;
        if (! cellAt (pt, l, k)) l = k = -1;
        if (l != hoverLane || k != hoverSpoke) { hoverLane = l; hoverSpoke = k; repaint (gridArea.expanded (2)); }
    }

    // enveloppe d'un son : crete par tranche de 5 ms depuis l'attaque (silence de tete retire si TRIM)
    const std::vector<float>* envelopeOf (const spin::SpokeSlot& sl) { return spokeEnvelope (proc, sl, prj().trimSilence); }

    const spokesview::Map& currentMap()
    {
        if (mapDirty)
        {
            map = spokesview::Map::fromProject (prj(), [this] (const spin::SpokeSlot& s) { return envelopeOf (s); });
            mapDirty = false;
        }
        return map;
    }

    // depot de plusieurs sons : rayons suivants, puis anneau / tour suivant
    void placeFrom (int l, int k, const juce::StringArray& files)
    {
        auto& p = prj();
        for (auto& f : files)
        {
            if (l >= p.lanes) break;
            if (! juce::File (f).existsAsFile()) continue;
            p.set (l, k, f);
            if (++k >= p.spokes) { k = 0; ++l; }
        }
        edited();
    }

    void renameSlot (int l, int k)
    {
        const auto* s = prj().find (l, k);
        if (s == nullptr) return;
        spinAskName ("Rename sound", spin::slotLabel (*s), [this, l, k] (const juce::String& t)
        {
            for (auto& x : prj().slots) if (x.lane == l && x.spoke == k) x.label = t;
            edited();
        });
    }

    void cellMenu (int l, int k)
    {
        auto& p = prj();
        const auto* s = p.find (l, k);
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoPreset, col::deck (deckIdx()), s != nullptr ? spin::slotLabel (*s) : juce::String ("Empty spoke"),
                        (p.mode == 0 ? "Ring " : "Turn ") + juce::String (l + 1) + "  |  spoke " + juce::String (k + 1));
        const bool hasSel = proc.selected >= 0 && proc.selected < (int) proc.visible.size();
        m.addItem (1, "Put the selected library track here", hasSel);
        m.addItem (2, "Choose file...");
        m.addSeparator();
        for (int i = 0; i < 6; ++i)
        {
            const float db[6] = { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -12.0f };
            m.addItem (10 + i, "Gain " + juce::String (db[i] > 0 ? "+" : "") + juce::String ((int) db[i]) + " dB", s != nullptr, s != nullptr && std::abs (s->gainDb - db[i]) < 0.01f);
        }
        m.addSeparator();
        m.addItem (21, "Rename...", s != nullptr);
        if (s != nullptr) m.addSubMenu ("Colour", spokecolours::menu (100, s->colour));
        m.addItem (20, "Original length", s != nullptr && s->lengthSpokes > 0);
        m.addItem (3, "Clear spoke", s != nullptr);
        m.addItem (4, juce::String ("Clear ") + (p.mode == 0 ? "ring " : "turn ") + juce::String (l + 1));
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, l, k] (int r)
        {
            auto& pp = prj();
            if (const auto* cs = pp.find (l, k))
                if (spokecolours::handle (r, 100, this, "Sound colour  -  " + spin::slotLabel (*cs), cs->colour, spokesview::soundColour (0),
                                          [this, l, k] (juce::uint32 c) { for (auto& x : prj().slots) if (x.lane == l && x.spoke == k) x.colour = c; edited(); }))
                    return;
            if (r == 1 && proc.selected >= 0 && proc.selected < (int) proc.visible.size())
                placeFrom (l, k, { proc.library[(size_t) proc.visible[(size_t) proc.selected]].file.getFullPathName() });
            else if (r == 2) openChooser (l, k);
            else if (r == 3) { pp.clear (l, k); edited(); }
            else if (r == 4) { for (int i = 0; i < pp.spokes; ++i) pp.clear (l, i); edited(); }
            else if (r >= 10 && r < 16) { const float db[6] = { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -12.0f }; pp.setGain (l, k, db[r - 10]); edited(); }
            else if (r == 20) { pp.setLength (l, k, 0.0f, false); edited(); }
            else if (r == 21) renameSlot (l, k);
        });
    }

    void openChooser (int l, int k)
    {
        chooser = std::make_unique<juce::FileChooser> ("Sounds for spoke " + juce::String (k + 1), lastDir, proc.audioFormats().getWildcardForAllFormats());
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                              [this, l, k] (const juce::FileChooser& fc)
                              {
                                  juce::StringArray a;
                                  for (auto& f : fc.getResults()) a.add (f.getFullPathName());
                                  if (! a.isEmpty()) lastDir = fc.getResult().getParentDirectory();
                                  placeFrom (l, k, a);
                              });
    }

    // .wav (pour un DVS ou un dubplate) + carte .png imprimable, dans un dossier choisi
    void exportFiles()
    {
        const int di = deckIdx();
        auto res = proc.spokeResult (di);
        if (res == nullptr || res->track == nullptr) { proc.buildSpokes (di); return; }   // pas encore construit : on construit d'abord
        chooser = std::make_unique<juce::FileChooser> ("Export SPOKES (.wav + map .png)", lastDir.getChildFile ("Spindeck SPOKES.wav"), "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, res, di] (const juce::FileChooser& fc)
                              {
                                  auto wav = fc.getResult();
                                  if (wav == juce::File()) return;
                                  wav = wav.withFileExtension ("wav");
                                  lastDir = wav.getParentDirectory();
                                  const bool ok = spin::exportSpokesWav (proc.spokes[di], *res, wav);
                                  const auto map = spokesview::Map::fromTrack (*res->track);
                                  const auto img = spokesview::renderMap (map, wav.getFileNameWithoutExtension());
                                  auto png = wav.withFileExtension ("png");
                                  png.deleteFile();
                                  bool okPng = false;
                                  if (auto os = png.createOutputStream()) { juce::PNGImageFormat f; okPng = f.writeImageToStream (img, *os); }
                                  exportMsg = ok && okPng ? "Exported " + wav.getFileName() + " + " + png.getFileName() : juce::String ("Export failed");
                                  juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "SPOKES", exportMsg);
                              });
    }
    juce::String exportMsg;
    juce::File lastVinyl;
};

// bibliotheque compacte (editeur du disque) : la bibliotheque musicale + les dossiers de samples ajoutes (+ FOLDER, ou un dossier glisse ici).
// Clic = le son part dans CHOP et se lit (tete de lecture visible), glisser sur un rayon / les pads / CHOP, double-clic = nouveau pad,
// clic sur un dossier = replier / deplier, clic droit = menu
class LibList : public Live, public juce::FileDragAndDropTarget
{
public:
    explicit LibList (SpinProcessor& p) : proc (p), addB ("+ FOLDER", col::text)
    {
        addAndMakeVisible (addB); addB.setCompact (true); addB.setFlat (true);
        addB.onDown = [this] { chooseFolder(); };
        rescan();
    }
    std::function<void (const juce::File&)> onAddPad;
    std::function<void (const juce::File&)> onPick;           // clic : le son part dans CHOP

    void tick()
    {
        addB.tick();
        if (job != nullptr && job->done.load()) { files = std::move (job->files); job = nullptr; rebuild(); }
        if (proc.libraryVersion != shownVersion) { shownVersion = proc.libraryVersion; rebuild(); }
        const auto pv = proc.isPreviewing() && proc.previewPlaying.load() ? proc.previewFile().getFullPathName() : juce::String();
        if (pv != shownPreview) { shownPreview = pv; repaint(); }
    }
    void resized() override
    {
        auto b = getLocalBounds();
        auto head = b.removeFromTop (22);
        addB.setBounds (head.removeFromRight (80).reduced (1, 1));
        b.removeFromTop (3);
        list = b;
    }
    void paint (juce::Graphics& g) override
    {
        painted();
        auto head = getLocalBounds().removeFromTop (22);
        g.setColour (col::text); g.setFont (fnt (12.0f, true));
        g.drawText ("LIBRARY", head.removeFromLeft (70), juce::Justification::centredLeft);
        int n = (int) proc.visible.size();
        for (auto& v : files) n += (int) v.size();
        g.setColour (col::dim); g.setFont (fnt (11.0f));
        g.drawText (juce::String (n) + " sounds" + (job != nullptr ? "  (scanning...)" : ""), head.withTrimmedRight (84), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff15171a)); g.fillRoundedRectangle (list.toFloat(), 4.0f);
        if (dropOver) { g.setColour (col::cue); g.drawRoundedRectangle (list.toFloat().reduced (0.5f), 4.0f, 2.0f); }
        if (rows.empty())
        {
            g.setColour (col::dim);
            g.drawFittedText ("Add a sample folder with + FOLDER\n(or drop a folder here).", list.reduced (8), juce::Justification::centred, 3);
            return;
        }
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (list.reduced (1));
        for (int i = top; i < (int) rows.size(); ++i)
        {
            auto r = rowRect (i);
            if (r.getY() > list.getBottom()) break;
            const auto& row = rows[(size_t) i];
            if (row.header)
            {
                g.setColour (juce::Colour (0xff1d2127)); g.fillRect (r);
                const bool open = ! isCollapsed (row.group);
                juce::Path tri; const float cx = (float) r.getX() + 10.0f, cy = (float) r.getCentreY();
                if (open) tri.addTriangle (cx - 4, cy - 2, cx + 4, cy - 2, cx, cy + 3);
                else      tri.addTriangle (cx - 2, cy - 4, cx - 2, cy + 4, cx + 3, cy);
                g.setColour (col::dim); g.fillPath (tri);
                g.setColour (i == hover ? col::text : col::text.withAlpha (0.85f)); g.setFont (fnt (11.0f, true));
                g.drawText (groupName (row.group), r.withTrimmedLeft (20).withTrimmedRight (40), juce::Justification::centredLeft, true);
                g.setColour (col::dim); g.setFont (fnt (10.5f));
                g.drawText (juce::String (groupSize (row.group)), r.withTrimmedRight (6), juce::Justification::centredRight);
                continue;
            }
            if (i == sel) { g.setColour (col::deckA.withAlpha (0.22f)); g.fillRect (r); }
            else if (i == hover) { g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRect (r); }
            const bool playing = proc.isPreviewing() && proc.previewPlaying.load() && proc.previewFile() == fileOf (row);
            g.setColour (playing ? col::cue : col::text); g.setFont (fnt (11.5f, i == sel));
            g.drawText (nameOf (row), r.withTrimmedLeft (18).withTrimmedRight (44), juce::Justification::centredLeft, true);
            g.setColour (col::dim); g.setFont (fnt (10.5f));
            g.drawText (fileOf (row).getFileExtension().substring (1).toUpperCase(), r.withTrimmedRight (6), juce::Justification::centredRight);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { const int h = rowAt (e.getPosition()); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = rowAt (e.getPosition());
        if (i < 0) return;
        const auto row = rows[(size_t) i];
        if (row.header)
        {
            if (e.mods.isPopupMenu()) { folderMenu (row.group); return; }
            const auto key = groupKey (row.group);
            if (collapsed().contains (key)) collapsed().removeString (key); else collapsed().add (key);
            sel = -1;
            rebuild();
            return;
        }
        sel = i; repaint();
        const auto f = fileOf (row);
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            spinMenuHeader (m, NineHandsMenu::icoLoad, col::deckA, f.getFileNameWithoutExtension(), row.group < 0 ? juce::String ("Library") : groupName (row.group));
            m.addItem (1, "Listen");
            m.addItem (3, "Open in CHOP");
            m.addItem (2, "Add as pad");
            m.addSeparator();
            m.addItem (4, "Show in folder");
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, f] (int r)
            {
                if (r == 1) proc.startPreview (f);
                else if (r == 2 && onAddPad) onAddPad (f);
                else if (r == 3 && onPick) onPick (f);
                else if (r == 4) f.revealToUser();
            });
            return;
        }
        if (onPick) onPick (f); else proc.startPreview (f);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (sel < 0 || sel >= (int) rows.size() || rows[(size_t) sel].header || e.getDistanceFromDragStart() < 5) return;
        if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! dc->isDragAndDropActive()) dc->startDragging ("file:" + fileOf (rows[(size_t) sel]).getFullPathName(), this);
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int i = rowAt (e.getPosition());
        if (i >= 0 && ! rows[(size_t) i].header && onAddPad) onAddPad (fileOf (rows[(size_t) i]));
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        top = juce::jlimit (0, juce::jmax (0, (int) rows.size() - visibleRows()), top - (int) std::round (w.deltaY * 6.0f));
        repaint();
    }
    // un dossier glisse depuis l'explorateur devient un dossier de samples
    bool isInterestedInFileDrag (const juce::StringArray& fs) override { for (auto& f : fs) if (juce::File (f).isDirectory()) return true; return false; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dropOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropOver = false; repaint(); }
    void filesDropped (const juce::StringArray& fs, int, int) override
    {
        dropOver = false;
        for (auto& f : fs) if (juce::File (f).isDirectory()) addFolder (juce::File (f));
        repaint();
    }

private:
    struct Row { bool header = false; int group = -1, index = 0; };          // group -1 = bibliotheque musicale
    struct Job { std::vector<std::vector<juce::File>> files; std::atomic<bool> done { false }; };
    SpinProcessor& proc;
    Pad addB;
    juce::Rectangle<int> list;
    std::vector<Row> rows;
    std::vector<std::vector<juce::File>> files;                               // un tableau par dossier de samples
    std::shared_ptr<Job> job;
    int top = 0, sel = -1, hover = -1, shownVersion = -1;
    bool dropOver = false;
    juce::String shownPreview;
    std::unique_ptr<juce::FileChooser> chooser;
    static constexpr int kRow = 20;

    static juce::StringArray& collapsed() { static juce::StringArray c; return c; }
    static const juce::StringArray& folders() { return spokeprefs::get().sampleFolders; }
    juce::String groupKey (int gi) const { return gi < 0 ? juce::String ("#library") : folders()[gi]; }
    bool isCollapsed (int gi) const { return collapsed().contains (groupKey (gi)); }
    juce::String groupName (int gi) const { return gi < 0 ? juce::String ("MUSIC LIBRARY") : juce::File (folders()[gi]).getFileName(); }
    int groupSize (int gi) const { return gi < 0 ? (int) proc.visible.size() : (gi < (int) files.size() ? (int) files[(size_t) gi].size() : 0); }
    juce::File fileOf (const Row& r) const
    {
        if (r.group < 0) return r.index < (int) proc.visible.size() ? proc.library[(size_t) proc.visible[(size_t) r.index]].file : juce::File();
        return r.group < (int) files.size() && r.index < (int) files[(size_t) r.group].size() ? files[(size_t) r.group][(size_t) r.index] : juce::File();
    }
    juce::String nameOf (const Row& r) const
    {
        if (r.group < 0)
        {
            const auto& e = proc.library[(size_t) proc.visible[(size_t) r.index]];
            return e.artist.isNotEmpty() ? e.artist + " - " + e.title : e.title;
        }
        const auto f = fileOf (r);
        const auto rel = f.getParentDirectory().getRelativePathFrom (juce::File (folders()[r.group]));
        return (rel == "." || rel.isEmpty() ? juce::String() : rel.replaceCharacter ('\\', '/') + "/") + f.getFileNameWithoutExtension();
    }
    void rebuild()
    {
        rows.clear();
        auto group = [this] (int gi)
        {
            if (gi >= 0 || ! proc.visible.empty()) rows.push_back ({ true, gi, 0 });
            if (isCollapsed (gi)) return;
            for (int i = 0; i < groupSize (gi); ++i) rows.push_back ({ false, gi, i });
        };
        for (int gi = 0; gi < folders().size(); ++gi) group (gi);           // dossiers de samples d'abord
        group (-1);
        top = juce::jlimit (0, juce::jmax (0, (int) rows.size() - visibleRows()), top);
        if (sel >= (int) rows.size()) sel = -1;
        repaint();
    }
    void rescan()
    {
        auto j = std::make_shared<Job>();
        job = j;
        const auto paths = folders();
        std::thread ([j, paths]
        {
            for (auto& p : paths)
            {
                std::vector<juce::File> v;
                if (juce::File::isAbsolutePath (p) && juce::File (p).isDirectory())
                    for (const auto& e : juce::RangedDirectoryIterator (juce::File (p), true, "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg", juce::File::findFiles))
                    {
                        v.push_back (e.getFile());
                        if (v.size() >= 5000) break;
                    }
                std::sort (v.begin(), v.end(), [] (const juce::File& a, const juce::File& b) { return a.getFullPathName().compareNatural (b.getFullPathName()) < 0; });
                j->files.push_back (std::move (v));
            }
            j->done = true;
        }).detach();
        repaint();
    }
    void addFolder (const juce::File& d)
    {
        auto& pf = spokeprefs::get();
        if (! d.isDirectory() || pf.sampleFolders.contains (d.getFullPathName())) return;
        pf.sampleFolders.add (d.getFullPathName());
        spokeprefs::save();
        rescan();
    }
    void chooseFolder()
    {
        chooser = std::make_unique<juce::FileChooser> ("Sample folder", juce::File::getSpecialLocation (juce::File::userMusicDirectory));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [this] (const juce::FileChooser& fc) { if (fc.getResult().isDirectory()) addFolder (fc.getResult()); });
    }
    void folderMenu (int gi)
    {
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoLoad, col::deckA, groupName (gi), gi < 0 ? juce::String ("Music library") : folders()[gi]);
        m.addItem (1, isCollapsed (gi) ? "Unfold" : "Fold");
        if (gi >= 0)
        {
            m.addItem (2, "Rescan");
            m.addItem (3, "Show in folder");
            m.addSeparator();
            m.addItem (4, "Remove from the library");
        }
        m.addSeparator();
        m.addItem (5, "Add a sample folder...");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, gi] (int r)
        {
            const auto key = groupKey (gi);
            if (r == 1) { if (collapsed().contains (key)) collapsed().removeString (key); else collapsed().add (key); rebuild(); }
            else if (r == 2) rescan();
            else if (r == 3) juce::File (key).revealToUser();
            else if (r == 4) { spokeprefs::get().sampleFolders.removeString (key); spokeprefs::save(); files.clear(); rows.clear(); rescan(); }
            else if (r == 5) chooseFolder();
        });
    }
    juce::Rectangle<int> rowRect (int i) const { return { list.getX() + 1, list.getY() + 2 + (i - top) * kRow, list.getWidth() - 2, kRow }; }
    int visibleRows() const { return juce::jmax (1, (list.getHeight() - 4) / kRow); }
    int rowAt (juce::Point<int> p) const
    {
        if (! list.contains (p)) return -1;
        const int i = top + (p.y - list.getY() - 2) / kRow;
        return i >= 0 && i < (int) rows.size() ? i : -1;
    }
};

//==============================================================================
// inspecteur du son (editeur du disque) : actions en icones + gain en barre
class SoundAction : public juce::Component
{
public:
    enum Icon { PlayIcon, OriginalIcon, StretchIcon, ColourIcon, RemoveIcon, NewIcon, SaveIcon, SaveAsIcon, DuplicateIcon, ImageIcon };
    SoundAction (Icon i, juce::String t, juce::Colour c) : icon (i), text (std::move (t)), colour (c) {}
    std::function<void()> onClick;
    std::function<bool()> isLit;
    juce::Colour swatch;                                         // pastille de l'icone couleur

    void paint (juce::Graphics& g) override
    {
        const bool lit = isLit && isLit();
        auto b = getLocalBounds().toFloat().reduced (2.0f, 1.0f);
        if (lit || hover || down)
        {
            g.setColour (lit ? colour.withAlpha (down ? 0.32f : 0.20f) : juce::Colours::white.withAlpha (down ? 0.10f : 0.06f));
            g.fillRoundedRectangle (b, 8.0f);
        }
        const auto c = isEnabled() ? (lit || hover ? colour.brighter (0.2f) : colour.withMultipliedAlpha (0.85f)) : col::faint;
        auto ib = b.removeFromTop (b.getHeight() * 0.62f);
        const auto ic = ib.withSizeKeepingCentre (18.0f, 18.0f).translated (0, 2.0f);
        drawIcon (g, ic, c);
        g.setColour (c); g.setFont (fnt (9.5f, true));
        g.drawFittedText (text, b.toNearestInt(), juce::Justification::centredTop, 1, 0.8f);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { down = true; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        down = false; repaint();
        if (isEnabled() && getLocalBounds().contains (e.getPosition()) && onClick) onClick();
    }

private:
    Icon icon;
    juce::String text;
    juce::Colour colour;
    bool hover = false, down = false;

    void drawIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) const
    {
        const juce::PathStrokeType st (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight(), cy = r.getCentreY();
        juce::Path p;
        g.setColour (c);
        switch (icon)
        {
            case PlayIcon:
                p.addTriangle (x + w * 0.28f, y + h * 0.15f, x + w * 0.28f, y + h * 0.85f, x + w * 0.86f, cy);
                g.fillPath (p);
                break;
            case OriginalIcon:                                   // |<-->|
                p.startNewSubPath (x + 1, y + h * 0.2f); p.lineTo (x + 1, y + h * 0.8f);
                p.startNewSubPath (x + w - 1, y + h * 0.2f); p.lineTo (x + w - 1, y + h * 0.8f);
                p.startNewSubPath (x + 4, cy); p.lineTo (x + w - 4, cy);
                p.startNewSubPath (x + 8, cy - 4); p.lineTo (x + 4, cy); p.lineTo (x + 8, cy + 4);
                p.startNewSubPath (x + w - 8, cy - 4); p.lineTo (x + w - 4, cy); p.lineTo (x + w - 8, cy + 4);
                g.strokePath (p, st);
                break;
            case StretchIcon:                                    // <- ~~~ ->
            {
                p.startNewSubPath (x + 5, cy - 4); p.lineTo (x + 1, cy); p.lineTo (x + 5, cy + 4);
                p.startNewSubPath (x + w - 5, cy - 4); p.lineTo (x + w - 1, cy); p.lineTo (x + w - 5, cy + 4);
                p.startNewSubPath (x + 1, cy); p.lineTo (x + w * 0.36f, cy);
                p.startNewSubPath (x + w * 0.64f, cy); p.lineTo (x + w - 1, cy);
                g.strokePath (p, st);
                g.fillRoundedRectangle (juce::Rectangle<float> (w * 0.18f, h * 0.62f).withCentre (r.getCentre()), 1.5f);   // le son, etire vers les deux cotes
                break;
            }
            case ColourIcon:
                g.setColour (swatch); g.fillEllipse (r.reduced (1.5f));
                g.setColour (c); g.drawEllipse (r.reduced (1.5f), 1.4f);
                break;
            case RemoveIcon:                                     // corbeille
                p.startNewSubPath (x + 2, y + h * 0.24f); p.lineTo (x + w - 2, y + h * 0.24f);
                p.startNewSubPath (x + w * 0.38f, y + h * 0.24f); p.lineTo (x + w * 0.40f, y + h * 0.08f); p.lineTo (x + w * 0.60f, y + h * 0.08f); p.lineTo (x + w * 0.62f, y + h * 0.24f);
                p.startNewSubPath (x + w * 0.2f, y + h * 0.32f); p.lineTo (x + w * 0.26f, y + h * 0.94f); p.lineTo (x + w * 0.74f, y + h * 0.94f); p.lineTo (x + w * 0.8f, y + h * 0.32f);
                p.startNewSubPath (x + w * 0.42f, y + h * 0.45f); p.lineTo (x + w * 0.43f, y + h * 0.8f);
                p.startNewSubPath (x + w * 0.58f, y + h * 0.45f); p.lineTo (x + w * 0.57f, y + h * 0.8f);
                g.strokePath (p, st);
                break;
            case NewIcon:                                        // feuille + plus
            case DuplicateIcon:                                  // deux feuilles
            {
                auto sheet = [&] (juce::Rectangle<float> q)
                {
                    juce::Path f;
                    f.startNewSubPath (q.getX(), q.getY()); f.lineTo (q.getRight() - 4, q.getY()); f.lineTo (q.getRight(), q.getY() + 4);
                    f.lineTo (q.getRight(), q.getBottom()); f.lineTo (q.getX(), q.getBottom()); f.closeSubPath();
                    g.strokePath (f, st);
                };
                if (icon == DuplicateIcon)
                {
                    sheet ({ x + 1, y + 1, w * 0.62f, h * 0.74f });
                    sheet ({ x + w * 0.34f, y + h * 0.24f, w * 0.62f, h * 0.74f });
                }
                else
                {
                    sheet ({ x + w * 0.16f, y + 1, w * 0.68f, h - 2 });
                    p.startNewSubPath (x + w * 0.5f, y + h * 0.36f); p.lineTo (x + w * 0.5f, y + h * 0.72f);
                    p.startNewSubPath (x + w * 0.32f, y + h * 0.54f); p.lineTo (x + w * 0.68f, y + h * 0.54f);
                    g.strokePath (p, st);
                }
                break;
            }
            case SaveIcon:                                       // disquette
            case SaveAsIcon:                                     // disquette + crayon
            {
                const auto q = icon == SaveAsIcon ? r.reduced (0.5f).withTrimmedRight (4).withTrimmedBottom (4) : r.reduced (1.5f);
                p.startNewSubPath (q.getX(), q.getY()); p.lineTo (q.getRight() - 4, q.getY()); p.lineTo (q.getRight(), q.getY() + 4);
                p.lineTo (q.getRight(), q.getBottom()); p.lineTo (q.getX(), q.getBottom()); p.closeSubPath();
                p.addRectangle (q.getX() + q.getWidth() * 0.25f, q.getY(), q.getWidth() * 0.45f, q.getHeight() * 0.3f);
                g.strokePath (p, st);
                g.fillRect (juce::Rectangle<float> (q.getWidth() * 0.5f, q.getHeight() * 0.26f).withCentre ({ q.getCentreX(), q.getBottom() - q.getHeight() * 0.22f }));
                if (icon == SaveAsIcon)
                {
                    juce::Path pen;
                    pen.startNewSubPath (x + w - 1, y + h * 0.55f); pen.lineTo (x + w * 0.55f, y + h - 1);
                    g.strokePath (pen, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                break;
            }
            case ImageIcon:                                      // cadre photo, montagne et soleil
                p.addRoundedRectangle (r.reduced (1.0f, 2.5f), 2.0f);
                g.strokePath (p, st);
                {
                    juce::Path m;
                    m.startNewSubPath (x + 2.5f, y + h * 0.78f); m.lineTo (x + w * 0.4f, y + h * 0.45f); m.lineTo (x + w * 0.6f, y + h * 0.65f);
                    m.lineTo (x + w * 0.72f, y + h * 0.55f); m.lineTo (x + w - 2.5f, y + h * 0.75f);
                    g.strokePath (m, st);
                    g.fillEllipse (x + w * 0.62f, y + h * 0.26f, 3.2f, 3.2f);
                }
                break;
        }
    }
};

// gain du son : barre de -24 a +12 dB (repere a 0), glisser pour regler, double-clic = 0 dB, molette = pas de 0,5 dB
class GainBar : public juce::Component
{
public:
    std::function<void (float)> onCommit;
    void setValue (float db, juce::Colour c) { if (! dragging && (std::abs (db - value) > 1e-4f || c != colour)) { value = db; colour = c; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (col::dim); g.setFont (fnt (10.0f, true));
        g.drawText ("GAIN", b.removeFromLeft (38), juce::Justification::centredLeft);
        const auto txt = b.removeFromRight (58);
        g.setColour (col::text); g.setFont (fnt (12.0f, true));
        g.drawText ((value > 0.05f ? "+" : "") + juce::String (value, 1) + " dB", txt, juce::Justification::centredRight);
        track = b.reduced (4.0f, 0).withSizeKeepingCentre (b.getWidth() - 8.0f, 4.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f)); g.fillRoundedRectangle (track, 2.0f);
        const float x0 = xOf (0.0f), xv = xOf (value);
        g.setColour (colour.withAlpha (0.9f));
        g.fillRoundedRectangle (juce::Rectangle<float> (juce::jmin (x0, xv), track.getY(), std::abs (xv - x0), track.getHeight()), 2.0f);
        g.setColour (col::dim); g.fillRect (x0 - 0.5f, track.getY() - 4.0f, 1.0f, track.getHeight() + 8.0f);
        g.setColour (juce::Colours::white); g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ xv, track.getCentreY() }));
        g.setColour (colour); g.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ xv, track.getCentreY() }), 2.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override { dragging = true; setFrom (e.position.x); }
    void mouseDrag (const juce::MouseEvent& e) override { setFrom (e.position.x); }
    void mouseUp (const juce::MouseEvent&) override { dragging = false; if (onCommit) onCommit (value); }
    void mouseDoubleClick (const juce::MouseEvent&) override { value = 0.0f; repaint(); if (onCommit) onCommit (value); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        value = juce::jlimit (kMin, kMax, value + (w.deltaY > 0 ? 0.5f : -0.5f));
        repaint();
        if (onCommit) onCommit (value);
    }

private:
    static constexpr float kMin = -24.0f, kMax = 12.0f;
    float value = 0.0f;
    bool dragging = false;
    juce::Colour colour { col::cue };
    juce::Rectangle<float> track;
    float xOf (float db) const { return track.getX() + (db - kMin) / (kMax - kMin) * track.getWidth(); }
    void setFrom (float x)
    {
        if (track.getWidth() <= 0) return;
        value = juce::jlimit (kMin, kMax, std::round ((kMin + (x - track.getX()) / track.getWidth() * (kMax - kMin)) * 2.0f) / 2.0f);
        repaint();
    }
};

//==============================================================================
// mes vinyles (editeur du disque, a droite) : le vinyle de la platine (nom, couleur et image du centre), enregistrer / enregistrer sous /
// dupliquer / nouveau, et la liste des vinyles du dossier choisi (clic = sur la platine, clic droit = renommer, dupliquer, supprimer...)
class VinylManager : public Live
{
public:
    VinylManager (SpinProcessor& p, std::function<int()> deckFn)
        : proc (p), deckOf (std::move (deckFn)), folderB ("FOLDER...", col::dim),
          newA (SoundAction::NewIcon, "NEW", col::text), saveA (SoundAction::SaveIcon, "SAVE", col::cue),
          saveAsA (SoundAction::SaveAsIcon, "SAVE AS", col::text), dupA (SoundAction::DuplicateIcon, "COPY", col::text),
          colA (SoundAction::ColourIcon, "COLOUR", col::text), imgA (SoundAction::ImageIcon, "IMAGE", col::text)
    {
        addAndMakeVisible (folderB); folderB.setCompact (true); folderB.setFlat (true);
        for (auto* a : actions()) addAndMakeVisible (a);
        folderB.onDown = [this] { folderMenu(); };
        newA.onClick = [this] { newVinyl(); };
        saveA.onClick = [this] { save(); };
        saveAsA.onClick = [this] { saveAs (false); };
        dupA.onClick = [this] { saveAs (true); };
        colA.onClick = [this] { pickCentreColour(); };
        imgA.onClick = [this] { imageMenu(); };
        imgA.isLit = [this] { return prj().labelImage.isNotEmpty(); };
    }
    std::function<void()> onLoaded;                       // le vinyle de la platine a change

    void tick()
    {
        folderB.tick();
        const auto colNow = prj().labelColour != 0 ? juce::Colour (prj().labelColour) : col::deck (deck());
        if (colA.swatch != colNow) { colA.swatch = colNow; colA.repaint(); }
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastScan > 1500 || lastScan == 0) { lastScan = now; scan(); }
        const auto& p = prj();
        const auto sig = juce::String (deck()) + p.name + "|" + proc.vinylFile[deck()] + "|" + p.labelImage + "|" + juce::String ((juce::int64) p.labelColour)
                       + "|" + juce::String ((int) p.slots.size()) + "|" + juce::String (proc.labelVersion.load()) + "|" + msg;
        if (sig != shownSig) { shownSig = sig; repaint(); for (auto* a : actions()) a->repaint(); }
        if (msg.isNotEmpty() && now > msgUntil) { msg.clear(); repaint(); }
    }
    void resized() override
    {
        auto b = getLocalBounds();
        auto head = b.removeFromTop (22);
        folderB.setBounds (head.removeFromRight (78).reduced (1, 1));
        titleArea = head;
        pathArea = b.removeFromTop (16);
        b.removeFromTop (4);
        card = b.removeFromTop (84);
        b.removeFromTop (8);
        // une ligne d'icones : le fichier (4) | le centre du vinyle (2), separes par un trait
        auto row = b.removeFromTop (48);
        const int w = (row.getWidth() - 13) / 6;
        for (auto* a : { &newA, &saveA, &saveAsA, &dupA }) a->setBounds (row.removeFromLeft (w));
        sepX = row.getX() + 6;
        row.removeFromLeft (13);
        colA.setBounds (row.removeFromLeft (w));
        imgA.setBounds (row.removeFromLeft (w));
        b.removeFromTop (8);
        listHead = b.removeFromTop (16);
        list = b;
    }
    void paint (juce::Graphics& g) override
    {
        painted();
        const int d = deck();
        const auto& p = prj();
        g.setColour (col::text); g.setFont (fnt (12.0f, true));
        g.drawText ("VINYLS", titleArea, juce::Justification::centredLeft);
        g.setColour (col::dim); g.setFont (fnt (10.5f));
        g.drawFittedText (spokeprefs::vinylFolder().getFullPathName(), pathArea, juce::Justification::centredLeft, 1, 0.7f);

        // carte du vinyle de la platine
        g.setColour (col::panel); g.fillRoundedRectangle (card.toFloat(), 6.0f);
        // (pas de cadre : le fond suffit)
        auto c = card.reduced (10, 8);
        centreArea = c.removeFromLeft (c.getHeight());
        drawCentre (g, centreArea.toFloat(), p.labelColour != 0 ? juce::Colour (p.labelColour) : col::deck (d), p.labelImage);
        c.removeFromLeft (10);
        nameArea = c.removeFromTop (24);
        g.setColour (p.name.isNotEmpty() ? col::text : col::dim); g.setFont (fnt (16.0f, true));
        g.drawFittedText (p.name.isNotEmpty() ? p.name : juce::String ("Untitled vinyl"), nameArea, juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (col::dim); g.setFont (fnt (11.0f));
        const juce::File cur = current();
        g.drawFittedText (cur.existsAsFile() ? cur.getFileName() : juce::String ("Not saved yet"), c.removeFromTop (16), juce::Justification::centredLeft, 1, 0.8f);
        g.drawText (juce::String ((int) p.slots.size()) + " sounds  |  " + (p.mode == 0 ? "ABS  " : "REL  ") + juce::String (p.lanes) + (p.mode == 0 ? " rings" : " turns"),
                    c.removeFromTop (16), juce::Justification::centredLeft);
        g.setColour (msg.isNotEmpty() ? col::cue : col::faint); g.setFont (fnt (10.5f));
        g.drawText (msg.isNotEmpty() ? msg : juce::String ("Click the name to rename it"), c.removeFromTop (14), juce::Justification::centredLeft);

        // separateur des icones, titre de la liste
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillRect ((float) sepX, (float) newA.getY() + 8.0f, 1.0f, (float) newA.getHeight() - 16.0f);
        g.setColour (col::dim); g.setFont (fnt (10.0f, true));
        g.drawText ("IN THIS FOLDER  (" + juce::String ((int) entries.size()) + ")", listHead, juce::Justification::centredLeft);

        // vinyles du dossier
        g.setColour (juce::Colour (0xff15171a)); g.fillRoundedRectangle (list.toFloat(), 4.0f);
        // (pas de cadre : le fond suffit)
        if (entries.empty())
        {
            g.setColour (col::dim); g.setFont (fnt (11.0f));
            g.drawFittedText ("No vinyl in this folder yet: SAVE the deck vinyl.", list.reduced (8), juce::Justification::centred, 3);
            return;
        }
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (list.reduced (1));
        for (int i = top; i < (int) entries.size(); ++i)
        {
            auto r = rowRect (i);
            if (r.getY() > list.getBottom()) break;
            const auto& e = entries[(size_t) i];
            const bool loaded = e.file == cur;
            if (loaded) { g.setColour (col::deck (d).withAlpha (0.22f)); g.fillRect (r); }
            else if (i == hover) { g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRect (r); }
            g.setColour (e.colour != 0 ? juce::Colour (e.colour) : juce::Colour (0xff5a616b));
            g.fillEllipse ((float) r.getX() + 7, r.getCentreY() - 6.0f, 12, 12);
            g.setColour (juce::Colour (0xff15171a)); g.fillEllipse ((float) r.getX() + 11.5f, r.getCentreY() - 1.5f, 3, 3);
            g.setColour (loaded ? col::deck (d) : col::text); g.setFont (fnt (12.0f, loaded));
            g.drawText (e.name, r.withTrimmedLeft (26).withTrimmedRight (60), juce::Justification::centredLeft, true);
            g.setColour (col::dim); g.setFont (fnt (10.5f));
            g.drawText (juce::String (e.sounds) + " snd", r.withTrimmedRight (6), juce::Justification::centredRight);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = rowAt (e.getPosition());
        if (h != hover) { hover = h; repaint (list); }
        setMouseCursor (nameArea.contains (e.getPosition()) || centreArea.contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint (list); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (nameArea.contains (e.getPosition())) { rename(); return; }
        if (centreArea.contains (e.getPosition())) { centreMenu(); return; }
        const int i = rowAt (e.getPosition());
        if (i < 0) return;
        const auto f = entries[(size_t) i].file;
        if (e.mods.isPopupMenu()) rowMenu (f, entries[(size_t) i].name);
        else loadFile (f);
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        top = juce::jlimit (0, juce::jmax (0, (int) entries.size() - visibleRows()), top - (int) std::round (w.deltaY * 6.0f));
        repaint (list);
    }

    // le vinyle choisi part sur la platine (sans s'arreter si elle joue deja un vinyle SPOKES)
    void loadFile (const juce::File& f)
    {
        spin::SpokeProject p;
        if (! spin::loadSpokesFile (p, f)) { say ("Not a SPOKES vinyl"); return; }
        if (p.name.isEmpty()) p.name = f.getFileNameWithoutExtension();
        const int d = deck();
        proc.spokes[d] = p;
        proc.vinylFile[d] = f.getFullPathName();
        proc.applyVinylLabel (d);
        proc.buildSpokes (d, proc.isSpokeTrack (d));
        say ("Loaded on deck " + juce::String (d == 0 ? "A" : "B"));
        if (onLoaded) onLoaded();
    }

private:
    struct Entry { juce::File file; juce::String name; juce::uint32 colour = 0; int sounds = 0; juce::Time mod; };
    SpinProcessor& proc;
    std::function<int()> deckOf;
    Pad folderB;
    SoundAction newA, saveA, saveAsA, dupA, colA, imgA;
    juce::Rectangle<int> titleArea, pathArea, card, centreArea, nameArea, list, listHead;
    int sepX = 0;
    std::vector<Entry> entries;
    std::map<juce::String, Entry> cache;
    juce::String shownSig, msg;
    juce::uint32 lastScan = 0, msgUntil = 0;
    int top = 0, hover = -1;
    std::unique_ptr<juce::FileChooser> chooser;
    static constexpr int kRow = 24;

    std::vector<SoundAction*> actions() { return { &newA, &saveA, &saveAsA, &dupA, &colA, &imgA }; }
    int deck() const { return juce::jlimit (0, 1, deckOf ? deckOf() : 0); }
    spin::SpokeProject& prj() { return proc.spokes[deck()]; }
    juce::File current() const
    {
        const auto& s = proc.vinylFile[deck()];
        return juce::File::isAbsolutePath (s) ? juce::File (s) : juce::File();
    }
    void say (const juce::String& m) { msg = m; msgUntil = juce::Time::getMillisecondCounter() + 2500; repaint(); }
    juce::Rectangle<int> rowRect (int i) const { return { list.getX() + 1, list.getY() + 2 + (i - top) * kRow, list.getWidth() - 2, kRow }; }
    int visibleRows() const { return juce::jmax (1, (list.getHeight() - 4) / kRow); }
    int rowAt (juce::Point<int> pt) const
    {
        if (! list.contains (pt)) return -1;
        const int i = top + (pt.y - list.getY() - 2) / kRow;
        return i >= 0 && i < (int) entries.size() ? i : -1;
    }

    static void drawCentre (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, const juce::String& image)
    {
        r = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight()));
        g.setColour (juce::Colour (0xff0b0c0e)); g.fillEllipse (r);                         // le disque autour
        auto lab = r.reduced (r.getWidth() * 0.14f);
        g.setColour (c); g.fillEllipse (lab);
        if (image.isNotEmpty() && juce::File::isAbsolutePath (image))
        {
            const auto img = juce::ImageCache::getFromFile (juce::File (image));
            if (img.isValid())
            {
                juce::Graphics::ScopedSaveState ss (g);
                juce::Path clip; clip.addEllipse (lab); g.reduceClipRegion (clip);
                const float s = juce::jmax (lab.getWidth() / img.getWidth(), lab.getHeight() / img.getHeight());
                g.drawImageTransformed (img, juce::AffineTransform::scale (s).translated (lab.getCentreX() - img.getWidth() * s * 0.5f, lab.getCentreY() - img.getHeight() * s * 0.5f));
            }
        }
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawEllipse (lab, 1.0f);
        g.setColour (juce::Colour (0xffc8ccd2)); g.fillEllipse (r.withSizeKeepingCentre (5, 5));
    }

    void scan()
    {
        const auto dir = spokeprefs::vinylFolder();
        std::vector<Entry> v;
        for (const auto& it : juce::RangedDirectoryIterator (dir, false, "*.spokes", juce::File::findFiles))
        {
            const auto f = it.getFile();
            const auto mod = f.getLastModificationTime();
            auto c = cache.find (f.getFullPathName());
            if (c == cache.end() || c->second.mod != mod)
            {
                Entry e; e.file = f; e.mod = mod; e.name = f.getFileNameWithoutExtension();
                if (auto x = juce::XmlDocument::parse (f))
                {
                    if (x->getStringAttribute ("name").isNotEmpty()) e.name = x->getStringAttribute ("name");
                    e.colour = (juce::uint32) x->getStringAttribute ("labelColour").getHexValue64();
                    e.sounds = x->getNumChildElements() - [&] { int n = 0; for (auto* ch : x->getChildWithTagNameIterator ("PAD")) { juce::ignoreUnused (ch); ++n; } return n; }();
                }
                c = cache.insert_or_assign (f.getFullPathName(), e).first;
            }
            v.push_back (c->second);
        }
        std::sort (v.begin(), v.end(), [] (const Entry& a, const Entry& b) { return a.name.compareNatural (b.name) < 0; });
        bool same = v.size() == entries.size();
        for (size_t i = 0; same && i < v.size(); ++i) same = v[i].file == entries[i].file && v[i].mod == entries[i].mod && v[i].name == entries[i].name;
        if (! same) { entries = std::move (v); top = juce::jlimit (0, juce::jmax (0, (int) entries.size() - visibleRows()), top); repaint(); }
    }
    void rescanNow() { lastScan = 0; }

    juce::File newFileFor (const juce::String& name) const
    {
        auto f = spokeprefs::vinylFolder().getChildFile (juce::File::createLegalFileName (name.isNotEmpty() ? name : juce::String ("Vinyl"))).withFileExtension ("spokes");
        return f.exists() ? f.getNonexistentSibling (true) : f;
    }
    // les cases des banques de vinyles suivent un fichier renomme
    static void followRename (const juce::File& from, const juce::File& to, const juce::String& name)
    {
        bool any = false;
        for (auto& s : vinylbank::slots())
            if (s.file.isNotEmpty() && juce::File::isAbsolutePath (s.file) && juce::File (s.file) == from) { s.file = to.getFullPathName(); s.name = name; any = true; }
        if (any) vinylbank::save();
    }

    void save()
    {
        const auto f = current();
        if (! f.existsAsFile()) { saveAs (false); return; }
        say (spin::saveSpokesFile (prj(), f) ? "Saved" : "Could not save");
        rescanNow();
    }
    // enregistrer sous / dupliquer : une copie avec un autre nom, qui devient le vinyle de la platine (a modifier ensuite)
    void saveAs (bool duplicate)
    {
        const auto& p = prj();
        const auto base = p.name.isNotEmpty() ? p.name : juce::String ("My vinyl");
        const int d = deck();
        spinAskName (duplicate ? "Duplicate vinyl" : "Save vinyl as", duplicate ? base + " copy" : base, [this, d, duplicate] (const juce::String& t)
        {
            if (t.trim().isEmpty()) return;
            auto& pr = proc.spokes[d];
            pr.name = t.trim();
            const auto f = newFileFor (pr.name);
            if (! spin::saveSpokesFile (pr, f)) { say ("Could not save"); return; }
            proc.vinylFile[d] = f.getFullPathName();
            proc.applyVinylLabel (d);
            say (duplicate ? "Duplicated: now editing the copy" : "Saved");
            rescanNow();
        });
    }
    void newVinyl()
    {
        const int d = deck();
        auto& old = proc.spokes[d];
        spin::SpokeProject n;
        n.mode = old.mode; n.spokes = old.spokes; n.lanes = old.lanes; n.offsetDeg = old.offsetDeg; n.master = old.master; n.trimSilence = old.trimSilence;
        for (int b = 0; b < spin::kPadBanks; ++b) n.pads[b] = old.pads[b];       // les pads restent : on compose un autre vinyle avec
        n.name = "New vinyl";
        proc.spokes[d] = n;
        proc.vinylFile[d] = {};
        proc.applyVinylLabel (d);
        say ("New vinyl: drag pads onto the dial");
        if (onLoaded) onLoaded();
    }
    void rename()
    {
        const int d = deck();
        spinAskName ("Vinyl name", prj().name, [this, d] (const juce::String& t)
        {
            const auto name = t.trim();
            if (name.isEmpty()) return;
            auto& pr = proc.spokes[d];
            pr.name = name;
            auto f = current();
            if (f.existsAsFile())
            {
                const auto nf = f.getSiblingFile (juce::File::createLegalFileName (name)).withFileExtension ("spokes");
                if (nf != f && ! nf.exists() && f.moveFileTo (nf)) { followRename (f, nf, name); proc.vinylFile[d] = nf.getFullPathName(); f = nf; }
                spin::saveSpokesFile (pr, f);
            }
            proc.applyVinylLabel (d);
            rescanNow();
            repaint();
        });
    }
    void setCentreColour (int d, juce::uint32 c)
    {
        proc.spokes[d].labelColour = c;
        proc.labels[d].colour = c;
        if (proc.spokes[d].name.isNotEmpty()) proc.labels[d].title = proc.spokes[d].name;
        ++proc.labelVersion;
        repaint();
    }
    void pickCentreColour()
    {
        const int d = deck();
        juce::Component::SafePointer<VinylManager> sp (this);
        spinPickColour (this, "Vinyl centre colour", prj().labelColour != 0 ? juce::Colour (prj().labelColour) : col::deck (d),
                        [sp, d] (juce::uint32 c) { if (sp != nullptr) sp->setCentreColour (d, c); });
    }
    void centreMenu()
    {
        const int d = deck();
        const auto& p = prj();
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoSettings, p.labelColour != 0 ? juce::Colour (p.labelColour) : col::deck (d), "Vinyl centre", p.name.isNotEmpty() ? p.name : juce::String ("Untitled vinyl"));
        m.addItem (1, "Centre colour...");
        m.addItem (2, "Deck colour (default)", p.labelColour != 0);
        m.addSeparator();
        m.addItem (3, "Import image...");
        m.addItem (4, "Remove image", p.labelImage.isNotEmpty());
        m.addSeparator();
        m.addItem (5, "Rename vinyl...");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, d] (int r)
        {
            if (r == 1) pickCentreColour();
            else if (r == 2) setCentreColour (d, 0);
            else if (r == 3)
            {
                chooser = std::make_unique<juce::FileChooser> ("Vinyl centre image", juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, d] (const juce::FileChooser& fc)
                {
                    if (! fc.getResult().existsAsFile()) return;
                    juce::ImageCache::releaseUnusedImages();
                    proc.spokes[d].labelImage = fc.getResult().getFullPathName();
                    proc.labels[d].image = proc.spokes[d].labelImage;
                    ++proc.labelVersion;
                    repaint();
                });
            }
            else if (r == 4) { proc.spokes[d].labelImage = {}; proc.labels[d].image = {}; ++proc.labelVersion; repaint(); }
            else if (r == 5) rename();
        });
    }
    void imageMenu()
    {
        const int d = deck();
        if (prj().labelImage.isEmpty()) { importImage (d); return; }
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoSettings, col::deck (d), "Centre image", juce::File (prj().labelImage).getFileName());
        m.addItem (1, "Import another image...");
        m.addItem (2, "Remove image");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&imgA), [this, d] (int r)
        {
            if (r == 1) importImage (d);
            else if (r == 2) { proc.spokes[d].labelImage = {}; proc.labels[d].image = {}; ++proc.labelVersion; repaint(); }
        });
    }
    void importImage (int d)
    {
        chooser = std::make_unique<juce::FileChooser> ("Vinyl centre image", juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, d] (const juce::FileChooser& fc)
        {
            if (! fc.getResult().existsAsFile()) return;
            juce::ImageCache::releaseUnusedImages();
            proc.spokes[d].labelImage = fc.getResult().getFullPathName();
            proc.labels[d].image = proc.spokes[d].labelImage;
            ++proc.labelVersion;
            repaint();
        });
    }
    void rowMenu (const juce::File& f, const juce::String& name)
    {
        const int d = deck();
        const bool isCur = f == current();
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoPreset, col::deck (d), name, f.getFileName());
        m.addItem (1, "Load on deck " + juce::String (d == 0 ? "A" : "B"));
        m.addItem (2, "Rename...");
        m.addItem (3, "Duplicate");
        m.addItem (4, "Save the deck vinyl over this one", ! isCur);
        m.addSeparator();
        m.addItem (5, "Show in folder");
        m.addItem (6, "Delete (to the recycle bin)");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, f, name, d, isCur] (int r)
        {
            if (r == 1) loadFile (f);
            else if (r == 2)
            {
                if (isCur) { rename(); return; }
                spinAskName ("Vinyl name", name, [this, f] (const juce::String& t)
                {
                    const auto nm = t.trim();
                    spin::SpokeProject p;
                    if (nm.isEmpty() || ! spin::loadSpokesFile (p, f)) return;
                    p.name = nm;
                    auto target = f;
                    const auto nf = f.getSiblingFile (juce::File::createLegalFileName (nm)).withFileExtension ("spokes");
                    if (nf != f && ! nf.exists() && f.moveFileTo (nf)) { followRename (f, nf, nm); target = nf; }
                    spin::saveSpokesFile (p, target);
                    rescanNow();
                });
            }
            else if (r == 3)
            {
                spin::SpokeProject p;
                if (! spin::loadSpokesFile (p, f)) return;
                p.name = (p.name.isNotEmpty() ? p.name : f.getFileNameWithoutExtension()) + " copy";
                spin::saveSpokesFile (p, newFileFor (p.name));
                say ("Duplicated");
                rescanNow();
            }
            else if (r == 4)
            {
                auto& pr = proc.spokes[d];
                pr.name = name;
                if (spin::saveSpokesFile (pr, f)) { proc.vinylFile[d] = f.getFullPathName(); proc.applyVinylLabel (d); say ("Saved over " + name); }
                rescanNow();
            }
            else if (r == 5) f.revealToUser();
            else if (r == 6)
            {
                if (f.moveToTrash())
                {
                    if (isCur) proc.vinylFile[d] = {};
                    say ("Deleted");
                }
                rescanNow();
            }
        });
    }
    void folderMenu()
    {
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoLoad, col::cue, "Vinyl folder", spokeprefs::vinylFolder().getFullPathName());
        m.addItem (1, "Choose the vinyl folder...");
        m.addItem (2, "Show the folder");
        m.addItem (3, "Default folder (Documents)", spokeprefs::get().vinylFolder.isNotEmpty());
        m.addSeparator();
        m.addItem (4, "Open a vinyl file...");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this] (int r)
        {
            if (r == 1)
            {
                chooser = std::make_unique<juce::FileChooser> ("Vinyl folder", spokeprefs::vinylFolder());
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
                {
                    if (! fc.getResult().isDirectory()) return;
                    spokeprefs::get().vinylFolder = fc.getResult().getFullPathName();
                    spokeprefs::save();
                    rescanNow(); repaint();
                });
            }
            else if (r == 2) spokeprefs::vinylFolder().revealToUser();
            else if (r == 3) { spokeprefs::get().vinylFolder = {}; spokeprefs::save(); rescanNow(); repaint(); }
            else if (r == 4)
            {
                chooser = std::make_unique<juce::FileChooser> ("Open SPOKES vinyl", spokeprefs::vinylFolder(), "*.spokes");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [this] (const juce::FileChooser& fc) { if (fc.getResult().existsAsFile()) loadFile (fc.getResult()); });
            }
        });
    }
};


//==============================================================================
// editeur du disque (double-clic sur une platine) : comme l'onglet Arrange de SpokeBank.
// A gauche les pads (banques A-D) ; au centre le disque avec ses anneaux (ou tours) et ses rayons : on y glisse les sons,
// on les deplace d'un rayon / anneau a l'autre, on tire leur fin pour les allonger ou raccourcir (Maj = etirer),
// Suppr ou clic droit pour les retirer ; a droite le son choisi. Chaque modification met a jour le vinyle de la platine.
class DialEditor : public Live, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget
{
public:
    explicit DialEditor (SpinProcessor& p)
        : proc (p), pads (p, [this] () -> spin::SpokeProject& { return prj(); }), lib (p),
          vinyls (p, [this] { return deck; }), chopper (p, [this] () -> const spin::SpokeProject& { return prj(); }),
          closeB ("CLOSE", col::text), absB ("ABS", col::text), relB ("REL", col::text),
          spkDn ("-", col::dim), spkUp ("+", col::dim), lanDn ("-", col::dim), lanUp ("+", col::dim),
          buildB ("BUILD & LOAD", col::cue),
          actPlay (SoundAction::PlayIcon, "PLAY", col::cue), actOrig (SoundAction::OriginalIcon, "ORIGINAL", col::text),
          actStretch (SoundAction::StretchIcon, "STRETCH", col::text), actColour (SoundAction::ColourIcon, "COLOUR", col::text),
          actDel (SoundAction::RemoveIcon, "REMOVE", col::red)
    {
        setWantsKeyboardFocus (true);
        addAndMakeVisible (pads);
        addAndMakeVisible (lib);
        addAndMakeVisible (vinyls);
        addAndMakeVisible (chopper);
        // clic dans la bibliotheque : le son part dans CHOP et se lit, la tete de lecture defile sur sa forme d'onde
        lib.onPick = [this] (const juce::File& f) { chopper.load (f); proc.previewStems = 0; proc.startPreview (f); };
        chopper.onCut = [this] (const juce::File& f, double s0, double s1, int st)
        {
            spin::SpokePad pd;
            pd.path = f.getFullPathName(); pd.startSec = s0; pd.endSec = s1; pd.stems = st;
            pd.label = f.getFileNameWithoutExtension().substring (0, 12) + " " + spin::formatTime (s0, true);
            pads.addPad (pd);
        };
        vinyls.onLoaded = [this] { sel = { -1, -1 }; mapDirty = true; repaint(); };
        lib.onAddPad = [this] (const juce::File& f)
        {
            spin::SpokePad pd; pd.path = f.getFullPathName(); pd.label = f.getFileNameWithoutExtension().substring (0, 18);
            pads.addPad (pd);
        };
        for (auto* b : buttons()) { addAndMakeVisible (b); b->setCompact (true); b->setFlat (b != &buildB); }   // un seul bouton encadre : l'action principale
        pads.onPull = [this] (int bk)
        {
            auto& pr = prj();
            int i = 0;
            const auto& list = pr.pads[bk];
            for (int l = 0; l < pr.lanes && i < (int) list.size(); ++l)
                for (int k = 0; k < pr.spokes && i < (int) list.size(); ++k)
                    if (pr.find (l, k) == nullptr) pr.placePad (l, k, list[(size_t) i++]);
            edited();
        };
        pads.onChange = [this] { edited(); };
        closeB.onDown = [this] { close(); };
        absB.onDown = [this] { setMode (0); };  absB.isLit = [this] { return prj().mode == 0; };
        relB.onDown = [this] { setMode (1); };  relB.isLit = [this] { return prj().mode == 1; };
        spkDn.onDown = [this] { static const int v[] = { 24, 16, 12, 8, 6, 4, 3, 2 }; for (int x : v) if (x < prj().spokes) { prj().spokes = x; break; } prj().dropOutside(); edited(); };
        spkUp.onDown = [this] { static const int v[] = { 2, 3, 4, 6, 8, 12, 16, 24 }; for (int x : v) if (x > prj().spokes) { prj().spokes = x; break; } prj().dropOutside(); edited(); };
        lanDn.onDown = [this] { prj().lanes = juce::jmax (1, prj().lanes - 1); prj().dropOutside(); edited(); };
        lanUp.onDown = [this] { prj().lanes = juce::jmin (prj().mode == 0 ? spin::kMaxRings : spin::kMaxTurns, prj().lanes + 1); edited(); };
        buildB.onDown = [this] { proc.buildSpokes (deck, proc.isSpokeTrack (deck)); };
        // inspecteur du son
        for (auto* a : actions()) addChildComponent (a);
        addChildComponent (gain);
        actOrig.onClick = [this] { if (auto* s = selSlot()) { prj().setLength (s->lane, s->spoke, 0.0f, false); edited(); } };
        actOrig.isLit = [this] { auto* s = selSlot(); return s != nullptr && s->lengthSpokes <= 0; };
        actStretch.onClick = [this] { if (auto* s = selSlot()) { prj().setLength (s->lane, s->spoke, s->lengthSpokes > 0 ? s->lengthSpokes : spanOf (s->lane, s->spoke), ! s->stretch); edited(); } };
        actStretch.isLit = [this] { auto* s = selSlot(); return s != nullptr && s->stretch; };
        actPlay.onClick = [this] { if (auto* s = selSlot()) { if (playingSel()) proc.stopPreview(); else listen (*s); } };
        actPlay.isLit = [this] { return playingSel(); };
        actColour.onClick = [this] { colourMenu(); };
        actDel.onClick = [this] { removeSelected(); };
        gain.onCommit = [this] (float db) { if (auto* s = selSlot()) { prj().setGain (s->lane, s->spoke, db); edited(); } };
    }

    std::function<void()> onClose;
    int deck = 0;

    void open (int d)
    {
        deck = juce::jlimit (0, 1, d);
        sel = { -1, -1 };
        mapDirty = true;
        setVisible (true);
        toFront (true);
        grabKeyboardFocus();
        repaint();
    }
    void close() { setVisible (false); if (onClose) onClose(); }
    void selectSound (int l, int k) { sel = { l, k }; repaint(); }      // (outil de rendu)

    void tick()
    {
        if (! isVisible()) return;
        for (auto* b : buttons()) b->tick();
        pads.tick();
        lib.tick();
        vinyls.tick();
        chopper.tick();
        // inspecteur : visible seulement avec un son choisi, tete de lecture de l'ecoute sur sa forme d'onde
        {
            auto* s = selSlot();
            const bool on = s != nullptr;
            for (auto* a : actions()) if (a->isVisible() != on) a->setVisible (on);
            if (gain.isVisible() != on) gain.setVisible (on);
            if (on)
            {
                gain.setValue (s->gainDb, spokesview::soundColour (colourOf (s->lane, s->spoke)));
                actColour.swatch = spokesview::soundColour (colourOf (s->lane, s->spoke));
            }
            const double ph = on && playingSel() ? proc.previewPosSec.load() : -1.0;
            const int litSig = (playingSel() ? 1 : 0) + (on && s->stretch ? 2 : 0) + (on && s->lengthSpokes <= 0 ? 4 : 0);
            if (std::abs (ph - inspPlay) > 0.003 || litSig != inspLit)
            {
                inspPlay = ph; inspLit = litSig;
                for (auto* a : actions()) a->repaint();
                repaint (inspector);
            }
        }
        const auto t = proc.track (deck);
        const int sig = (t != nullptr ? t->id : -1) * 131 + (int) prj().slots.size() + proc.view[deck].lane.load() * 7;
        if (sig != shownSig) { shownSig = sig; mapDirty = true; repaint(); }
        // tete de lecture : l'angle du disque si la platine joue ce vinyle
        float a = -1.0f;
        if (t != nullptr && t->spokeMode > 0 && t->turnFrames > 0)
            a = (float) (std::fmod (proc.view[deck].pos.load(), t->turnFrames) / t->turnFrames * juce::MathConstants<double>::twoPi);
        if (std::abs (a - playA) > 0.003f) { playA = a; repaint (dialArea); }
    }

    void resized() override
    {
        auto b = getLocalBounds().reduced (14, 10);
        auto top = b.removeFromTop (34);
        titleArea = top.removeFromLeft (390);
        closeB.setBounds (top.removeFromRight (90).reduced (2, 3));
        top.removeFromRight (16);
        buildB.setBounds (top.removeFromRight (130).reduced (2, 3));
        top.removeFromRight (16);
        absB.setBounds (top.removeFromLeft (54).reduced (2, 3));
        relB.setBounds (top.removeFromLeft (54).reduced (2, 3));
        top.removeFromLeft (14);
        spkDn.setBounds (top.removeFromLeft (28).reduced (1, 5)); spkVal = top.removeFromLeft (110); spkUp.setBounds (top.removeFromLeft (28).reduced (1, 5));
        top.removeFromLeft (10);
        lanDn.setBounds (top.removeFromLeft (28).reduced (1, 5)); lanVal = top.removeFromLeft (80); lanUp.setBounds (top.removeFromLeft (28).reduced (1, 5));
        b.removeFromTop (8);
        {
            auto left = b.removeFromLeft (290);                    // pads en haut, bibliotheque en dessous
            pads.setBounds (left.removeFromTop (left.getHeight() * 52 / 100));
            left.removeFromTop (10);
            lib.setBounds (left);
        }
        b.removeFromLeft (14);
        auto right = b.removeFromRight (270);
        b.removeFromRight (14);
        vinyls.setBounds (right.removeFromTop (right.getHeight() * 56 / 100));   // mes vinyles en haut, le son choisi en dessous
        right.removeFromTop (10);
        inspector = right;
        {
            auto ib = right.reduced (14, 12);
            ib.removeFromTop (18 + 6);                                // SOUND
            nameArea = ib.removeFromTop (24);
            posArea = ib.removeFromTop (16);
            ib.removeFromTop (8);
            waveArea = ib.removeFromTop (58);
            statArea = ib.removeFromTop (18);
            ib.removeFromTop (10);
            gain.setBounds (ib.removeFromTop (24));
            ib.removeFromTop (12);
            auto row = ib.removeFromTop (50);
            const int w = row.getWidth() / 5;
            for (auto* a : actions()) a->setBounds (row.removeFromLeft (w));
            ib.removeFromTop (10);
            hintArea = ib;
        }
        chopper.setBounds (b.removeFromBottom (juce::jmin (150, b.getHeight() / 4)));      // CHOP sous le disque : on voit la lecture et on coupe
        b.removeFromBottom (8);
        const int d = juce::jmin (b.getWidth(), b.getHeight());
        dialArea = b.withSizeKeepingCentre (d, d);
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        g.fillAll (col::bg);                                           // opaque : la fenetre entiere devient l'editeur
        auto& p = prj();
        g.setColour (col::text); g.setFont (fnt (20.0f, true));
        g.drawFittedText ("SPOKES  -  DECK " + juce::String (deck == 0 ? "A" : "B") + (p.name.isNotEmpty() ? "  -  " + p.name : juce::String()),
                          titleArea, juce::Justification::centredLeft, 1, 0.7f);
        auto val = [&] (juce::Rectangle<int> r, const juce::String& a, const juce::String& v)
        {
            g.setColour (col::dim); g.setFont (fnt (9.0f, true)); g.drawText (a, r.removeFromTop (13), juce::Justification::centred);
            g.setColour (col::text); g.setFont (fnt (13.0f, true)); g.drawText (v, r, juce::Justification::centred);
        };
        val (spkVal, "SPOKES", juce::String (p.spokes) + "  " + juce::String (360 / p.spokes) + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")) + " / " + juce::String ((int) std::lround (1800.0 / p.spokes)) + " ms");
        val (lanVal, p.mode == 0 ? "RINGS" : "TURNS", juce::String (p.lanes));

        // disque
        const auto& m = map();
        const auto c = dialArea.toFloat().getCentre();
        const float R = dialArea.getWidth() * 0.5f - 22.0f, rIn = R * 0.24f;
        g.setColour (juce::Colour (0xff111316)); g.fillEllipse (c.x - R - 14, c.y - R - 14, 2 * R + 28, 2 * R + 28);
        g.setColour (col::line); g.drawEllipse (c.x - R - 14, c.y - R - 14, 2 * R + 28, 2 * R + 28, 1.0f);
        const int activeLane = proc.isSpokeTrack (deck) ? proc.view[deck].lane.load() : -1;
        spokesview::Dial dial;
        dial.build (m, c, R, rIn, 1.0f, false);
        dial.paint (g, 0.0f, -1, m);
        spokesview::drawSpokesAndNames (g, c, R, rIn, 0.0f, 1.0f, m, -1, false, true, 1.3f);
        // anneau joue sur la platine
        if (activeLane >= 0 && activeLane < m.lanes)
        {
            auto [r0, r1] = band (activeLane, R, rIn, m.lanes);
            g.setColour (col::deck (deck).withAlpha (0.7f));
            g.drawEllipse (c.x - r1, c.y - r1, 2 * r1, 2 * r1, 1.5f);
            g.drawEllipse (c.x - r0, c.y - r0, 2 * r0, 2 * r0, 1.5f);
            if (playA >= 0)
            {
                g.setColour (juce::Colours::white);
                g.drawLine (c.x + std::sin (playA) * r0, c.y - std::cos (playA) * r0, c.x + std::sin (playA) * r1, c.y - std::cos (playA) * r1, 2.0f);
            }
        }
        // case survolee (depot ou deplacement) et son choisi
        if (hover.first >= 0) sector (g, hover.first, hover.second, dragLen > 0 ? dragLen : 1.0f, col::cue, 0.25f, 2.0f);
        if (sel.first >= 0 && p.find (sel.first, sel.second) != nullptr)
        {
            const float len = mode == ResizeMode ? dragLen : spanOf (sel.first, sel.second);
            sector (g, sel.first, sel.second, len, juce::Colours::white, mode == ResizeMode ? 0.15f : 0.0f, 2.0f);
            // poignee de fin
            auto [r0, r1] = band (sel.first, R, rIn, m.lanes);
            const float a = angOf (sel.second + len);
            g.setColour (juce::Colours::white);
            g.drawLine (c.x + std::sin (a) * r0, c.y - std::cos (a) * r0, c.x + std::sin (a) * r1, c.y - std::cos (a) * r1, 4.0f);
        }
        if (p.slots.empty())
        {
            g.setColour (col::dim); g.setFont (fnt (13.0f));
            g.drawFittedText ("Drag pads onto a ring, or press PULL ALL ONTO THE DIAL", juce::Rectangle<float> (rIn * 2.6f, 60).withCentre (c).toNearestInt(), juce::Justification::centred, 3);
        }

        paintInspector (g);
    }

    // ---------------------------------------------------------------- souris
    void mouseMove (const juce::MouseEvent& e) override
    {
        int l, k;
        if (handleAt (e.position, l, k)) { setMouseCursor (spokesview::resizeCursor (angOf (k + spanOf (l, k)))); return; }
        setMouseCursor (soundAt (e.position, l, k) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        int l, k;
        mode = NoMode;
        if (handleAt (e.position, l, k))
        {
            sel = { l, k }; mode = ResizeMode; dragLen = spanOf (l, k); lastA = angleAt (e.position);
        }
        else if (soundAt (e.position, l, k))
        {
            sel = { l, k };
            if (e.mods.isPopupMenu()) { soundMenu(); return; }
            mode = MoveMode;
        }
        else sel = { -1, -1 };
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode == ResizeMode)
        {
            const float a = angleAt (e.position);
            float d = a - lastA;
            if (d > juce::MathConstants<float>::pi) d -= juce::MathConstants<float>::twoPi;
            if (d < -juce::MathConstants<float>::pi) d += juce::MathConstants<float>::twoPi;
            lastA = a;
            dragLen = juce::jlimit (0.1f, (float) prj().spokes * (prj().mode == 0 ? 1.0f : 2.0f), dragLen + d / stepA());
            setMouseCursor (spokesview::resizeCursor (angOf (sel.second + dragLen)));
            repaint (dialArea);
        }
        else if (mode == MoveMode && e.getDistanceFromDragStart() > 4)
        {
            int l, k;
            hover = cellAt (e.position, l, k) ? std::pair<int, int> { l, k } : std::pair<int, int> { -1, -1 };
            dragLen = spanOf (sel.first, sel.second);
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            repaint (dialArea);
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (mode == ResizeMode)
        {
            prj().setLength (sel.first, sel.second, dragLen, e.mods.isShiftDown() || (selSlot() != nullptr && selSlot()->stretch));
            edited();
        }
        else if (mode == MoveMode && hover.first >= 0)
        {
            if (prj().move (sel.first, sel.second, hover.first, hover.second, e.mods.isAltDown() || e.mods.isCtrlDown())) { sel = hover; edited(); }
        }
        mode = NoMode; hover = { -1, -1 }; dragLen = 0;
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        int l, k;
        if (soundAt (e.position, l, k)) if (auto* s = prj().find (l, k)) listen (*s);
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { close(); return true; }
        if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { removeSelected(); return true; }
        if (k == juce::KeyPress::spaceKey) { if (auto* s = selSlot()) listen (*s); return true; }
        return true;   // l'editeur garde le clavier tant qu'il est ouvert
    }

    // ---------------------------------------------------------------- depots (pads, chops, bibliotheque, fichiers)
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        const auto t = d.description.toString();
        return t.startsWith ("pad:") || t.startsWith ("lib:") || t.startsWith ("file:") || t.startsWith ("chop:");
    }
    void itemDragMove (const SourceDetails& d) override { int l, k; hover = cellAt (d.localPosition.toFloat(), l, k) ? std::pair<int, int> { l, k } : std::pair<int, int> { -1, -1 }; repaint (dialArea); }
    void itemDragExit (const SourceDetails&) override { hover = { -1, -1 }; repaint (dialArea); }
    void itemDropped (const SourceDetails& d) override
    {
        hover = { -1, -1 };
        int l, k;
        const auto t = d.description.toString();
        if (t.startsWith ("file:"))                                                     // son de la bibliotheque / d'un dossier de samples
        {
            const juce::File f (t.fromFirstOccurrenceOf ("file:", false, false));
            if (pads.getBounds().contains (d.localPosition)) lib.onAddPad (f);
            else if (chopper.getBounds().contains (d.localPosition)) chopper.load (f);
            else if (cellAt (d.localPosition.toFloat(), l, k)) { prj().set (l, k, f.getFullPathName()); sel = { l, k }; edited(); }
            repaint();
            return;
        }
        if (t.startsWith ("chop:"))                                                     // morceau choisi dans CHOP
        {
            const auto r = juce::StringArray::fromTokens (t.fromFirstOccurrenceOf ("chop:", false, false), "|", "");
            const auto f = chopper.source();
            spin::SpokePad pd;
            pd.path = f.getFullPathName(); pd.startSec = r[0].getDoubleValue(); pd.endSec = r[1].getDoubleValue(); pd.stems = r[2].getIntValue();
            pd.label = f.getFileNameWithoutExtension().substring (0, 12) + " " + spin::formatTime (pd.startSec, true);
            if (pads.getBounds().contains (d.localPosition)) pads.addPad (pd);
            else if (cellAt (d.localPosition.toFloat(), l, k)) { prj().placePad (l, k, pd); sel = { l, k }; edited(); }
            repaint();
            return;
        }
        if (t.startsWith ("lib:") && pads.getBounds().contains (d.localPosition))      // morceau -> nouveau pad
        {
            const int row = t.fromFirstOccurrenceOf ("lib:", false, false).getIntValue();
            if (row >= 0 && row < (int) proc.visible.size()) lib.onAddPad (proc.library[(size_t) proc.visible[(size_t) row]].file);
            repaint();
            return;
        }
        if (! cellAt (d.localPosition.toFloat(), l, k)) { repaint(); return; }
        if (t.startsWith ("pad:"))
        {
            const auto r = juce::StringArray::fromTokens (t.fromFirstOccurrenceOf ("pad:", false, false), ":", "");
            const int bk = juce::jlimit (0, spin::kPadBanks - 1, r[0].getIntValue()), i = r[1].getIntValue();
            if (i >= 0 && i < (int) prj().pads[bk].size()) prj().placePad (l, k, prj().pads[bk][(size_t) i]);
        }
        else
        {
            const int row = t.fromFirstOccurrenceOf ("lib:", false, false).getIntValue();
            if (row >= 0 && row < (int) proc.visible.size()) prj().set (l, k, proc.library[(size_t) proc.visible[(size_t) row]].file.getFullPathName());
        }
        sel = { l, k };
        edited();
    }
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void fileDragMove (const juce::StringArray&, int x, int y) override { int l, k; hover = cellAt ({ (float) x, (float) y }, l, k) ? std::pair<int, int> { l, k } : std::pair<int, int> { -1, -1 }; repaint (dialArea); }
    void fileDragExit (const juce::StringArray&) override { hover = { -1, -1 }; repaint (dialArea); }
    void filesDropped (const juce::StringArray& files, int x, int y) override
    {
        hover = { -1, -1 };
        int l, k;
        if (chopper.getBounds().contains (x, y)) { chopper.load (juce::File (files[0])); return; }
        if (pads.getBounds().contains (x, y))
        {
            for (auto& f : files) if (juce::File (f).existsAsFile()) { spin::SpokePad pd; pd.path = f; pd.label = juce::File (f).getFileNameWithoutExtension().substring (0, 18); pads.addPad (pd); }
            return;
        }
        if (! cellAt ({ (float) x, (float) y }, l, k)) return;
        auto& pr = prj();
        for (auto& f : files)
        {
            if (l >= pr.lanes) break;
            if (! juce::File (f).existsAsFile()) continue;
            pr.set (l, k, f);
            if (++k >= pr.spokes) { k = 0; ++l; }
        }
        edited();
    }

private:
    SpinProcessor& proc;
    PadBoard pads;
    LibList lib;
    VinylManager vinyls;
    Chopper chopper;
    Pad closeB, absB, relB, spkDn, spkUp, lanDn, lanUp, buildB;
    SoundAction actPlay, actOrig, actStretch, actColour, actDel;
    GainBar gain;
    juce::Rectangle<int> titleArea, spkVal, lanVal, dialArea, inspector, hintArea, nameArea, posArea, waveArea, statArea;
    double inspPlay = -1.0;
    int inspLit = -1;
    std::pair<int, int> sel { -1, -1 }, hover { -1, -1 };
    enum Mode { NoMode, MoveMode, ResizeMode } mode = NoMode;
    float dragLen = 0, lastA = 0, playA = -1;
    int shownSig = -1;
    spokesview::Map cached;
    bool mapDirty = true;

    std::vector<Pad*> buttons() { return { &closeB, &absB, &relB, &spkDn, &spkUp, &lanDn, &lanUp, &buildB }; }
    spin::SpokeProject& prj() { return proc.spokes[deck]; }
    spin::SpokeSlot* selSlot()
    {
        for (auto& s : prj().slots) if (s.lane == sel.first && s.spoke == sel.second) return &s;
        return nullptr;
    }

    const spokesview::Map& map()
    {
        if (mapDirty)
        {
            const bool trim = prj().trimSilence;
            cached = spokesview::Map::fromProject (prj(), [this, trim] (const spin::SpokeSlot& s) { return spokeEnvelope (proc, s, trim); });
            mapDirty = false;
        }
        return cached;
    }
    float spanOf (int l, int k)
    {
        const auto& m = map();
        const size_t i = (size_t) (l * m.spokes + k);
        return i < m.spans.size() ? m.spans[i] : 1.0f;
    }
    int colourOf (int l, int k) { const auto& m = map(); const size_t i = (size_t) (l * m.spokes + k); return i < m.colours.size() ? m.colours[i] : 0; }

    // ---- inspecteur du son
    std::vector<SoundAction*> actions() { return { &actPlay, &actOrig, &actStretch, &actColour, &actDel }; }
    bool playingSel()
    {
        auto* s = selSlot();
        return s != nullptr && proc.isPreviewing() && proc.previewPlaying.load() && proc.previewFile() == juce::File (s->path)
            && (! s->isChop() || (proc.previewPosSec.load() >= s->startSec - 0.05 && proc.previewPosSec.load() <= s->endSec + 0.05));
    }
    void colourMenu()
    {
        auto* s = selSlot();
        if (s == nullptr) return;
        const int l = s->lane, k = s->spoke;
        auto m = spokecolours::menu (100, s->colour);
        juce::PopupMenu top;
        spinMenuHeader (top, NineHandsMenu::icoPreset, spokesview::soundColour (colourOf (l, k)), "Sound colour", spin::slotLabel (*s));
        for (juce::PopupMenu::MenuItemIterator it (m); it.next();) top.addItem (it.getItem());
        top.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&actColour), [this, l, k] (int r)
        {
            auto* ss = selSlot();
            if (ss == nullptr) return;
            spokecolours::handle (r, 100, this, "Sound colour  -  " + spin::slotLabel (*ss), ss->colour, spokesview::soundColour (colourOf (l, k)),
                                  [this, l, k] (juce::uint32 c) { for (auto& x : prj().slots) if (x.lane == l && x.spoke == k) x.colour = c; edited(); });
        });
    }
    void paintInspector (juce::Graphics& g)
    {
        g.setColour (col::panel); g.fillRoundedRectangle (inspector.toFloat(), col::radius);
        auto ir = inspector.reduced (14, 12);
        g.setColour (col::dim); g.setFont (fnt (10.5f, true));
        g.drawText ("SOUND", ir.removeFromTop (18), juce::Justification::centredLeft);
        auto* s = selSlot();
        if (s == nullptr)
        {
            // rien de choisi : un petit disque et une phrase, au centre
            auto c = inspector.toFloat().withTrimmedTop (30.0f).getCentre().translated (0, -24.0f);
            g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillEllipse (juce::Rectangle<float> (64, 64).withCentre (c));
            g.setColour (juce::Colours::white.withAlpha (0.14f));
            for (float r : { 14.0f, 22.0f, 30.0f }) g.drawEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (c), 1.0f);
            g.setColour (col::dim); g.setFont (fnt (12.5f));
            g.drawFittedText ("Click a sound on the dial", juce::Rectangle<float> (inspector.getWidth() - 28.0f, 20).withCentre (c.translated (0, 50.0f)).toNearestInt(), juce::Justification::centred, 1);
            g.setColour (col::faint); g.setFont (fnt (10.5f));
            g.drawFittedText ("Drag a pad onto a spoke  -  drag a sound to move it (Alt: copy)  -  drag its end line to resize (Shift: stretch)  -  right-click: colour, rename, remove",
                              juce::Rectangle<float> (inspector.getWidth() - 40.0f, 60).withCentre (c.translated (0, 94.0f)).toNearestInt(), juce::Justification::centredTop, 4);
            return;
        }
        auto& p = prj();
        const auto sc = spokesview::soundColour (colourOf (s->lane, s->spoke));
        // nom avec sa pastille de couleur
        auto nr = nameArea;
        g.setColour (sc); g.fillEllipse (nr.removeFromLeft (14).toFloat().withSizeKeepingCentre (10, 10));
        nr.removeFromLeft (6);
        g.setColour (col::text); g.setFont (fnt (16.0f, true));
        g.drawFittedText (spin::slotLabel (*s), nr, juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (col::dim); g.setFont (fnt (11.5f));
        g.drawText ((p.mode == 0 ? "Ring " : "Turn ") + juce::String (s->lane + 1) + "   Spoke " + juce::String (s->spoke + 1)
                    + (s->isChop() ? "   Chop " + spin::formatTime (s->startSec, true) : juce::String()), posArea, juce::Justification::centredLeft);

        // forme d'onde du son : partie jouee en couleur, partie coupee grisee, ligne de fin, tete de lecture
        const auto wr = waveArea.toFloat();
        g.setColour (juce::Colour (0xff0f1114)); g.fillRoundedRectangle (wr, 6.0f);
        const float sp = spanOf (s->lane, s->spoke);
        const int placedBins = juce::jmax (1, (int) std::lround (sp * spokesview::kBins / p.spokes));
        if (const auto* env = spokeEnvelope (proc, *s, p.trimSilence); env != nullptr && ! env->empty())
        {
            const int nat = (int) env->size();
            const bool stretch = s->stretch;
            const int total = stretch ? placedBins : juce::jmax (nat, placedBins);
            auto in = wr.reduced (8.0f, 6.0f);
            const float cy = in.getCentreY(), hh = in.getHeight() * 0.5f;
            const int W = (int) in.getWidth();
            auto sample = [&] (int x)
            {
                const double t = (double) x / W * total;                  // position en tranches
                const int i = stretch ? (int) (t * nat / juce::jmax (1, placedBins)) : (int) t;
                return i < nat ? (*env)[(size_t) juce::jlimit (0, nat - 1, i)] : 0.0f;
            };
            const float xEnd = in.getX() + in.getWidth() * juce::jmin (1.0f, (float) placedBins / total);
            for (int pass = 0; pass < 2; ++pass)
            {
                juce::Path wp;
                wp.startNewSubPath (in.getX(), cy);
                for (int x = 0; x < W; ++x) wp.lineTo (in.getX() + x, cy - juce::jmax (0.02f, sample (x)) * hh);
                for (int x = W - 1; x >= 0; --x) wp.lineTo (in.getX() + x, cy + juce::jmax (0.02f, sample (x)) * hh);
                wp.closeSubPath();
                juce::Graphics::ScopedSaveState ss (g);
                if (pass == 0) { g.reduceClipRegion (juce::Rectangle<float> (in.getX(), wr.getY(), xEnd - in.getX(), wr.getHeight()).toNearestInt()); g.setColour (sc); }
                else { g.reduceClipRegion (juce::Rectangle<float> (xEnd, wr.getY(), wr.getRight() - xEnd, wr.getHeight()).toNearestInt()); g.setColour (juce::Colours::white.withAlpha (0.14f)); }
                g.fillPath (wp);
            }
            if (xEnd < in.getRight() - 1.0f) { g.setColour (juce::Colours::white); g.fillRect (xEnd - 1.0f, wr.getY() + 4.0f, 2.0f, wr.getHeight() - 8.0f); }
            if (inspPlay >= 0)
            {
                const double rel = inspPlay - (s->isChop() ? s->startSec : 0.0);
                const double secTotal = (double) total * spin::kTurnSec / spokesview::kBins;
                const float x = in.getX() + (float) juce::jlimit (0.0, 1.0, rel / juce::jmax (1e-6, secTotal)) * in.getWidth();
                g.setColour (juce::Colours::white); g.fillRect (x - 0.75f, wr.getY() + 2.0f, 1.5f, wr.getHeight() - 4.0f);
            }
        }
        // longueur sur le vinyle
        g.setColour (col::dim); g.setFont (fnt (11.0f));
        g.drawText (juce::String (sp, 2) + " spokes   " + juce::String (sp * spin::kTurnSec / p.spokes, 3) + " s"
                    + (s->stretch ? "   stretched" : (s->lengthSpokes > 0 ? "   cut" : "   original length")), statArea, juce::Justification::centredLeft);
        if (hintArea.getHeight() > 30)
        {
            g.setColour (col::faint); g.setFont (fnt (10.5f));
            g.drawFittedText ("Double-click a sound to listen, Space too. Drag its white end line to resize (Shift: stretch). Del: remove.",
                              hintArea, juce::Justification::bottomLeft, 4);
        }
    }

    // le vinyle de la platine suit chaque modification (sans s'arreter s'il tourne)
    void edited()
    {
        mapDirty = true;
        if (proc.isSpokeTrack (deck)) proc.buildSpokes (deck, true);
        repaint();
    }
    void setMode (int md)
    {
        auto& p = prj();
        if (p.mode == md) return;
        p.mode = md;
        p.lanes = juce::jlimit (1, md == 0 ? spin::kMaxRings : spin::kMaxTurns, p.lanes);
        edited();
    }
    void removeSelected()
    {
        if (selSlot() == nullptr) return;
        prj().clear (sel.first, sel.second);
        sel = { -1, -1 };
        edited();
    }
    void listen (const spin::SpokeSlot& s)
    {
        proc.previewStems = s.stems;
        if (s.isChop()) proc.previewRegion (juce::File (s.path), s.startSec, s.endSec);
        else proc.startPreview (juce::File (s.path));
    }
    void soundMenu()
    {
        auto* s = selSlot();
        if (s == nullptr) return;
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoPreset, col::deck (deck), spin::slotLabel (*s),
                        (prj().mode == 0 ? "Ring " : "Turn ") + juce::String (s->lane + 1) + "  |  spoke " + juce::String (s->spoke + 1));
        m.addItem (1, "Listen");
        m.addItem (7, "Rename...");
        m.addSubMenu ("Colour", spokecolours::menu (100, s->colour));
        m.addItem (2, "Original length", s->lengthSpokes > 0);
        m.addItem (3, "Stretch (pitch follows)", true, s->stretch);
        m.addItem (4, "Fit to 1 spoke");
        m.addItem (5, "Fit to 2 spokes");
        m.addSeparator();
        m.addItem (6, "Remove");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this] (int r)
        {
            auto* ss = selSlot();
            if (ss == nullptr || r == 0) return;
            if (r == 1) { listen (*ss); return; }
            {
                const int l = ss->lane, k = ss->spoke;
                if (spokecolours::handle (r, 100, this, "Sound colour  -  " + spin::slotLabel (*ss), ss->colour, spokesview::soundColour (colourOf (l, k)),
                                          [this, l, k] (juce::uint32 c) { for (auto& x : prj().slots) if (x.lane == l && x.spoke == k) x.colour = c; edited(); }))
                    return;
            }
            if (r == 7)
            {
                const int l = ss->lane, k = ss->spoke;
                spinAskName ("Rename sound", spin::slotLabel (*ss), [this, l, k] (const juce::String& t)
                {
                    for (auto& x : prj().slots) if (x.lane == l && x.spoke == k) x.label = t;
                    edited();
                });
                return;
            }
            if (r == 2) prj().setLength (ss->lane, ss->spoke, 0.0f, false);
            else if (r == 3) prj().setLength (ss->lane, ss->spoke, ss->lengthSpokes > 0 ? ss->lengthSpokes : spanOf (ss->lane, ss->spoke), ! ss->stretch);
            else if (r == 4 || r == 5) prj().setLength (ss->lane, ss->spoke, (float) (r - 3), true);
            else if (r == 6) { removeSelected(); return; }
            edited();
        });
    }

    // ---- geometrie : 12 h = depart, rayons dans le sens des aiguilles, anneau 1 a l'exterieur
    float R() const { return dialArea.getWidth() * 0.5f - 22.0f; }
    float rInner() const { return R() * 0.24f; }
    float stepA() const { return juce::MathConstants<float>::twoPi / (float) proc.spokes[deck].spokes; }
    float offA() const { return juce::degreesToRadians ((float) proc.spokes[deck].offsetDeg); }
    float angOf (float spokePos) const { return offA() + spokePos * stepA(); }
    static std::pair<float, float> band (int lane, float R, float rIn, int lanes) { const float bw = (R - rIn) / lanes; const float r1 = R - lane * bw; return { r1 - bw, r1 }; }
    float angleAt (juce::Point<float> p) const
    {
        const auto c = dialArea.toFloat().getCentre();
        float a = std::atan2 (p.x - c.x, -(p.y - c.y));
        return a < 0 ? a + juce::MathConstants<float>::twoPi : a;
    }
    // anneau / rayon sous la souris
    bool cellAt (juce::Point<float> p, int& l, int& k) const
    {
        const auto& pr = proc.spokes[deck];
        const auto c = dialArea.toFloat().getCentre();
        const float r = p.getDistanceFrom (c);
        if (r > R() || r < rInner()) return false;
        l = juce::jlimit (0, pr.lanes - 1, (int) ((R() - r) / ((R() - rInner()) / pr.lanes)));
        float a = angleAt (p) - offA();
        while (a < 0) a += juce::MathConstants<float>::twoPi;
        k = juce::jlimit (0, pr.spokes - 1, (int) (a / stepA()));
        return true;
    }
    bool soundAt (juce::Point<float> p, int& l, int& k)
    {
        int kk;
        if (! cellAt (p, l, kk)) return false;
        auto& pr = prj();
        float a = angleAt (p) - offA();
        while (a < 0) a += juce::MathConstants<float>::twoPi;
        for (int s = pr.spokes - 1; s >= 0; --s)
        {
            if (pr.find (l, s) == nullptr) continue;
            float d = a - s * stepA();
            if (d < 0) d += juce::MathConstants<float>::twoPi;
            if (d <= spanOf (l, s) * stepA()) { k = s; return true; }
        }
        return false;
    }
    bool handleAt (juce::Point<float> p, int& l, int& k)
    {
        int kk;
        if (! cellAt (p, l, kk)) return false;
        const float r = p.getDistanceFrom (dialArea.toFloat().getCentre());
        auto& pr = prj();
        for (int s = 0; s < pr.spokes; ++s)
        {
            if (pr.find (l, s) == nullptr) continue;
            float d = angleAt (p) - angOf (s + spanOf (l, s));
            d = std::remainder (d, juce::MathConstants<float>::twoPi);
            if (std::abs (d) * r < 7.0f) { k = s; return true; }
        }
        return false;
    }
    void sector (juce::Graphics& g, int lane, int spoke, float len, juce::Colour c, float fillA, float stroke)
    {
        const auto ctr = dialArea.toFloat().getCentre();
        auto [r0, r1] = band (lane, R(), rInner(), prj().lanes);
        juce::Path p;
        p.addPieSegment (ctr.x - r1, ctr.y - r1, 2 * r1, 2 * r1, angOf ((float) spoke), angOf (spoke + len), r0 / r1);
        if (fillA > 0) { g.setColour (c.withAlpha (fillA)); g.fillPath (p); }
        g.setColour (c); g.strokePath (p, juce::PathStrokeType (stroke));
    }
};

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

// decoupeur : un fichier complet (break, acapella, disque entier), on choisit un morceau a la souris, on l'ecoute,
// puis on le glisse sur l'anneau / le tour et le rayon voulus
class Chopper : public Live
{
public:
    Chopper (SpinProcessor& p, std::function<const spin::SpokeProject&()> project)
        : proc (p), prj (std::move (project)), loadB ("WAV...", col::text), playB ("PLAY", col::cue), fitB ("FIT", col::dim),
          cutB ("CUT TO PAD", col::cue), autoB ("AUTO-CUT", col::text), vocB ("- VOCALS", col::deckB), instB ("- INSTR.", col::deckB), lowB ("- LOW", col::deckB)
    {
        for (auto* b : buttons()) { addAndMakeVisible (b); b->setCompact (true); }
        loadB.onDown = [this] { chooseFile(); };
        playB.onDown = [this] { playSelection(); };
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
        if (std::abs (ph - shownPlay) > 0.004) { shownPlay = ph; repaint (wave); }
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
        g.setColour (col::line); g.drawRoundedRectangle (wave.toFloat().reduced (0.5f), 4.0f, 1.0f);
        g.setFont (fnt (11.0f));
        g.setColour (col::dim);
        juce::String info;
        if (file == juce::File()) info = "Load a long track (WAV... or drop it here), drag over the wave, CUT TO PAD (or drag it onto a spoke)";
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
            const auto c = spokesview::soundColour (uniq.indexOf (id));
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
        addAndMakeVisible (pullB); pullB.setCompact (true);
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
        g.setColour (col::line); g.drawRoundedRectangle (list.toFloat().reduced (0.5f), 4.0f, 1.0f);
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
            g.setColour (used ? col::cue : col::dim.withAlpha (0.5f));
            g.fillEllipse ((float) r.getX() + 6, r.getCentreY() - 3.0f, 6, 6);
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
    void padMenu (int i)
    {
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoPreset, col::cue, prj().pads[bank][(size_t) i].label,
                        juce::String ("Pad, bank ") + juce::String::charToString ((juce::juce_wchar) ('A' + bank)));
        m.addItem (3, "Rename...");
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
        padBoard.onChange = [this] { repaint(); };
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
        titleArea = top.removeFromLeft (330);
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
        prj() = p;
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
        m.addItem (20, "Original length", s != nullptr && s->lengthSpokes > 0);
        m.addItem (3, "Clear spoke", s != nullptr);
        m.addItem (4, juce::String ("Clear ") + (p.mode == 0 ? "ring " : "turn ") + juce::String (l + 1));
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, l, k] (int r)
        {
            auto& pp = prj();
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

// bibliotheque compacte (editeur du disque) : clic = ecoute, glisser sur un rayon ou sur les pads, double-clic = nouveau pad
class LibList : public Live
{
public:
    explicit LibList (SpinProcessor& p) : proc (p) {}
    std::function<void (const juce::File&)> onAddPad;

    void tick() { if (proc.libraryVersion != shownVersion) { shownVersion = proc.libraryVersion; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        painted();
        auto b = getLocalBounds();
        auto head = b.removeFromTop (22);
        g.setColour (col::text); g.setFont (fnt (12.0f, true));
        g.drawText ("LIBRARY", head.removeFromLeft (80), juce::Justification::centredLeft);
        g.setColour (col::dim); g.setFont (fnt (11.0f));
        g.drawText (juce::String ((int) proc.visible.size()) + " tracks", head, juce::Justification::centredLeft);
        b.removeFromTop (3);
        list = b;
        g.setColour (juce::Colour (0xff15171a)); g.fillRoundedRectangle (list.toFloat(), 4.0f);
        g.setColour (col::line); g.drawRoundedRectangle (list.toFloat().reduced (0.5f), 4.0f, 1.0f);
        if (proc.visible.empty())
        {
            g.setColour (col::dim);
            g.drawFittedText ("No tracks: choose the music folder in the LIBRARY panel.", list.reduced (8), juce::Justification::centred, 3);
            return;
        }
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (list.reduced (1));
        for (int i = top; i < (int) proc.visible.size(); ++i)
        {
            auto r = rowRect (i);
            if (r.getY() > list.getBottom()) break;
            const auto& e = proc.library[(size_t) proc.visible[(size_t) i]];
            if (i == sel) { g.setColour (col::deckA.withAlpha (0.22f)); g.fillRect (r); }
            else if (i == hover) { g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRect (r); }
            g.setColour (col::text); g.setFont (fnt (11.5f, i == sel));
            const auto name = e.artist.isNotEmpty() ? e.artist + " - " + e.title : e.title;
            g.drawText (name, r.withTrimmedLeft (8).withTrimmedRight (44), juce::Justification::centredLeft, true);
            g.setColour (col::dim); g.setFont (fnt (10.5f));
            g.drawText (e.format, r.withTrimmedRight (6), juce::Justification::centredRight);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { const int h = rowAt (e.getPosition()); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = rowAt (e.getPosition());
        if (i < 0) return;
        sel = i; repaint();
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            const auto f = file (i);
            spinMenuHeader (m, NineHandsMenu::icoLoad, col::deckA, f.getFileNameWithoutExtension(), "Library");
            m.addItem (1, "Listen");
            m.addItem (2, "Add as pad");
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, f] (int r)
            {
                if (r == 1) proc.startPreview (f);
                else if (r == 2 && onAddPad) onAddPad (f);
            });
            return;
        }
        proc.startPreview (file (i));
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (sel < 0 || e.getDistanceFromDragStart() < 5) return;
        if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! dc->isDragAndDropActive()) dc->startDragging ("lib:" + juce::String (sel), this);
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override { const int i = rowAt (e.getPosition()); if (i >= 0 && onAddPad) onAddPad (file (i)); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        top = juce::jlimit (0, juce::jmax (0, (int) proc.visible.size() - visibleRows()), top - (int) std::round (w.deltaY * 6.0f));
        repaint();
    }

private:
    SpinProcessor& proc;
    juce::Rectangle<int> list;
    int top = 0, sel = -1, hover = -1, shownVersion = -1;
    static constexpr int kRow = 20;
    juce::File file (int i) const { return proc.library[(size_t) proc.visible[(size_t) i]].file; }
    juce::Rectangle<int> rowRect (int i) const { return { list.getX() + 1, list.getY() + 2 + (i - top) * kRow, list.getWidth() - 2, kRow }; }
    int visibleRows() const { return juce::jmax (1, (list.getHeight() - 4) / kRow); }
    int rowAt (juce::Point<int> p) const
    {
        if (! list.contains (p)) return -1;
        const int i = top + (p.y - list.getY() - 2) / kRow;
        return i >= 0 && i < (int) proc.visible.size() ? i : -1;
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
          closeB ("CLOSE", col::text), absB ("ABS", col::text), relB ("REL", col::text),
          spkDn ("-", col::dim), spkUp ("+", col::dim), lanDn ("-", col::dim), lanUp ("+", col::dim),
          buildB ("BUILD & LOAD", col::cue), origB ("ORIGINAL LENGTH", col::text), stretchB ("STRETCH", col::text),
          gainDn ("GAIN -", col::dim), gainUp ("GAIN +", col::dim), playB ("PLAY", col::cue), delB ("REMOVE", col::red)
    {
        setWantsKeyboardFocus (true);
        addAndMakeVisible (pads);
        addAndMakeVisible (lib);
        lib.onAddPad = [this] (const juce::File& f)
        {
            spin::SpokePad pd; pd.path = f.getFullPathName(); pd.label = f.getFileNameWithoutExtension().substring (0, 18);
            pads.addPad (pd);
        };
        for (auto* b : buttons()) { addAndMakeVisible (b); b->setCompact (true); }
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
        pads.onChange = [this] { repaint(); };
        closeB.onDown = [this] { close(); };
        absB.onDown = [this] { setMode (0); };  absB.isLit = [this] { return prj().mode == 0; };
        relB.onDown = [this] { setMode (1); };  relB.isLit = [this] { return prj().mode == 1; };
        spkDn.onDown = [this] { static const int v[] = { 24, 16, 12, 8, 6, 4, 3, 2 }; for (int x : v) if (x < prj().spokes) { prj().spokes = x; break; } prj().dropOutside(); edited(); };
        spkUp.onDown = [this] { static const int v[] = { 2, 3, 4, 6, 8, 12, 16, 24 }; for (int x : v) if (x > prj().spokes) { prj().spokes = x; break; } prj().dropOutside(); edited(); };
        lanDn.onDown = [this] { prj().lanes = juce::jmax (1, prj().lanes - 1); prj().dropOutside(); edited(); };
        lanUp.onDown = [this] { prj().lanes = juce::jmin (prj().mode == 0 ? spin::kMaxRings : spin::kMaxTurns, prj().lanes + 1); edited(); };
        buildB.onDown = [this] { proc.buildSpokes (deck, proc.isSpokeTrack (deck)); };
        origB.onDown = [this] { if (auto* s = selSlot()) { prj().setLength (s->lane, s->spoke, 0.0f, false); edited(); } };
        stretchB.onDown = [this] { if (auto* s = selSlot()) { prj().setLength (s->lane, s->spoke, s->lengthSpokes > 0 ? s->lengthSpokes : spanOf (s->lane, s->spoke), ! s->stretch); edited(); } };
        stretchB.isLit = [this] { auto* s = selSlot(); return s != nullptr && s->stretch; };
        gainDn.onDown = [this] { if (auto* s = selSlot()) { prj().setGain (s->lane, s->spoke, s->gainDb - 1.0f); edited(); } };
        gainUp.onDown = [this] { if (auto* s = selSlot()) { prj().setGain (s->lane, s->spoke, s->gainDb + 1.0f); edited(); } };
        playB.onDown = [this] { if (auto* s = selSlot()) listen (*s); };
        delB.onDown = [this] { removeSelected(); };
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

    void tick()
    {
        if (! isVisible()) return;
        for (auto* b : buttons()) b->tick();
        pads.tick();
        lib.tick();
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
        titleArea = top.removeFromLeft (300);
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
        auto right = b.removeFromRight (230);
        b.removeFromRight (14);
        inspector = right;
        auto ib = right.reduced (10, 0);
        ib.removeFromTop (130);
        for (auto* p : { &playB, &origB, &stretchB }) { p->setBounds (ib.removeFromTop (30).reduced (0, 2)); ib.removeFromTop (4); }
        auto g = ib.removeFromTop (30);
        gainDn.setBounds (g.removeFromLeft (g.getWidth() / 2).reduced (0, 2).withTrimmedRight (2));
        gainUp.setBounds (g.reduced (0, 2).withTrimmedLeft (2));
        ib.removeFromTop (8);
        delB.setBounds (ib.removeFromTop (30).reduced (0, 2));
        hintArea = right.withTrimmedTop (ib.getY() - right.getY() + 10);
        const int d = juce::jmin (b.getWidth(), b.getHeight());
        dialArea = b.withSizeKeepingCentre (d, d);
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        g.fillAll (col::bg);                                           // opaque : la fenetre entiere devient l'editeur
        auto& p = prj();
        g.setColour (col::text); g.setFont (fnt (20.0f, true));
        g.drawText ("SPOKES  -  DECK " + juce::String (deck == 0 ? "A" : "B"), titleArea, juce::Justification::centredLeft);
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

        // inspecteur
        g.setColour (col::panel); g.fillRoundedRectangle (inspector.toFloat(), col::radius);
        g.setColour (col::line); g.drawRoundedRectangle (inspector.toFloat().reduced (0.5f), col::radius, 1.0f);
        auto ir = inspector.reduced (12, 10);
        g.setColour (col::text); g.setFont (fnt (12.0f, true));
        g.drawText ("SOUND", ir.removeFromTop (18), juce::Justification::centredLeft);
        if (auto* s = selSlot())
        {
            g.setFont (fnt (15.0f, true)); g.setColour (spokesview::soundColour (colourOf (s->lane, s->spoke)));
            g.drawFittedText (spin::slotLabel (*s), ir.removeFromTop (24), juce::Justification::centredLeft, 1);
            g.setColour (col::dim); g.setFont (fnt (12.0f));
            const float sp = spanOf (s->lane, s->spoke);
            g.drawText ((p.mode == 0 ? "Ring " : "Turn ") + juce::String (s->lane + 1) + "  |  spoke " + juce::String (s->spoke + 1), ir.removeFromTop (18), juce::Justification::centredLeft);
            g.drawText (juce::String (sp, 2) + " spokes  |  " + juce::String (sp * spin::kTurnSec / p.spokes, 3) + " s", ir.removeFromTop (18), juce::Justification::centredLeft);
            g.drawText ("Gain " + juce::String (s->gainDb, 1) + " dB" + (s->stretch ? "  |  stretched" : (s->lengthSpokes > 0 ? "  |  cut" : "")), ir.removeFromTop (18), juce::Justification::centredLeft);
        }
        else
        {
            g.setColour (col::dim); g.setFont (fnt (12.0f));
            g.drawFittedText ("Click a sound on the dial", ir.removeFromTop (40), juce::Justification::topLeft, 2);
        }
        g.setColour (col::dim); g.setFont (fnt (11.0f));
        g.drawFittedText ("Drag a pad onto a spoke.\nDrag a sound to move it (onto another sound: swap, Alt: copy).\n"
                          "Drag the white end line to make it shorter or longer (Shift: stretch).\nDouble-click: listen.  Del / right-click: remove.\nEsc: close.",
                          hintArea.reduced (12, 0), juce::Justification::topLeft, 9);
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
    bool isInterestedInDragSource (const SourceDetails& d) override { const auto t = d.description.toString(); return t.startsWith ("pad:") || t.startsWith ("lib:"); }
    void itemDragMove (const SourceDetails& d) override { int l, k; hover = cellAt (d.localPosition.toFloat(), l, k) ? std::pair<int, int> { l, k } : std::pair<int, int> { -1, -1 }; repaint (dialArea); }
    void itemDragExit (const SourceDetails&) override { hover = { -1, -1 }; repaint (dialArea); }
    void itemDropped (const SourceDetails& d) override
    {
        hover = { -1, -1 };
        int l, k;
        const auto t = d.description.toString();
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
    Pad closeB, absB, relB, spkDn, spkUp, lanDn, lanUp, buildB, origB, stretchB, gainDn, gainUp, playB, delB;
    juce::Rectangle<int> titleArea, spkVal, lanVal, dialArea, inspector, hintArea;
    std::pair<int, int> sel { -1, -1 }, hover { -1, -1 };
    enum Mode { NoMode, MoveMode, ResizeMode } mode = NoMode;
    float dragLen = 0, lastA = 0, playA = -1;
    int shownSig = -1;
    spokesview::Map cached;
    bool mapDirty = true;

    std::vector<Pad*> buttons() { return { &closeB, &absB, &relB, &spkDn, &spkUp, &lanDn, &lanUp, &buildB, &origB, &stretchB, &gainDn, &gainUp, &playB, &delB }; }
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

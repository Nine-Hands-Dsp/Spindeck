#pragma once
#include <thread>
// Spindeck - panneau SPOKES : construire un outil de scratch (ABS, disque skipless) ou une routine (REL) facon SpokeBank.
// Inclus dans PluginEditor.cpp (utilise Pad, Live, col::, fnt(), spokesview).

// decoupeur : un fichier complet (break, acapella, disque entier), on choisit un morceau a la souris, on l'ecoute,
// puis on le glisse sur l'anneau / le tour et le rayon voulus
class Chopper : public Live
{
public:
    Chopper (SpinProcessor& p, std::function<const spin::SpokeProject&()> project)
        : proc (p), prj (std::move (project)), loadB ("WAV...", col::text), playB ("PLAY", col::cue), fitB ("FIT", col::dim)
    {
        for (auto* b : { &loadB, &playB, &fitB }) { addAndMakeVisible (b); b->setCompact (true); }
        loadB.onDown = [this] { chooseFile(); };
        playB.onDown = [this] { playSelection(); };
        fitB.onDown = [this] { v0 = 0; v1 = lenSec; repaint(); };
    }

    juce::File source() const { return file; }
    bool hasSelection() const { return s1 > s0 + 0.005; }
    double selStart() const { return s0; }
    double selEnd() const { return s1; }

    void load (const juce::File& f)
    {
        if (! f.existsAsFile()) return;
        proc.chopSource = f;
        file = f; peaks.clear(); lenSec = 0; s0 = s1 = 0; loading = true;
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
        for (auto* b : { &loadB, &playB, &fitB }) b->tick();
        if (proc.chopSource != file && proc.chopSource.existsAsFile()) load (proc.chopSource);   // projet rouvert
        if (pending != nullptr && pending->done.load())
        {
            peaks = std::move (pending->peaks); lenSec = pending->len; hopSec = pending->hop;
            pending = nullptr; loading = false; v0 = 0; v1 = lenSec;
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
        loadB.setBounds (head.removeFromLeft (64).reduced (2, 1));
        playB.setBounds (head.removeFromLeft (56).reduced (2, 1));
        fitB.setBounds (head.removeFromLeft (44).reduced (2, 1));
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
        if (file == juce::File()) info = "Load a full WAV (WAV... or drop a file / a library track here), select a part with the mouse, then drag it onto a spoke";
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
                        dc->startDragging ("chop:" + juce::String (s0, 5) + "|" + juce::String (s1, 5), this);
                    }
                return;
            default: return;
        }
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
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
        if (file.existsAsFile() && hasSelection()) proc.previewRegion (file, s0, s1);
    }

private:
    struct Job { std::vector<float> peaks; double len = 0, hop = 0.01; std::atomic<bool> done { false }; };
    SpinProcessor& proc;
    std::function<const spin::SpokeProject&()> prj;
    Pad loadB, playB, fitB;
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
          chopper (p, [this] () -> const spin::SpokeProject& { return prj(); })
    {
        addAndMakeVisible (chopper);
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
        g.drawText ("turntablism made simple  |  1 turn = 1.8 s at 33 1/3", titleArea.withTrimmedLeft (78), juce::Justification::centredLeft);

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

        const int d = juce::jmin (b.getHeight(), 260);
        dialArea = b.removeFromRight (d).withSizeKeepingCentre (d, d);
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
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("lib:") || d.description.toString().startsWith ("chop:"); }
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
        int l, k;
        if (! cellAt (d.localPosition.toInt(), l, k)) return;
        if (desc.startsWith ("chop:"))                      // chop pose sur la ligne et la case choisies
        {
            const auto r = desc.fromFirstOccurrenceOf ("chop:", false, false);
            const double s0 = r.upToFirstOccurrenceOf ("|", false, false).getDoubleValue(), s1 = r.fromFirstOccurrenceOf ("|", false, false).getDoubleValue();
            const auto f = chopper.source();
            prj().setChop (l, k, f.getFullPathName(), s0, s1, f.getFileNameWithoutExtension().substring (0, 10) + " " + spin::formatTime (s0, true));
            selLane = l; selSpoke = k;
            edited();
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
    juce::Rectangle<int> titleArea, spkVal, lanVal, offVal, gridArea, dialArea, statusArea;
    float cellW = 10, cellH = 10;
    int selLane = -1, selSpoke = -1, hoverLane = -1, hoverSpoke = -1, shownLane = -2, shownDeck = -1;
    bool dragOver = false, movePending = false, moving = false, moveCopy = false;
    juce::String shownStatus;
    std::map<juce::String, std::vector<float>> envelopes;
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
    const std::vector<float>* envelopeOf (const spin::SpokeSlot& sl)
    {
        const auto& path = sl.path;
        const auto key = path + (prj().trimSilence ? "|t|" : "|n|") + juce::String (sl.startSec, 4) + "|" + juce::String (sl.endSec, 4);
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
                if (prj().trimSilence)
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

    void cellMenu (int l, int k)
    {
        auto& p = prj();
        const auto* s = p.find (l, k);
        juce::PopupMenu m;
        m.addSectionHeader ((p.mode == 0 ? "Ring " : "Turn ") + juce::String (l + 1) + "  |  spoke " + juce::String (k + 1)
                            + (s != nullptr ? "  |  " + spin::slotLabel (*s) : juce::String()));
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

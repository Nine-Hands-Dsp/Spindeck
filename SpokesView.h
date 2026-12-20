#pragma once
#include <map>
// Spindeck - SPOKES : dessin des rayons et des formes d'onde (platine, panneau, carte imprimable).
// Inclus dans PluginEditor.cpp apres les couleurs (col::) et fnt().
//
// Un tour = kBins tranches de 2,5 ms. La tranche b est a l'angle offset + b * 360 / kBins (0 = 12 h).
// ABS : chaque anneau boucle sur lui-meme ; REL : les tours se suivent (un son long deborde sur le tour suivant).

// petite fenetre pour renommer (pad, son)
inline void spinAskName (const juce::String& title, const juce::String& current, std::function<void (const juce::String&)> done)
{
    auto* w = new juce::AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", current);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, done] (int r)
    {
        const auto t = w->getTextEditorContents ("name").trim();
        if (r == 1 && t.isNotEmpty() && done) done (t);
    }), true);
}

namespace spokesview
{
    // curseur de redimensionnement : double fleche toujours perpendiculaire a la ligne de fin du son
    // (la ligne est un rayon a l'angle `a`, 0 = 12 h, sens horaire ; la fleche suit donc le sillon)
    inline juce::MouseCursor resizeCursor (float a)
    {
        static std::map<int, juce::MouseCursor> cache;
        int key = (int) std::lround (juce::radiansToDegrees (a) / 5.0f) * 5;
        key = ((key % 180) + 180) % 180;                                   // une double fleche est symetrique
        auto it = cache.find (key);
        if (it != cache.end()) return it->second;
        const int S = 32;
        juce::Image img (juce::Image::ARGB, S, S, true);
        {
            juce::Graphics g (img);
            const float t = juce::degreesToRadians ((float) key);
            const juce::Point<float> c (S * 0.5f, S * 0.5f), d (std::cos (t), std::sin (t));   // tangente au cercle
            const juce::Point<float> n (-d.y, d.x);
            const float L = 12.0f, head = 6.0f, w = 4.5f;
            juce::Path p;
            auto P = [&] (float along, float across) { return c + d * along + n * across; };
            p.startNewSubPath (P (L, 0));
            p.lineTo (P (L - head, w)); p.lineTo (P (L - head, 1.3f)); p.lineTo (P (-L + head, 1.3f)); p.lineTo (P (-L + head, w));
            p.lineTo (P (-L, 0));
            p.lineTo (P (-L + head, -w)); p.lineTo (P (-L + head, -1.3f)); p.lineTo (P (L - head, -1.3f)); p.lineTo (P (L - head, -w));
            p.closeSubPath();
            g.setColour (juce::Colours::black); g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::mitered));
            g.setColour (juce::Colours::white); g.fillPath (p);
        }
        return cache.emplace (key, juce::MouseCursor (img, S / 2, S / 2)).first->second;
    }

    constexpr int kBins = 720;                      // 1,8 s / 720 = 2,5 ms par tranche (la forme d'onde reelle)

    // couleurs lisibles par les daltoniens (Okabe-Ito)
    inline juce::Colour soundColour (int i)
    {
        static const juce::uint32 c[8] = { 0xffe69f00, 0xff56b4e9, 0xff009e73, 0xfff0e442, 0xff0072b2, 0xffd55e00, 0xffcc79a7, 0xffd9d9d9 };
        if (i >= 0x1000000) return juce::Colour (0xff000000u | ((juce::uint32) i & 0xffffffu));       // couleur choisie
        return juce::Colour (c[(size_t) ((i % 8) + 8) % 8]);
    }

    struct Map
    {
        int mode = 0;                     // 0 = ABS, 1 = REL
        int spokes = 12, lanes = 1, offsetDeg = 30;
        std::vector<juce::String> names;  // lane * spokes + rayon
        std::vector<float> spans;
        std::vector<int> colours;
        std::vector<float> wave;          // lanes * kBins, crete 0..1
        std::vector<int> owner;           // lanes * kBins, couleur du son qui joue a cet endroit (-1 = rien)
        bool valid() const { return spokes > 1 && lanes > 0 && (int) names.size() == spokes * lanes && (int) wave.size() == lanes * kBins; }

        int startBin (int k) const { return (int) std::lround ((double) k * kBins / spokes); }

        // proprietaire de chaque tranche : le dernier son qui a demarre avant elle
        void computeOwners()
        {
            owner.assign ((size_t) (lanes * kBins), -1);
            for (int L = 0; L < lanes; ++L)
                for (int k = 0; k < spokes; ++k)
                {
                    const size_t i = (size_t) (L * spokes + k);
                    if (names[i].isEmpty()) continue;
                    const int b0 = startBin (k);
                    int len = juce::jmax (1, (int) std::lround (spans[i] * kBins / spokes));
                    if (mode == 0) len = juce::jmin (len, kBins);
                    for (int j = 0; j < len; ++j)
                    {
                        int L2 = L, b = b0 + j;
                        if (mode == 0) b %= kBins;                       // ABS : on reste dans l'anneau
                        else { L2 += b / kBins; b %= kBins; if (L2 >= lanes) break; }
                        owner[(size_t) (L2 * kBins + b)] = colours[i];
                    }
                }
        }

        static Map fromTrack (const spin::Track& t)
        {
            Map m;
            m.mode = t.spokeMode == 2 ? 1 : 0;
            m.spokes = t.spokeCount; m.lanes = t.spokeLanes; m.offsetDeg = t.spokeOffsetDeg;
            m.names = t.spokeNames; m.spans = t.spokeSpan; m.colours = t.spokeColour;
            m.wave.assign ((size_t) (m.lanes * kBins), 0.0f);
            const double turn = t.turnFrames, binLen = turn / kBins, off = m.offsetDeg / 360.0 * turn;
            const int cols = (int) t.wPeak.size();
            for (int L = 0; L < m.lanes; ++L)
                for (int b = 0; b < kBins; ++b)
                {
                    double f0 = off + b * binLen;
                    if (m.mode == 0) f0 = std::fmod (f0, turn);
                    f0 += L * turn;
                    const int c0 = (int) (f0 / spin::kWaveHop), c1 = (int) ((f0 + binLen) / spin::kWaveHop);
                    int pk = 0;
                    for (int c = c0; c <= c1 && c < cols; ++c) pk = juce::jmax (pk, (int) t.wPeak[(size_t) c]);
                    m.wave[(size_t) (L * kBins + b)] = pk / 255.0f;
                }
            m.computeOwners();
            return m;
        }

        // projet pas encore construit : enveloppe de chaque son (tranches de 2,5 ms, depuis l'attaque) donnee par `env`
        static Map fromProject (const spin::SpokeProject& p, const std::function<const std::vector<float>* (const spin::SpokeSlot&)>& env)
        {
            Map m;
            m.mode = p.mode; m.spokes = p.spokes; m.lanes = p.lanes; m.offsetDeg = p.offsetDeg;
            const size_t n = (size_t) (m.spokes * m.lanes);
            m.names.assign (n, {}); m.spans.assign (n, 0.0f); m.colours.assign (n, 0);
            m.wave.assign ((size_t) (m.lanes * kBins), 0.0f);
            juce::StringArray uniq;
            for (const auto& s : p.slots)
            {
                if (s.lane >= m.lanes || s.spoke >= m.spokes) continue;
                const size_t k = (size_t) (s.lane * m.spokes + s.spoke);
                m.names[k] = spin::slotLabel (s);
                const auto id = s.path + "|" + juce::String (s.startSec, 4);
                uniq.addIfNotAlreadyThere (id);
                m.colours[k] = spin::displayColour (s.colour, uniq.indexOf (id));
                const auto* e0 = env ? env (s) : nullptr;
                std::vector<float> shaped;
                const std::vector<float>* e = e0;
                if (e0 != nullptr && ! e0->empty() && s.lengthSpokes > 0)       // longueur reglee : coupe ou etire
                {
                    const int nat = (int) e0->size(), tgt = juce::jmax (1, (int) std::lround (s.lengthSpokes * kBins / m.spokes));
                    shaped.resize ((size_t) tgt);
                    for (int j = 0; j < tgt; ++j)
                        shaped[(size_t) j] = (s.stretch || tgt > nat) ? (*e0)[(size_t) juce::jmin (nat - 1, (int) ((double) j * nat / tgt))]
                                                                       : (*e0)[(size_t) j];
                    e = &shaped;
                }
                const int len = e != nullptr && ! e->empty() ? (int) e->size() : kBins / m.spokes;
                m.spans[k] = juce::jlimit (0.15f, (float) m.spokes, (float) len * m.spokes / kBins);
                const float g = juce::Decibels::decibelsToGain (s.gainDb);
                const int b0 = m.startBin (s.spoke);
                const int maxLen = m.mode == 0 ? kBins - 1 : (m.lanes - s.lane) * kBins - b0;
                for (int j = 0; j < juce::jmin (len, maxLen); ++j)
                {
                    int L = s.lane, b = b0 + j;
                    if (m.mode == 0) b %= kBins; else { L += b / kBins; b %= kBins; }
                    auto& w = m.wave[(size_t) (L * kBins + b)];
                    w = juce::jmax (w, juce::jmin (1.0f, (e != nullptr ? (*e)[(size_t) j] : 0.5f) * g));
                }
            }
            m.computeOwners();
            return m;
        }
    };

    inline float shape (float v) { return 0.03f + 0.97f * juce::jlimit (0.0f, 1.0f, v); }    // amplitude reelle (lineaire)

    // formes d'onde circulaires, une bande par anneau (ou par tour), construites une fois puis tournees au dessin
    struct Dial
    {
        struct Run { int lane, colour; juce::Path path, sector; };
        std::vector<Run> runs;
        juce::Point<float> c;
        float rOut = 0, rIn = 0, dir = 1;
        int bands = 1;
        bool onlyLane = false;

        // onlyLane : un seul tour sur toute la surface (REL sur la platine) ; la bande montre alors le tour `lane` au dessin
        void build (const Map& m, juce::Point<float> centre, float ro, float ri, float direction, bool single)
        {
            runs.clear();
            c = centre; rOut = ro; rIn = ri; dir = direction; onlyLane = single;
            if (! m.valid()) return;
            bands = single ? 1 : m.lanes;
            const float bw = (rOut - rIn) / (float) bands;
            const float off = juce::degreesToRadians ((float) m.offsetDeg), step = juce::MathConstants<float>::twoPi / kBins;
            for (int L = 0; L < m.lanes; ++L)
            {
                const int band = single ? 0 : L;
                // forme d'onde complete (les deux alternances), centree dans le sillon
                const float rm = rOut - (band + 0.5f) * bw, hw = bw * 0.45f;
                const float r1 = rOut - band * bw, r0 = r1 - bw;
                int b = 0;
                while (b < kBins)
                {
                    const int own = m.owner[(size_t) (L * kBins + b)];
                    int e = b;
                    while (e < kBins && m.owner[(size_t) (L * kBins + e)] == own) ++e;
                    juce::Path p;
                    auto pt = [&] (int bin, float r)
                    {
                        const float a = dir * (off + (bin + 0.5f) * step);
                        return juce::Point<float> (c.x + std::sin (a) * r, c.y - std::cos (a) * r);
                    };
                    const int last = juce::jmin (e, kBins - 1);
                    for (int i = b; i <= last; ++i)
                    {
                        const float a = shape (m.wave[(size_t) (L * kBins + juce::jmin (i, kBins - 1))]) * hw;
                        auto q = pt (i, rm + a);
                        if (i == b) p.startNewSubPath (q); else p.lineTo (q);
                    }
                    for (int i = last; i >= b; --i) p.lineTo (pt (i, rm - shape (m.wave[(size_t) (L * kBins + i)]) * hw));   // alternance negative
                    p.closeSubPath();
                    juce::Path sec;                                     // secteur du son (fond clair et contour)
                    if (own >= 0)
                    {
                        const float a0 = dir * (off + b * step), a1 = dir * (off + (last + 1) * step);
                        sec.addPieSegment (c.x - r1, c.y - r1, 2 * r1, 2 * r1, juce::jmin (a0, a1), juce::jmax (a0, a1), r0 / r1);
                    }
                    runs.push_back ({ L, own, std::move (p), std::move (sec) });
                    b = e;
                }
            }
        }

        void paint (juce::Graphics& g, float rot, int lane, const Map& m) const
        {
            const auto tr = juce::AffineTransform::rotation (rot, c.x, c.y);
            const float bw = (rOut - rIn) / (float) bands;
            for (int band = 0; band < bands; ++band)
            {
                const float r1 = rOut - band * bw, r0 = r1 - bw;
                const bool active = onlyLane || lane < 0 || band == lane;
                juce::Path ring;
                ring.addEllipse (c.x - r1, c.y - r1, 2 * r1, 2 * r1);
                ring.addEllipse (c.x - r0, c.y - r0, 2 * r0, 2 * r0);
                ring.setUsingNonZeroWinding (false);
                g.setColour (juce::Colours::black.withAlpha (active ? 0.28f : 0.12f));
                g.fillPath (ring);
                g.setColour (juce::Colours::white.withAlpha (0.07f));      // separation entre deux sillons
                g.drawEllipse (c.x - r0, c.y - r0, 2 * r0, 2 * r0, 0.6f);
            }
            for (const auto& r : runs)
            {
                if (onlyLane && r.lane != juce::jlimit (0, m.lanes - 1, lane)) continue;
                const bool active = onlyLane || lane < 0 || r.lane == lane;
                const auto colr = r.colour < 0 ? juce::Colour (0xff6a7078) : soundColour (r.colour);
                if (! r.sector.isEmpty())
                {
                    g.setColour (colr.withAlpha (active ? 0.13f : 0.05f));
                    g.fillPath (r.sector, tr);
                    g.setColour (colr.withAlpha (active ? 0.55f : 0.2f));
                    g.strokePath (r.sector, juce::PathStrokeType (1.0f), tr);
                }
                g.setColour (colr.withAlpha (active ? 0.92f : 0.38f));
                g.fillPath (r.path, tr);
            }
        }
    };

    // rayons, numeros et noms des sons (par-dessus les formes d'onde)
    inline void drawSpokesAndNames (juce::Graphics& g, juce::Point<float> c, float rOut, float rIn, float rot, float dir,
                                    const Map& m, int lane, bool onlyLane, bool names, float fontScale = 1.0f)
    {
        if (! m.valid()) return;
        const float step = juce::MathConstants<float>::twoPi / (float) m.spokes;
        const float off = juce::degreesToRadians ((float) m.offsetDeg);
        auto ang = [&] (float theta) { return rot + dir * theta; };
        const int bands = onlyLane ? 1 : m.lanes;
        const float bw = (rOut - rIn) / (float) bands;

        for (int k = 0; k < m.spokes; ++k)
        {
            const float a = ang (off + k * step);
            const float sx = std::sin (a), sy = -std::cos (a);
            g.setColour (juce::Colours::white.withAlpha (k == 0 ? 0.9f : 0.30f));
            g.drawLine (c.x + sx * rIn, c.y + sy * rIn, c.x + sx * rOut, c.y + sy * rOut, k == 0 ? 2.0f : 0.9f);
            const float fh = juce::jlimit (8.0f, 14.0f * fontScale, rOut * 0.055f);
            const float rn = rOut + fh * 0.75f;
            juce::Rectangle<float> nr (fh * 1.8f, fh);
            nr.setCentre (c.x + sx * rn, c.y + sy * rn);
            g.setFont (fnt (fh, k == 0));
            g.setColour (k == 0 ? juce::Colours::white : juce::Colours::white.withAlpha (0.75f));
            g.drawText (juce::String (k + 1), nr, juce::Justification::centred);
        }
        if (! names) return;
        for (int b = 0; b < bands; ++b)
        {
            const int L = onlyLane ? juce::jlimit (0, m.lanes - 1, lane) : b;
            const bool active = onlyLane || lane < 0 || L == lane;
            if (! active || bw < 11.0f) continue;
            const float r1 = rOut - b * bw, r0 = r1 - bw, rm = (r0 + r1) * 0.5f;
            for (int k = 0; k < m.spokes; ++k)
            {
                const size_t i = (size_t) (L * m.spokes + k);
                if (m.names[i].isEmpty()) continue;
                const float am = ang (off + (k + juce::jmin (1.0f, m.spans[i]) * 0.5f) * step);
                const float fh = juce::jlimit (8.0f, 13.0f * fontScale, bw * 0.38f);
                g.setFont (fnt (fh, true));
                const auto txt = m.names[i];
                const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), txt) + 6.0f;
                juce::Rectangle<float> tr (tw, fh + 2);
                tr.setCentre (c.x + std::sin (am) * rm, c.y - std::cos (am) * rm);
                g.setColour (juce::Colours::black.withAlpha (0.6f));
                g.fillRoundedRectangle (tr, 3.0f);
                g.setColour (soundColour (m.colours[i]).brighter (0.5f));
                g.drawText (txt, tr, juce::Justification::centred);
            }
        }
    }

    // forme d'onde d'un anneau / tour a plat (panneau SPOKES)
    inline void drawStrip (juce::Graphics& g, juce::Rectangle<float> r, const Map& m, int L, float alpha)
    {
        if (! m.valid()) return;
        const float hw = r.getHeight() * 0.44f, cy = r.getCentreY(), bx = r.getWidth() / kBins;
        int b = 0;
        while (b < kBins)
        {
            const int own = m.owner[(size_t) (L * kBins + b)];
            int e = b;
            while (e < kBins && m.owner[(size_t) (L * kBins + e)] == own) ++e;
            juce::Path p;
            const int last = juce::jmin (e, kBins - 1);
            for (int i = b; i <= last; ++i)
            {
                const float x = r.getX() + (i + 0.5f) * bx, a = shape (m.wave[(size_t) (L * kBins + i)]) * hw;
                if (i == b) p.startNewSubPath (x, cy - a); else p.lineTo (x, cy - a);
            }
            for (int i = last; i >= b; --i)
                p.lineTo (r.getX() + (i + 0.5f) * bx, cy + shape (m.wave[(size_t) (L * kBins + i)]) * hw);
            p.closeSubPath();
            g.setColour ((own < 0 ? juce::Colour (0xff8a9099) : soundColour (own)).withAlpha (alpha));
            g.fillPath (p);
            b = e;
        }
    }

    // carte imprimable : un cadran (ABS : tous les anneaux ; REL : un cadran par tour) + legende
    inline juce::Image renderMap (const Map& m, const juce::String& title)
    {
        const int dials = m.mode == 0 ? 1 : m.lanes;
        const int cols = m.mode == 0 ? 1 : juce::jmin (4, dials);
        const int rows = (dials + cols - 1) / cols;
        const int dialPx = m.mode == 0 ? 1400 : 560;
        const int legendW = 620;
        const int W = cols * dialPx + legendW, H = juce::jmax (rows * (dialPx + 60) + 140, 900);
        // carte a imprimer : papier clair, encre sombre (comme la carte SpokeBank) ; les couleurs des sons restent pour les reperer
        juce::Image dark (juce::Image::RGB, W, H, true);
        juce::Graphics g (dark);
        g.fillAll (juce::Colour (0xff111214));
        g.setColour (juce::Colours::white);
        g.setFont (fnt (44.0f, true));
        g.drawText (title, 40, 24, W - 80, 56, juce::Justification::centredLeft);
        g.setFont (fnt (22.0f));
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.drawText (juce::String (m.mode == 0 ? "ABS" : "REL") + "  |  " + juce::String (m.spokes) + " spokes ("
                    + juce::String (360.0 / m.spokes, 1) + " deg, " + juce::String (spin::kTurnSec / m.spokes, 3) + " s)  |  33 1/3 RPM  |  offset "
                    + juce::String (m.offsetDeg) + " deg  |  12 o'clock = start",
                    40, 80, W - 80, 30, juce::Justification::centredLeft);

        for (int d = 0; d < dials; ++d)
        {
            const int cx0 = (d % cols) * dialPx, cy0 = 130 + (d / cols) * (dialPx + 60);
            const juce::Point<float> c (cx0 + dialPx * 0.5f, cy0 + dialPx * 0.5f);
            const float rOut = dialPx * 0.42f, rIn = dialPx * (m.mode == 0 ? 0.16f : 0.14f);
            g.setColour (juce::Colour (0xff1d1f23));
            g.fillEllipse (c.x - rOut - 14, c.y - rOut - 14, 2 * rOut + 28, 2 * rOut + 28);
            Dial dial;
            dial.build (m, c, rOut, rIn, 1.0f, m.mode != 0);
            dial.paint (g, 0.0f, m.mode == 0 ? -1 : d, m);
            drawSpokesAndNames (g, c, rOut, rIn, 0.0f, 1.0f, m, m.mode == 0 ? -1 : d, m.mode != 0, true, m.mode == 0 ? 1.4f : 1.0f);
            g.setColour (juce::Colours::white);
            g.setFont (fnt (m.mode == 0 ? 30.0f : 24.0f, true));
            g.drawText (m.mode == 0 ? juce::String ("SKIPLESS") : "TURN " + juce::String (d + 1),
                        juce::Rectangle<float> (rIn * 2, 40).withCentre (c), juce::Justification::centred);
            if (m.mode == 0)
                for (int l = 0; l < m.lanes; ++l)      // numero de chaque anneau, sur l'axe de 6 h
                {
                    const float bw = (rOut - rIn) / m.lanes, rm = rOut - (l + 0.5f) * bw;
                    juce::Rectangle<float> rr (60, 26); rr.setCentre (c.x, c.y + rm);
                    g.setColour (juce::Colours::black.withAlpha (0.7f)); g.fillRoundedRectangle (rr, 6);
                    g.setColour (juce::Colours::white); g.setFont (fnt (18.0f, true));
                    g.drawText ("R" + juce::String (l + 1), rr, juce::Justification::centred);
                }
        }

        int y = 140;
        const int lx = W - legendW + 20;
        g.setColour (juce::Colours::white); g.setFont (fnt (26.0f, true));
        g.drawText ("SOUNDS", lx, y, legendW - 40, 34, juce::Justification::centredLeft);
        y += 44;
        g.setFont (fnt (20.0f));
        for (int L = 0; L < m.lanes && y < H - 30; ++L)
            for (int k = 0; k < m.spokes && y < H - 30; ++k)
            {
                const size_t i = (size_t) (L * m.spokes + k);
                if (m.names[i].isEmpty()) continue;
                g.setColour (soundColour (m.colours[i]));
                g.fillRoundedRectangle ((float) lx, (float) y + 4, 22, 22, 4);
                g.setColour (juce::Colours::white);
                g.drawText ((m.mode == 0 ? "R" : "T") + juce::String (L + 1) + "  spoke " + juce::String (k + 1) + "   " + m.names[i],
                            lx + 34, y, legendW - 60, 30, juce::Justification::centredLeft);
                y += 32;
            }
        g.setColour (juce::Colours::white.withAlpha (0.4f));
        g.setFont (fnt (16.0f));
        g.drawText ("SPINDECK  |  NINE HANDS | DSP", lx, H - 40, legendW - 40, 24, juce::Justification::centredLeft);
        // inversion des gris (fond -> papier creme, texte -> encre), couleurs des sons conservees en teinte
        juce::Image img (juce::Image::RGB, W, H, true);
        {
            const juce::Image::BitmapData src (dark, juce::Image::BitmapData::readOnly), dst (img, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x)
                {
                    const auto c = src.getPixelColour (x, y);
                    const float sat = c.getSaturation(), br = c.getBrightness();
                    juce::Colour o;
                    if (sat * br < 0.16f)                                    // gris et teintes sombres : on inverse vers le papier
                    {
                        const float v = 1.0f - br;
                        o = juce::Colour (0xff2a2825).interpolatedWith (juce::Colour (0xfff1ede4), v);
                    }
                    else o = c.withBrightness (juce::jmin (1.0f, br * 0.85f)).interpolatedWith (juce::Colour (0xfff1ede4), 0.25f * (1.0f - br));
                    dst.setPixelColour (x, y, o);
                }
        }
        return img;
    }
}

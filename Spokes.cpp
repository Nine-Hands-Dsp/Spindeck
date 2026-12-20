#include "Spokes.h"
#include <cmath>
#include <map>

namespace spin
{
//==============================================================================
const SpokeSlot* SpokeProject::find (int lane, int spoke) const
{
    for (auto& s : slots) if (s.lane == lane && s.spoke == spoke) return &s;
    return nullptr;
}

void SpokeProject::set (int lane, int spoke, const juce::String& path)
{
    for (auto& s : slots) if (s.lane == lane && s.spoke == spoke) { s = SpokeSlot(); s.lane = lane; s.spoke = spoke; s.path = path; return; }
    SpokeSlot n; n.lane = lane; n.spoke = spoke; n.path = path;
    slots.push_back (n);
}

void SpokeProject::setChop (int lane, int spoke, const juce::String& path, double s0, double s1, const juce::String& label)
{
    set (lane, spoke, path);
    for (auto& s : slots) if (s.lane == lane && s.spoke == spoke) { s.startSec = juce::jmax (0.0, s0); s.endSec = juce::jmax (s.startSec, s1); s.label = label; }
}

void SpokeProject::placePad (int lane, int spoke, const SpokePad& p)
{
    if (p.endSec > p.startSec) setChop (lane, spoke, p.path, p.startSec, p.endSec, p.label);
    else { set (lane, spoke, p.path); for (auto& s : slots) if (s.lane == lane && s.spoke == spoke) s.label = p.label; }
    for (auto& s : slots) if (s.lane == lane && s.spoke == spoke) { s.stems = p.stems; s.colour = p.colour; }
}

void SpokeProject::clear (int lane, int spoke)
{
    slots.erase (std::remove_if (slots.begin(), slots.end(), [&] (const SpokeSlot& s) { return s.lane == lane && s.spoke == spoke; }), slots.end());
}

void SpokeProject::setGain (int lane, int spoke, float db)
{
    for (auto& s : slots) if (s.lane == lane && s.spoke == spoke) s.gainDb = juce::jlimit (-24.0f, 12.0f, db);
}

void SpokeProject::setLength (int lane, int spoke, float len, bool st)
{
    for (auto& s : slots) if (s.lane == lane && s.spoke == spoke) { s.lengthSpokes = len <= 0 ? 0.0f : juce::jlimit (0.1f, (float) kMaxSpokes * kMaxTurns, len); s.stretch = st && len > 0; }
}

bool SpokeProject::move (int fl, int fk, int tl, int tk, bool copy)
{
    if ((fl == tl && fk == tk) || tl < 0 || tk < 0 || tl >= lanes || tk >= spokes) return false;
    auto it = std::find_if (slots.begin(), slots.end(), [&] (const SpokeSlot& s) { return s.lane == fl && s.spoke == fk; });
    if (it == slots.end()) return false;
    auto dst = std::find_if (slots.begin(), slots.end(), [&] (const SpokeSlot& s) { return s.lane == tl && s.spoke == tk; });
    if (copy)
    {
        SpokeSlot c = *it; c.lane = tl; c.spoke = tk;
        if (dst != slots.end()) *dst = c; else slots.push_back (c);
        return true;
    }
    if (dst != slots.end()) { dst->lane = fl; dst->spoke = fk; }
    it->lane = tl; it->spoke = tk;
    return true;
}

void SpokeProject::dropOutside()
{
    slots.erase (std::remove_if (slots.begin(), slots.end(), [&] (const SpokeSlot& s) { return s.lane >= lanes || s.spoke >= spokes; }), slots.end());
}

juce::ValueTree SpokeProject::toTree() const
{
    juce::ValueTree v ("SPOKES");
    v.setProperty ("mode", mode, nullptr);
    v.setProperty ("spokes", spokes, nullptr);
    v.setProperty ("lanes", lanes, nullptr);
    v.setProperty ("offset", offsetDeg, nullptr);
    v.setProperty ("master", master, nullptr);
    v.setProperty ("trim", trimSilence, nullptr);
    if (name.isNotEmpty()) v.setProperty ("name", name, nullptr);
    if (labelColour != 0) v.setProperty ("labelColour", juce::String::toHexString ((juce::int64) labelColour), nullptr);
    if (labelImage.isNotEmpty()) v.setProperty ("labelImage", labelImage, nullptr);
    for (auto& s : slots)
    {
        juce::ValueTree c ("S");
        c.setProperty ("l", s.lane, nullptr);
        c.setProperty ("k", s.spoke, nullptr);
        c.setProperty ("p", s.path, nullptr);
        c.setProperty ("g", (double) s.gainDb, nullptr);
        if (s.lengthSpokes > 0) { c.setProperty ("len", (double) s.lengthSpokes, nullptr); c.setProperty ("st", s.stretch, nullptr); }
        if (s.isChop()) { c.setProperty ("s0", s.startSec, nullptr); c.setProperty ("s1", s.endSec, nullptr); }
        if (s.label.isNotEmpty()) c.setProperty ("name", s.label, nullptr);
        if (s.stems != 0) c.setProperty ("stems", s.stems, nullptr);
        if (s.colour != 0) c.setProperty ("col", juce::String::toHexString ((juce::int64) s.colour), nullptr);
        v.appendChild (c, nullptr);
    }
    for (int b = 0; b < kPadBanks; ++b)
        for (auto& pd : pads[b])
        {
            juce::ValueTree c ("PAD");
            c.setProperty ("bank", b, nullptr);
            c.setProperty ("p", pd.path, nullptr);
            c.setProperty ("name", pd.label, nullptr);
            c.setProperty ("s0", pd.startSec, nullptr);
            c.setProperty ("s1", pd.endSec, nullptr);
            if (pd.stems != 0) c.setProperty ("stems", pd.stems, nullptr);
            if (pd.colour != 0) c.setProperty ("col", juce::String::toHexString ((juce::int64) pd.colour), nullptr);
            v.appendChild (c, nullptr);
        }
    return v;
}

SpokeProject SpokeProject::fromTree (const juce::ValueTree& v)
{
    SpokeProject p;
    if (! v.isValid()) return p;
    p.mode = juce::jlimit (0, 1, (int) v.getProperty ("mode", 0));
    p.spokes = juce::jlimit (2, kMaxSpokes, (int) v.getProperty ("spokes", 12));
    p.lanes = juce::jlimit (1, p.mode == 0 ? kMaxRings : kMaxTurns, (int) v.getProperty ("lanes", 6));
    p.offsetDeg = juce::jlimit (0, 359, (int) v.getProperty ("offset", 30));
    p.master = juce::jlimit (0, 3, (int) v.getProperty ("master", 0));
    p.trimSilence = (bool) v.getProperty ("trim", true);
    p.name = v.getProperty ("name").toString();
    p.labelColour = (juce::uint32) v.getProperty ("labelColour").toString().getHexValue64();
    p.labelImage = v.getProperty ("labelImage").toString();
    for (auto c : v)
        if (c.hasType ("S"))
        {
            SpokeSlot s;
            s.lane = (int) c.getProperty ("l"); s.spoke = (int) c.getProperty ("k"); s.path = c.getProperty ("p").toString();
            s.gainDb = (float) (double) c.getProperty ("g", 0.0);
            s.lengthSpokes = (float) (double) c.getProperty ("len", 0.0); s.stretch = (bool) c.getProperty ("st", false);
            s.startSec = (double) c.getProperty ("s0", 0.0); s.endSec = (double) c.getProperty ("s1", 0.0);
            s.label = c.getProperty ("name").toString();
            s.stems = (int) c.getProperty ("stems", 0);
            s.colour = (juce::uint32) c.getProperty ("col").toString().getHexValue64();
            p.slots.push_back (s);
        }
        else if (c.hasType ("PAD"))
        {
            SpokePad pd;
            pd.path = c.getProperty ("p").toString(); pd.label = c.getProperty ("name").toString();
            pd.startSec = (double) c.getProperty ("s0", 0.0); pd.endSec = (double) c.getProperty ("s1", 0.0);
            pd.stems = (int) c.getProperty ("stems", 0);
            pd.colour = (juce::uint32) c.getProperty ("col").toString().getHexValue64();
            p.pads[juce::jlimit (0, kPadBanks - 1, (int) c.getProperty ("bank", 0))].push_back (pd);
        }
    p.dropOutside();
    return p;
}

float SpokeProject::targetLufs (int master)
{
    const float t[4] = { 0.0f, -18.0f, -14.0f, -10.0f };
    return t[juce::jlimit (0, 3, master)];
}

juce::String slotLabel (const SpokeSlot& s)
{
    if (s.label.isEmpty()) return spokeLabel (s.path);
    return s.label.length() > 18 ? s.label.substring (0, 17) + "." : s.label;
}

bool saveSpokesFile (const SpokeProject& p, const juce::File& f)
{
    auto v = p.toTree();
    v.setProperty ("app", "Spindeck", nullptr);
    v.setProperty ("format", 1, nullptr);
    if (auto x = v.createXml()) return x->writeTo (f);
    return false;
}

bool loadSpokesFile (SpokeProject& p, const juce::File& f)
{
    auto x = juce::XmlDocument::parse (f);
    if (x == nullptr || ! x->hasTagName ("SPOKES")) return false;
    p = SpokeProject::fromTree (juce::ValueTree::fromXml (*x));
    return true;
}

juce::String spokeLabel (const juce::String& path)
{
    auto n = juce::File (path).getFileNameWithoutExtension().replaceCharacter ('_', ' ').trim();
    return n.length() > 18 ? n.substring (0, 17) + "." : n;
}

//==============================================================================
// separation grossiere (basses / voix / instruments)
void StemSplitter::prepare (double sr)
{
    juce::dsp::ProcessSpec spec { sr, 512, 2 };
    for (auto* f : { &x150, &x250, &x4k }) f->prepare (spec);
    x150.setCutoffFrequency (150.0f); x250.setCutoffFrequency (250.0f); x4k.setCutoffFrequency (4000.0f);
    reset();
}
void StemSplitter::reset()
{
    for (auto* f : { &x150, &x250, &x4k }) f->reset();
}
// basses < 150 Hz ; voix = centre (milieu stereo) 250 Hz - 4 kHz ; instruments = tout le reste
void StemSplitter::process (float& l, float& r, int mask) noexcept
{
    if (mask == 0) return;
    float lowL, hiL, lowR, hiR, aL, bL, aR, bR, mL, tL, mR, tR;
    x150.processSample (0, l, lowL, hiL); x150.processSample (1, r, lowR, hiR);
    x250.processSample (0, hiL, aL, bL);  x250.processSample (1, hiR, aR, bR);
    x4k.processSample (0, bL, mL, tL);    x4k.processSample (1, bR, mR, tR);
    const float voc = 0.5f * (mL + mR);
    const float il = aL + (mL - voc) + tL, ir = aR + (mR - voc) + tR;
    const float kv = (mask & 1) ? 0.0f : 1.0f, ki = (mask & 2) ? 0.0f : 1.0f, kb = (mask & 4) ? 0.0f : 1.0f;
    l = kb * lowL + kv * voc + ki * il;
    r = kb * lowR + kv * voc + ki * ir;
}
void applyStems (juce::AudioBuffer<float>& b, double sr, int mask)
{
    if (mask == 0 || b.getNumChannels() < 2) return;
    StemSplitter s; s.prepare (sr);
    float* L = b.getWritePointer (0); float* R = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i) s.process (L[i], R[i], mask);
}

// attaques : la crete monte nettement au-dessus de la moyenne recente ; 80 ms minimum entre deux coupes
std::vector<double> autoCutOnsets (const std::vector<float>& pk, double hop)
{
    std::vector<double> out;
    if (pk.empty() || hop <= 0) return out;
    float mx = 0; for (float v : pk) mx = std::max (mx, v);
    const float floorLvl = mx * 0.06f;
    const int win = juce::jmax (4, (int) (0.12 / hop)), gap = juce::jmax (1, (int) (0.08 / hop));
    int last = -gap;
    double avg = pk[0];
    for (int i = 1; i < (int) pk.size(); ++i)
    {
        const float v = pk[(size_t) i];
        if (v > floorLvl && v > avg * 1.9 + mx * 0.02 && v > pk[(size_t) i - 1] && i - last >= gap)
        {
            int a = i;                                             // recule jusqu'au pied de l'attaque
            while (a > 0 && pk[(size_t) a - 1] < pk[(size_t) a] && pk[(size_t) a - 1] > avg * 0.9) --a;
            out.push_back (a * hop);
            last = i;
        }
        avg += (v - avg) / win;
    }
    return out;
}

//==============================================================================
// sonie integree (BS.1770 : ponderation K, blocs de 400 ms, portes absolue -70 et relative -10)
namespace
{
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float process (float x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float) y;
        }
    };

    void kWeighting (double sr, Biquad& shelf, Biquad& hp)
    {
        {   // plateau aigu +4 dB vers 1,7 kHz
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
            const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
            shelf.b1 = 2.0 * (K * K - Vh) / a0;
            shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
            shelf.a1 = 2.0 * (K * K - 1.0) / a0;
            shelf.a2 = (1.0 - K / Q + K * K) / a0;
        }
        {   // passe-haut 38 Hz
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (juce::MathConstants<double>::pi * f0 / sr);
            const double a0 = 1.0 + K / Q + K * K;
            hp.b0 = 1.0 / a0; hp.b1 = -2.0 / a0; hp.b2 = 1.0 / a0;
            hp.a1 = 2.0 * (K * K - 1.0) / a0;
            hp.a2 = (1.0 - K / Q + K * K) / a0;
        }
    }
}

float measureLufs (const juce::AudioBuffer<float>& b, double sr)
{
    const int n = b.getNumSamples();
    if (n < (int) (sr * 0.4)) return -100.0f;
    std::vector<double> sq ((size_t) n, 0.0);
    for (int ch = 0; ch < juce::jmin (2, b.getNumChannels()); ++ch)
    {
        Biquad s, h; kWeighting (sr, s, h);
        const float* x = b.getReadPointer (ch);
        for (int i = 0; i < n; ++i) { const float y = h.process (s.process (x[i])); sq[(size_t) i] += (double) y * y; }
    }
    const int blk = (int) (sr * 0.4), hop = (int) (sr * 0.1);
    std::vector<double> z;
    std::vector<double> cum ((size_t) n + 1, 0.0);
    for (int i = 0; i < n; ++i) cum[(size_t) i + 1] = cum[(size_t) i] + sq[(size_t) i];
    for (int s0 = 0; s0 + blk <= n; s0 += hop) z.push_back ((cum[(size_t) (s0 + blk)] - cum[(size_t) s0]) / blk);
    auto lufsOf = [] (double ms) { return ms > 0 ? -0.691 + 10.0 * std::log10 (ms) : -100.0; };
    double sum = 0; int cnt = 0;
    for (double v : z) if (lufsOf (v) > -70.0) { sum += v; ++cnt; }
    if (cnt == 0) return -100.0f;
    const double rel = lufsOf (sum / cnt) - 10.0;
    sum = 0; cnt = 0;
    for (double v : z) if (lufsOf (v) > -70.0 && lufsOf (v) > rel) { sum += v; ++cnt; }
    return cnt > 0 ? (float) lufsOf (sum / cnt) : -100.0f;
}

// crete vraie approchee : suréchantillonnage x4 (interpolation Hermite)
float truePeakDb (const juce::AudioBuffer<float>& b)
{
    float pk = 0.0f;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
    {
        const float* x = b.getReadPointer (ch);
        const int n = b.getNumSamples();
        for (int i = 1; i + 2 < n; ++i)
        {
            const float v[4] = { x[i - 1], x[i], x[i + 1], x[i + 2] };
            for (int k = 0; k < 4; ++k) pk = std::max (pk, std::abs (Track::hermite (v, k * 0.25f)));
        }
    }
    return pk > 0 ? 20.0f * std::log10 (pk) : -100.0f;
}

//==============================================================================
namespace
{
    // decode un son en stereo a kSpokeRate ; silence de tete retire si demande
    bool decodeSound (const SpokeSlot& sl, juce::AudioFormatManager& fm, bool trim, juce::AudioBuffer<float>& out)
    {
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (sl.path)));
        if (r == nullptr || r->lengthInSamples <= 0 || r->sampleRate <= 0) return false;
        // chop : seulement le morceau choisi dans le fichier
        const juce::int64 from = sl.isChop() ? juce::jlimit<juce::int64> (0, r->lengthInSamples - 1, (juce::int64) (sl.startSec * r->sampleRate)) : 0;
        const juce::int64 to = sl.isChop() ? juce::jlimit<juce::int64> (from + 1, r->lengthInSamples, (juce::int64) (sl.endSec * r->sampleRate)) : r->lengthInSamples;
        const int maxIn = (int) std::min<juce::int64> (to - from, (juce::int64) (r->sampleRate * kTurnSec * kMaxTurns + 1));
        juce::AudioBuffer<float> in (2, maxIn);
        in.clear();
        r->read (&in, 0, maxIn, from, true, r->numChannels > 1);
        if (r->numChannels == 1) in.copyFrom (1, 0, in, 0, 0, maxIn);
        if (sl.stems != 0) applyStems (in, r->sampleRate, sl.stems);

        int start = 0;
        if (trim)
        {
            const float thr = std::pow (10.0f, -48.0f / 20.0f);
            while (start < maxIn && std::abs (in.getSample (0, start)) < thr && std::abs (in.getSample (1, start)) < thr) ++start;
            start = juce::jmax (0, start - (int) (r->sampleRate * 0.002));   // 2 ms d'avance : l'attaque reste entiere
            if (start >= maxIn) start = 0;
        }
        const int avail = maxIn - start;
        const double ratio = r->sampleRate / kSpokeRate;
        const int outN = juce::jmax (1, (int) std::floor (avail / ratio));
        out.setSize (2, outN);
        for (int ch = 0; ch < 2; ++ch)
        {
            if (std::abs (ratio - 1.0) < 1e-9) out.copyFrom (ch, 0, in, ch, start, outN);
            else
            {
                juce::LagrangeInterpolator li;
                li.process (ratio, in.getReadPointer (ch, start), out.getWritePointer (ch), outN, avail, 0);
            }
        }
        return true;
    }
}

void buildSpokes (const SpokeProject& p, juce::AudioFormatManager& fm, SpokeResult& res, const std::function<bool()>& shouldExit)
{
    const int turn = (int) std::lround (kTurnSec * kSpokeRate);
    const int lanes = juce::jmax (1, p.lanes), spokes = juce::jlimit (2, kMaxSpokes, p.spokes);
    const double spokeLen = (double) turn / spokes;
    const int offset = (int) std::lround (p.offsetDeg / 360.0 * turn);
    const int total = lanes * turn;

    res.audio.setSize (2, total);
    res.audio.clear();

    std::map<juce::String, juce::AudioBuffer<float>> cache;
    std::vector<int> finalLen ((size_t) (lanes * spokes), 0);
    juce::StringArray missing;
    for (const auto& s : p.slots)
    {
        if (shouldExit()) return;
        if (s.lane < 0 || s.lane >= lanes || s.spoke < 0 || s.spoke >= spokes) continue;
        const auto key = s.path + "|" + juce::String (s.startSec, 4) + "|" + juce::String (s.endSec, 4);
        auto it = cache.find (key);
        if (it == cache.end())
        {
            juce::AudioBuffer<float> b;
            if (! decodeSound (s, fm, p.trimSilence, b)) { missing.addIfNotAlreadyThere (juce::File (s.path).getFileName()); continue; }
            it = cache.emplace (key, std::move (b)).first;
        }
        // longueur reglee sur le disque : plus court = coupe (fondu de 3 ms), plus long ou STRETCH = etire (la hauteur suit)
        juce::AudioBuffer<float> shaped;
        const juce::AudioBuffer<float>* srcP = &it->second;
        {
            const int natural = it->second.getNumSamples();
            const int target = s.lengthSpokes > 0 ? juce::jmax (16, (int) std::lround (s.lengthSpokes * spokeLen)) : natural;
            if (target != natural)
            {
                shaped.setSize (2, target);
                if (s.stretch || target > natural)
                {
                    const double ratio = (double) natural / target;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        juce::LagrangeInterpolator li;
                        li.process (ratio, it->second.getReadPointer (ch), shaped.getWritePointer (ch), target, natural, 0);
                    }
                }
                else
                {
                    const int fade = juce::jmin (target, (int) (kSpokeRate * 0.003));
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        shaped.copyFrom (ch, 0, it->second, ch, 0, target);
                        shaped.applyGainRamp (ch, target - fade, fade, 1.0f, 0.0f);
                    }
                }
                srcP = &shaped;
            }
        }
        const auto& src = *srcP;
        finalLen[(size_t) (s.lane * spokes + s.spoke)] = src.getNumSamples();
        const float g = juce::Decibels::decibelsToGain (s.gainDb);
        const int laneStart = s.lane * turn;
        const int at = (int) std::lround (s.spoke * spokeLen) + offset;
        if (p.mode == 0)
        {
            // ABS : l'anneau est un cercle ; le son tourne avec lui (un tour au plus), court fondu en fin de tour
            const int len = juce::jmin (src.getNumSamples(), turn - 1);
            const int fade = juce::jmin (len, 88);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* x = src.getReadPointer (ch);
                float* y = res.audio.getWritePointer (ch, laneStart);
                for (int k = 0; k < len; ++k)
                {
                    float v = x[k] * g;
                    if (len < src.getNumSamples() && k >= len - fade) v *= (float) (len - k) / (float) fade;
                    y[(at + k) % turn] += v;
                }
            }
        }
        else
        {
            // REL : bande continue, un son peut deborder sur le tour suivant
            const int from = laneStart + at;
            const int len = juce::jmin (src.getNumSamples(), total - from);
            for (int ch = 0; ch < 2 && len > 0; ++ch)
                res.audio.addFrom (ch, from, src, ch, 0, len, g);
        }
    }

    // master : sonie visee puis plafond a -1 dBTP (limiteur avec anticipation, hors temps reel)
    res.report = {};
    const float target = SpokeProject::targetLufs (p.master);
    if (target < 0.0f)
    {
        const float before = measureLufs (res.audio, kSpokeRate);
        if (before > -70.0f)
        {
            res.audio.applyGain (juce::Decibels::decibelsToGain (target - before));
            const float ceil = juce::Decibels::decibelsToGain (-1.0f) / 1.02f;   // marge pour la crete inter-echantillons
            const int n = res.audio.getNumSamples(), look = (int) (kSpokeRate * 0.0015);
            std::vector<float> need ((size_t) n, 1.0f);
            for (int i = 0; i < n; ++i)
            {
                const float pk = std::max (std::abs (res.audio.getSample (0, i)), std::abs (res.audio.getSample (1, i)));
                if (pk > ceil) need[(size_t) i] = ceil / pk;
            }
            std::vector<float> gmin ((size_t) n, 1.0f);           // minimum glissant sur la fenetre d'anticipation
            for (int i = 0; i < n; ++i)
                if (need[(size_t) i] < 1.0f)
                    for (int k = juce::jmax (0, i - look); k <= i; ++k) gmin[(size_t) k] = std::min (gmin[(size_t) k], need[(size_t) i]);
            const float rel = 1.0f - std::exp (-1.0f / (0.05f * (float) kSpokeRate));
            float gcur = 1.0f;
            for (int i = 0; i < n; ++i)
            {
                gcur = gmin[(size_t) i] < gcur ? gmin[(size_t) i] : gcur + (gmin[(size_t) i] - gcur) * rel;
                for (int ch = 0; ch < 2; ++ch) res.audio.setSample (ch, i, res.audio.getSample (ch, i) * gcur);
            }
        }
    }
    res.lufs = measureLufs (res.audio, kSpokeRate);
    res.truePeakDb = truePeakDb (res.audio);
    if (target < 0.0f)
        res.report = "Master " + juce::String ((int) target) + " LUFS : result " + juce::String (res.lufs, 1)
                   + " LUFS, peak " + juce::String (res.truePeakDb, 1) + " dBTP";
    else
        res.report = "Master off : " + juce::String (res.lufs, 1) + " LUFS, peak " + juce::String (res.truePeakDb, 1) + " dBTP";
    if (missing.size() > 0) res.report << "  |  missing: " << missing.joinIntoString (", ");

    // piste pour la platine
    auto t = std::make_shared<Track>();
    t->sampleRate = kSpokeRate;
    t->numFrames = total;
    t->format = "SPOKES";
    t->artist = p.mode == 0 ? "ABS - scratch tool" : "REL - battle routine";
    t->title = p.mode == 0 ? juce::String (lanes) + (lanes > 1 ? " rings x " : " ring x ") + juce::String (spokes) + " spokes"
                           : juce::String (lanes) + (lanes > 1 ? " turns x " : " turn x ") + juce::String (spokes) + " spokes";
    t->path = {};
    t->spokeMode = p.mode == 0 ? 1 : 2;
    t->spokeLanes = lanes;
    t->spokeCount = spokes;
    t->spokeOffsetDeg = p.offsetDeg;
    t->turnFrames = (double) turn;
    t->spokeNames.assign ((size_t) (lanes * spokes), {});
    t->spokeSpan.assign ((size_t) (lanes * spokes), 0.0f);
    t->spokeColour.assign ((size_t) (lanes * spokes), 0);
    juce::StringArray uniq;
    for (const auto& s : p.slots)
    {
        if (s.lane >= lanes || s.spoke >= spokes) continue;
        const size_t k = (size_t) (s.lane * spokes + s.spoke);
        if (finalLen[k] <= 0) continue;
        t->spokeNames[k] = slotLabel (s);
        t->spokeSpan[k] = (float) (finalLen[k] / spokeLen);
        const auto id = s.path + "|" + juce::String (s.startSec, 4);
        uniq.addIfNotAlreadyThere (id);
        t->spokeColour[k] = displayColour (s.colour, uniq.indexOf (id));
    }
    t->pcm.resize ((size_t) total * 2);
    std::vector<float> mono ((size_t) total);
    for (int i = 0; i < total; ++i)
    {
        const float l = juce::jlimit (-1.0f, 1.0f, res.audio.getSample (0, i));
        const float r = juce::jlimit (-1.0f, 1.0f, res.audio.getSample (1, i));
        t->pcm[(size_t) (2 * i)] = (juce::int16) std::lrint (l * 32767.0f);
        t->pcm[(size_t) (2 * i + 1)] = (juce::int16) std::lrint (r * 32767.0f);
        mono[(size_t) i] = 0.5f * (l + r);
    }
    computeWaveform (*t, mono);
    t->initialCue = 0.0;
    res.track = t;
}

bool exportSpokesWav (const SpokeProject& p, const SpokeResult& r, const juce::File& wav, int repeats)
{
    if (r.audio.getNumSamples() == 0) return false;
    const int turn = (int) std::lround (kTurnSec * kSpokeRate);
    juce::AudioBuffer<float> out;
    if (p.mode == 0)
    {
        // skipless : chaque anneau rejoue son tour `repeats` fois, l'un apres l'autre
        const int lanes = r.audio.getNumSamples() / turn;
        out.setSize (2, lanes * turn * repeats);
        for (int l = 0; l < lanes; ++l)
            for (int k = 0; k < repeats; ++k)
                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, (l * repeats + k) * turn, r.audio, ch, l * turn, turn);
    }
    else out.makeCopyOf (r.audio);

    wav.deleteFile();
    juce::WavAudioFormat fmt;
    std::unique_ptr<juce::OutputStream> os (wav.createOutputStream().release());
    if (os == nullptr) return false;
    auto w = fmt.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (kSpokeRate).withNumChannels (2).withBitsPerSample (24));
    if (w == nullptr) return false;
    return w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
}
}

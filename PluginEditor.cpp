#include "PluginEditor.h"
#include "NineHandsTextField.h"
#include "WigaWindowSize.h"
#include "BinaryData.h"
#include "NativeWindow.h"
#include "ColourPicker.h"
#include "NineHandsMenu.h"
#if JucePlugin_Build_Standalone
 #include <juce_audio_devices/juce_audio_devices.h>
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif
#include <cmath>

// ---- niveaux des vu-metres (NINE HANDS | DSP) ---------------------------------------------------------------
// Lit le niveau crete accumule par le thread audio depuis la derniere image. REAPER envoie l'audio par paquets :
// une image sans paquet recu lisait 0 et faisait retomber le vu-metre, qui remontait a l'image suivante
// (scintillement). -1 = aucun bloc audio depuis la derniere lecture : on redonne la derniere valeur recue
// pendant ~5 images (~165 ms), puis 0 (transport arrete, piste muette).
#include <unordered_map>
#include <atomic>

// menus clic droit : design NINE HANDS | DSP (Octopus), police Poppins embarquee ; LookAndFeel par defaut tant qu'un editeur est ouvert
static NineHandsMenu::MenuLnf& spinMenuLnf()
{
    static NineHandsMenu::MenuLnf lnf;
    static bool init = false;
    if (! init)
    {
        init = true;
        lnf.f = { juce::Typeface::createSystemTypefaceFor (BinaryData::PoppinsRegular_ttf, (size_t) BinaryData::PoppinsRegular_ttfSize),
                  juce::Typeface::createSystemTypefaceFor (BinaryData::PoppinsMedium_ttf, (size_t) BinaryData::PoppinsMedium_ttfSize),
                  juce::Typeface::createSystemTypefaceFor (BinaryData::PoppinsBold_ttf, (size_t) BinaryData::PoppinsBold_ttfSize) };
    }
    return lnf;
}
static int spinEditorsOpen = 0;
static void spinMenuHeader (juce::PopupMenu& m, int ico, juce::Colour c, const juce::String& title, const juce::String& sub = {})
{
    NineHandsMenu::addHeader (m, spinMenuLnf().f, ico, c, title, sub);
}
static float nhTakeLevel (std::atomic<float>& a)
{
    struct Hold { float last = 0.0f; int idle = 0; };
    static auto* holds = new std::unordered_map<const void*, Hold>();      // thread de messages uniquement, jamais detruit
    auto& h = (*holds)[(const void*) &a];
    const float v = a.exchange (-1.0f);
    if (v >= 0.0f) { h.last = v; h.idle = 0; return v; }
    if (++h.idle < 5) return h.last;
    h.last = 0.0f;
    return 0.0f;
}
// --------------------------------------------------------------------------------------------------------------


using namespace spin;

namespace
{
    // toile de dessin (coordonnees logiques), mise a l'echelle de la fenetre par transformation
    constexpr int kW = 1600, kH = 900;
    constexpr int kRefW = 1600;                                    // 100 % = 1600 x 900 (taille par defaut demandee)
    const float kScales[3] = { 1.0f, 1.25f, 1.5f };                // 100 % (defaut, taille minimale), 125 %, 150 %
    constexpr float kDefaultScale = 1.0f;
    constexpr float kRanges[4] = { 0.04f, 0.08f, 0.16f, 0.50f };

    // themes de l'interface (choix du design)
    namespace col
    {
        juce::Colour bg, panel, panel2, line, text, dim, faint, deckA, deckB, play, cue, red, learn (0xffff3dbb);
        juce::Colour screen, knobTop, knobBottom, capTop, capBottom, padTop, padBottom, padText, vinylTop, vinylBottom;
        juce::Colour waveLow, waveMid, waveHigh;
        float radius = 8.0f, glow = 0.18f;
        juce::Colour strobe (0xffff2a2a);                       // lampe stroboscopique
        float glowScale = 1.0f;                                 // halo : 0 = aucun, 0,5 = faible, 1 = design, 1,6 = fort
        juce::Colour skinDeckA, skinDeckB;                      // couleurs du skin (avant personnalisation)
        constexpr juce::uint32 kDefaultStrobe = 0xffff2a2a;
        inline juce::Colour deck (int d) { return d == 0 ? deckA : deckB; }
        int current = -1;

        void applyUser();

        void apply (int t)
        {
            current = t;
            auto C = [] (juce::uint32 v) { return juce::Colour (v); };
            switch (t)
            {
                default:
                case 0:   // Midnight : graphite, platines cyan / orange
                    bg = C (0xff0e1013); panel = C (0xff171a1f); panel2 = C (0xff1e2229); line = C (0xff2a2f38);
                    text = C (0xffe8ebf0); dim = C (0xff8a919c); faint = C (0xff565d68);
                    deckA = C (0xff36c5f0); deckB = C (0xffff8a3d); play = C (0xff3ddc84); cue = C (0xffffc23d); red = C (0xffff4d5e);
                    screen = C (0xff0b0d10); knobTop = C (0xff3a404b); knobBottom = C (0xff15181d); capTop = C (0xff4a515d); capBottom = C (0xff1b1f25);
                    padTop = C (0xff262b33); padBottom = C (0xff1a1d22); padText = C (0xff000000); vinylTop = C (0xff23262c); vinylBottom = C (0xff07080a);
                    waveLow = C (0xff2e6bff); waveMid = C (0xff3ddc97); waveHigh = C (0xffe8f4ff); radius = 8; glow = 0.18f;
                    break;
                case 1:   // Neon Club : nuit violette, magenta / vert acide, halos
                    bg = C (0xff08050f); panel = C (0xff120b1f); panel2 = C (0xff1b112d); line = C (0xff36245a);
                    text = C (0xfff5edff); dim = C (0xffa58fcb); faint = C (0xff604c82);
                    deckA = C (0xffff2bd6); deckB = C (0xff3dff8f); play = C (0xff21e6ff); cue = C (0xffffd23f); red = C (0xffff3b5c);
                    screen = C (0xff05030a); knobTop = C (0xff3a2a57); knobBottom = C (0xff0f0819); capTop = C (0xff4a3870); capBottom = C (0xff160d26);
                    padTop = C (0xff221639); padBottom = C (0xff140c23); padText = C (0xff000000); vinylTop = C (0xff241838); vinylBottom = C (0xff050309);
                    waveLow = C (0xffff2bd6); waveMid = C (0xff8b5cff); waveHigh = C (0xff21e6ff); radius = 14; glow = 0.35f;
                    break;
                case 2:   // Amber Mono : noir mat, une seule couleur ambre, angles vifs (sobre, studio)
                    bg = C (0xff0d0d0d); panel = C (0xff171717); panel2 = C (0xff1f1f1f); line = C (0xff2f2f2f);
                    text = C (0xfff2e8d5); dim = C (0xff9d9484); faint = C (0xff5a554d);
                    deckA = C (0xffffb000); deckB = C (0xffe9dfc9); play = C (0xffb8dc6a); cue = C (0xffffb000); red = C (0xffff5a36);
                    screen = C (0xff080808); knobTop = C (0xff2e2e2e); knobBottom = C (0xff111111); capTop = C (0xff3a3a3a); capBottom = C (0xff141414);
                    padTop = C (0xff1e1e1e); padBottom = C (0xff181818); padText = C (0xff000000); vinylTop = C (0xff1e1d1b); vinylBottom = C (0xff060606);
                    waveLow = C (0xffff7a00); waveMid = C (0xffffb000); waveHigh = C (0xfffff1cc); radius = 2; glow = 0.12f;
                    break;
                case 3:   // Pro Red / Blue : esprit logiciel DJ classique, A rouge / B bleu, potards chromes
                    bg = C (0xff14161b); panel = C (0xff22262e); panel2 = C (0xff2c313b); line = C (0xff3c434f);
                    text = C (0xffffffff); dim = C (0xffa8b0bd); faint = C (0xff656d7a);
                    deckA = C (0xffe5383b); deckB = C (0xff2d8cff); play = C (0xff2ecc71); cue = C (0xfff5a623); red = C (0xffff4d4d);
                    screen = C (0xff0c0e12); knobTop = C (0xffe9ecf1); knobBottom = C (0xff6f7782); capTop = C (0xffdfe3e8); capBottom = C (0xff7d8591);
                    padTop = C (0xff353b46); padBottom = C (0xff262b33); padText = C (0xffffffff); vinylTop = C (0xff25282e); vinylBottom = C (0xff08090b);
                    waveLow = C (0xff1f5fff); waveMid = C (0xff7ec8ff); waveHigh = C (0xffffffff); radius = 4; glow = 0.22f;
                    break;
            }
            skinDeckA = deckA; skinDeckB = deckB;
            applyUser();
        }

        // couleurs personnalisees (MENU > Colours & glow), communes a toutes les fenetres
        inline void applyUser()
        {
            const juce::String pl ("Spindeck");
            deckA = juce::Colour (SpinSettings::colourAttr (pl, "deckAColour", skinDeckA.getARGB()));
            deckB = juce::Colour (SpinSettings::colourAttr (pl, "deckBColour", skinDeckB.getARGB()));
            strobe = juce::Colour (SpinSettings::colourAttr (pl, "strobeColour", kDefaultStrobe));
            glowScale = SpinSettings::glowAttr (pl, "glow", 1.0f);
        }
    }

    juce::Font fnt (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain));
    }

    // niveau crete -> position du VU (echelle en dB, -60 dB = eteint)
    float meterPos (float peak)
    {
        if (peak < 0.001f) return 0.0f;
        return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (peak) + 60.0f) / 60.0f);
    }

    float effBpm (const Track* t, float rate) { return t != nullptr && t->bpm > 0 ? t->bpm * rate : 0.0f; }
}

//==============================================================================
// composant vivant : ses demandes de dessin passent par le chien de garde de l'editeur
struct Live : public juce::Component
{
    void ask()
    {
        if (auto* e = findParentComponentOfClass<SpinEditor>()) e->askRepaint (*this);
        else repaint();
    }
    void painted()
    {
        if (auto* e = findParentComponentOfClass<SpinEditor>()) e->notePainted();
    }
};

//==============================================================================
class SpinLook : public juce::LookAndFeel_V4
{
public:
    SpinLook()
    {
        setColour (juce::PopupMenu::backgroundColourId, col::panel2);
        setColour (juce::PopupMenu::textColourId, col::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, col::deckA.withAlpha (0.35f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::TextEditor::backgroundColourId, col::bg);
        setColour (juce::TextEditor::textColourId, col::text);
        setColour (juce::TextEditor::outlineColourId, col::line);
        setColour (juce::TextEditor::focusedOutlineColourId, col::deckA);
        setColour (juce::CaretComponent::caretColourId, col::deckA);
        setColour (juce::ListBox::backgroundColourId, col::panel);
        setColour (juce::TableHeaderComponent::backgroundColourId, col::panel2);
        setColour (juce::TableHeaderComponent::textColourId, col::dim);
        setColour (juce::TableHeaderComponent::outlineColourId, col::line);
        setColour (juce::ScrollBar::thumbColourId, col::faint);
        setColour (juce::AlertWindow::backgroundColourId, col::panel2);
        setColour (juce::AlertWindow::textColourId, col::text);
        setColour (juce::TextButton::buttonColourId, col::panel2);
        setColour (juce::TextButton::textColourOffId, col::text);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        const auto accent = juce::Colour ((juce::uint32) (juce::int64) s.getProperties().getWithDefault ("accent", (juce::int64) col::deckA.getARGB()));
        const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);
        const bool learning = (bool) s.getProperties().getWithDefault ("learning", false);
        const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.0f);
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
        const auto c = b.getCentre();
        const float ang = a0 + pos * (a1 - a0);

        // piste + arc de valeur
        juce::Path track; track.addCentredArc (c.x, c.y, r - 2, r - 2, 0, a0, a1, true);
        g.setColour (col::line); g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float from = bipolar ? (a0 + a1) * 0.5f : a0;
        if (std::abs (ang - from) > 0.01f)
        {
            juce::Path arc; arc.addCentredArc (c.x, c.y, r - 2, r - 2, 0, juce::jmin (from, ang), juce::jmax (from, ang), true);
            g.setColour (learning ? col::learn : accent);
            g.strokePath (arc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else if (bipolar)                                           // au centre : petit point de repere
        {
            g.setColour (learning ? col::learn : accent);
            g.fillEllipse (c.x - 1.8f, c.y - (r - 2) - 1.8f, 3.6f, 3.6f);
        }
        if (learning)
        {
            g.setColour (col::learn.withAlpha (0.8f));
            g.drawEllipse (c.x - r, c.y - r, 2 * r, 2 * r, 1.5f);
        }

        // capuchon
        const float kr = r - 7.0f;
        juce::ColourGradient grad (col::knobTop, c.x - kr * 0.6f, c.y - kr * 0.7f, col::knobBottom, c.x + kr * 0.6f, c.y + kr * 0.8f, false);
        g.setGradientFill (grad);
        g.fillEllipse (c.x - kr, c.y - kr, 2 * kr, 2 * kr);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawEllipse (c.x - kr, c.y - kr, 2 * kr, 2 * kr, 1.0f);
        // repere
        const juce::Point<float> p1 (c.x + std::sin (ang) * kr * 0.35f, c.y - std::cos (ang) * kr * 0.35f);
        const juce::Point<float> p2 (c.x + std::sin (ang) * kr * 0.92f, c.y - std::cos (ang) * kr * 0.92f);
        g.setColour (col::knobTop.getBrightness() > 0.6f ? juce::Colour (0xff15171b) : col::text);
        g.drawLine ({ p1, p2 }, 2.2f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        const auto accent = juce::Colour ((juce::uint32) (juce::int64) s.getProperties().getWithDefault ("accent", (juce::int64) col::deckA.getARGB()));
        const bool centreMark = (bool) s.getProperties().getWithDefault ("centre", false);
        const bool learning = (bool) s.getProperties().getWithDefault ("learning", false);
        const auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);

        if (style == juce::Slider::LinearVertical)
        {
            const float cx = b.getCentreX();
            // graduations
            g.setColour (col::faint);
            for (int i = 0; i <= 10; ++i)
            {
                const float yy = b.getY() + b.getHeight() * i / 10.0f;
                const float len = (i == 5 && centreMark) ? 12.0f : 6.0f;
                g.fillRect (cx - 9 - len, yy - 0.5f, len, 1.0f);
                g.fillRect (cx + 9, yy - 0.5f, len, 1.0f);
            }
            g.setColour (juce::Colours::black);
            g.fillRoundedRectangle (cx - 3, b.getY() - 4, 6, b.getHeight() + 8, 3);
            g.setColour (learning ? col::learn : col::line);
            g.drawRoundedRectangle (cx - 3, b.getY() - 4, 6, b.getHeight() + 8, 3, 1);
            // capuchon
            const float yy = pos;
            auto cap = juce::Rectangle<float> (cx - 15, yy - 11, 30, 22);
            juce::ColourGradient grad (col::capTop, cap.getX(), cap.getY(), col::capBottom, cap.getX(), cap.getBottom(), false);
            g.setGradientFill (grad); g.fillRoundedRectangle (cap, 3);
            g.setColour (juce::Colours::black); g.drawRoundedRectangle (cap, 3, 1);
            g.setColour (accent); g.fillRect (cap.getX() + 3, yy - 1, cap.getWidth() - 6, 2.0f);
        }
        else
        {
            const float cy = b.getCentreY();
            g.setColour (col::faint);
            for (int i = 0; i <= 10; ++i)
            {
                const float xx = b.getX() + b.getWidth() * i / 10.0f;
                g.fillRect (xx - 0.5f, cy - 16, 1.0f, i == 5 ? 7.0f : 4.0f);
            }
            g.setColour (juce::Colours::black);
            g.fillRoundedRectangle (b.getX() - 4, cy - 3, b.getWidth() + 8, 6, 3);
            g.setColour (learning ? col::learn : col::line);
            g.drawRoundedRectangle (b.getX() - 4, cy - 3, b.getWidth() + 8, 6, 3, 1);
            auto cap = juce::Rectangle<float> (pos - 13, cy - 16, 26, 32);
            juce::ColourGradient grad (col::capTop, cap.getX(), cap.getY(), col::capBottom, cap.getX(), cap.getBottom(), false);
            g.setGradientFill (grad); g.fillRoundedRectangle (cap, 3);
            g.setColour (juce::Colours::black); g.drawRoundedRectangle (cap, 3, 1);
            g.setColour (col::text); g.fillRect (pos - 1, cap.getY() + 3, 2.0f, cap.getHeight() - 6);
        }
    }

    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (col::panel2);
        g.setColour (col::line); g.drawRect (0, 0, w, h);
    }

    juce::Font getPopupMenuFont() override { return fnt (15.0f); }
};

//==============================================================================
// potard / fader relie a un parametre, avec MIDI Learn au clic droit
static juce::PopupMenu spinControlMenu (SpinProcessor& p, int param);
static bool spinHandleLearn (int r, SpinProcessor& p);

class ParamSlider : public juce::Slider
{
public:
    ParamSlider (SpinProcessor& p, int idx, juce::Slider::SliderStyle st, juce::Colour accent, bool bipolar = false)
        : juce::Slider (st, juce::Slider::NoTextBox), proc (p), param (idx),
          att (p.apvts, kParamIds[idx], *this)
    {
        getProperties().set ("accent", (juce::int64) accent.getARGB());
        getProperties().set ("bipolar", bipolar);
        getProperties().set ("centre", bipolar);
        setPopupMenuEnabled (false);
        setScrollWheelEnabled (true);
        if (st == juce::Slider::RotaryHorizontalVerticalDrag)
            setRotaryParameters (juce::degreesToRadians (-140.0f), juce::degreesToRadians (140.0f), true);
        setDoubleClickReturnValue (true, (double) p.apvts.getParameterRange (kParamIds[idx]).convertFrom0to1 (p.apvts.getParameter (kParamIds[idx])->getDefaultValue()));
        setVelocityModeParameters (1.0, 1, 0.0, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) { juce::Slider::mouseDown (e); return; }
        auto m = spinControlMenu (proc, param);
        juce::Component::SafePointer<ParamSlider> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe] (int r)
        {
            if (safe != nullptr) spinHandleLearn (r, safe->proc);
        });
    }

    void tick()
    {
        const bool l = proc.learnTarget.load() == param;
        if (l != (bool) getProperties().getWithDefault ("learning", false)) { getProperties().set ("learning", l); repaint(); }
    }

    SpinProcessor& proc;
    const int param;
private:
    juce::AudioProcessorValueTreeState::SliderAttachment att;
};

//==============================================================================
// bouton de platine (CUE, PLAY, SYNC...) : appui / relachement, allume selon l'etat audio
class Pad : public Live
{
public:
    Pad (juce::String t, juce::Colour c) : text (std::move (t)), colour (c) { setRepaintsOnMouseActivity (false); }

    std::function<void()> onDown, onUp;
    std::function<bool()> isLit;
    std::function<void()> onRightClick;

    void setText (const juce::String& t) { if (t != text) { text = t; ask(); } }
    void setBig (bool b) { big = b; }
    void setCompact (bool c) { compact = c; ask(); }
    // bouton sans cadre : juste le texte, un fond leger au survol / allume (pour ne pas encadrer chaque action)
    void setFlat (bool f) { flat = f; ask(); }

    void tick()
    {
        const bool l = isLit ? isLit() : false;
        if (l != lit) { lit = l; ask(); }
    }

    void mouseEnter (const juce::MouseEvent&) override { if (flat) { hover = true; ask(); } }
    void mouseExit (const juce::MouseEvent&) override { if (flat) { hover = false; ask(); } }

    void paint (juce::Graphics& g) override
    {
        painted();
        auto b = getLocalBounds().toFloat().reduced (1.5f);
        const float rr = juce::jmin (col::radius, 10.0f);
        if (flat)
        {
            if (lit || down || hover)
            {
                g.setColour (lit ? colour.withAlpha (down ? 0.30f : 0.18f) : (down ? colour.withAlpha (0.20f) : juce::Colours::white.withAlpha (0.06f)));
                g.fillRoundedRectangle (b, 6.0f);
            }
            g.setColour (lit || hover || down ? colour.brighter (0.15f) : colour.withMultipliedAlpha (0.85f));
            g.setFont (fnt (compact ? (big ? 15.0f : 11.5f) : (big ? 22.0f : 15.0f), true));
            g.drawFittedText (text, getLocalBounds().reduced (4), juce::Justification::centred, 1);
            return;
        }
        if (lit)
        {
            const float gl = col::glow * col::glowScale;
            if (gl > 0.001f) { g.setColour (colour.withAlpha (juce::jmin (0.6f, gl))); g.fillRoundedRectangle (b.expanded (1.5f + gl * 8.0f), rr + 1 + gl * 8.0f); }
            juce::ColourGradient grad (colour.brighter (0.25f), b.getX(), b.getY(), colour.darker (0.25f), b.getX(), b.getBottom(), false);
            g.setGradientFill (grad); g.fillRoundedRectangle (b, rr);
            g.setColour (colour.getPerceivedBrightness() > 0.55f ? juce::Colours::black.withAlpha (0.85f) : juce::Colours::white);
        }
        else
        {
            juce::ColourGradient grad (col::padTop, b.getX(), b.getY(), col::padBottom, b.getX(), b.getBottom(), false);
            g.setGradientFill (grad); g.fillRoundedRectangle (b, rr);
            g.setColour (colour.withAlpha (down ? 0.9f : 0.55f)); g.drawRoundedRectangle (b, rr, 1.4f);
            g.setColour (colour);
        }
        if (down && ! lit) { g.setColour (colour.withAlpha (0.25f)); g.fillRoundedRectangle (b, rr); g.setColour (colour); }
        g.setFont (fnt (compact ? (big ? 15.0f : 11.5f) : (big ? 22.0f : 15.0f), true));
        g.drawFittedText (text, getLocalBounds().reduced (4), juce::Justification::centred, 1);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
        down = true; ask();
        if (onDown) onDown();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        down = false; ask();
        if (onUp) onUp();
    }

private:
    juce::String text;
    juce::Colour colour;
    bool lit = false, down = false, big = false, compact = false, flat = false, hover = false;
};

//==============================================================================
// forme d'onde defilante (10 s visibles, tete de lecture au centre), image construite par le timer
class WaveLane : public Live
{
public:
    WaveLane (SpinProcessor& p, int d) : proc (p), deck (d) {}

    void tick()
    {
        const auto t = proc.track (deck);
        const double pos = proc.view[deck].pos.load();
        const int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        if (t == lastTrack && std::abs (pos - lastPos) < 1.0 && img.getWidth() == w && img.getHeight() == h) return;
        lastTrack = t; lastPos = pos;

        // image logicielle : format de pixel connu sur toutes les plateformes (ecriture directe, rapide)
        if (img.getWidth() != w || img.getHeight() != h) img = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        const bool argb = bd.pixelFormat == juce::Image::ARGB;
        auto px = [&bd, argb] (int x, int y, int r, int g, int b)
        {
            if (argb) reinterpret_cast<juce::PixelARGB*> (bd.getPixelPointer (x, y))->setARGB (255, (juce::uint8) r, (juce::uint8) g, (juce::uint8) b);
            else      bd.setPixelColour (x, y, juce::Colour ((juce::uint8) r, (juce::uint8) g, (juce::uint8) b));
        };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) px (x, y, col::screen.getRed(), col::screen.getGreen(), col::screen.getBlue());

        if (t != nullptr && ! t->wPeak.empty())
        {
            const double fpp = 10.0 * t->sampleRate / w;               // images par pixel
            const int cols = (int) t->wPeak.size();
            const float half = h * 0.5f - 2.0f;
            for (int x = 0; x < w; ++x)
            {
                const double f0 = pos + (x - w * 0.5) * fpp;
                const double f1 = f0 + fpp;
                int c0 = (int) std::floor (f0 / kWaveHop), c1 = (int) std::floor (f1 / kWaveHop);
                if (c1 < 0 || c0 >= cols) continue;
                c0 = juce::jlimit (0, cols - 1, c0); c1 = juce::jlimit (c0, cols - 1, c1);
                int pk = 0, lo = 0, mi = 0, hi = 0;
                for (int c = c0; c <= c1; ++c)
                {
                    pk = std::max (pk, (int) t->wPeak[(size_t) c]);
                    lo = std::max (lo, (int) t->wLow[(size_t) c]);
                    mi = std::max (mi, (int) t->wMid[(size_t) c]);
                    hi = std::max (hi, (int) t->wHigh[(size_t) c]);
                }
                // couleur de la platine (comme les boutons LOAD A / B) ; les aigus eclaircissent, les basses foncent un peu
                const float s = (float) (lo + mi + hi) + 1.0f;
                const float bright = (hi * 1.0f + mi * 0.45f) / s;
                const auto dc = col::deck (deck);
                const float shade = 0.80f + 0.20f * bright, toWhite = 0.30f * bright;
                float r  = dc.getFloatRed()   * shade * (1.0f - toWhite) + toWhite;
                float gg = dc.getFloatGreen() * shade * (1.0f - toWhite) + toWhite;
                float b  = dc.getFloatBlue()  * shade * (1.0f - toWhite) + toWhite;
                const float played = x < w / 2 ? 0.45f : 1.0f;
                const int a = (int) (pk / 255.0f * half);
                const int mid = h / 2;
                for (int y = -a; y <= a; ++y)
                {
                    const float k = (1.0f - 0.45f * std::abs ((float) y) / (half + 1.0f)) * played * 255.0f;
                    px (x, mid + y, (int) (r * k), (int) (gg * k), (int) (b * k));
                }
            }
        }
        ask();
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        g.drawImageAt (img, 0, 0);
        const auto t = lastTrack;
        if (img.isNull()) g.fillAll (col::screen);
        const int w = getWidth(), h = getHeight();
        if (t != nullptr && t->bpm > 0)
        {
            // grille de temps (mesures plus marquees)
            const double fpp = 10.0 * t->sampleRate / w;
            const double bl = t->beatLength();
            const double left = lastPos - w * 0.5 * fpp;
            double k = std::ceil ((left - t->firstBeat) / bl);
            for (double f = t->firstBeat + k * bl; f < left + w * fpp; f += bl, k += 1.0)
            {
                const float x = (float) ((f - left) / fpp);
                const bool bar = ((long long) std::llround (k) % 4) == 0;
                g.setColour (juce::Colours::white.withAlpha (bar ? 0.35f : 0.12f));
                g.fillRect (x - (bar ? 1.0f : 0.5f), 0.0f, bar ? 2.0f : 1.0f, (float) h);
            }
            // cue
            const float cx = (float) ((proc.view[deck].cue.load() - left) / fpp);
            if (cx > -10 && cx < w + 10)
            {
                g.setColour (col::cue);
                g.fillRect (cx - 0.5f, 0.0f, 1.0f, (float) h);
                juce::Path tri; tri.addTriangle (cx - 6, 0, cx + 6, 0, cx, 8);
                g.fillPath (tri);
            }
        }
        // tete de lecture
        g.setColour (juce::Colours::white);
        g.fillRect (w * 0.5f - 1.0f, 0.0f, 2.0f, (float) h);
        g.setColour (col::deck (deck));
        g.fillRect (0, 0, 3, h);
        g.setColour (col::line);
        g.drawRect (getLocalBounds());
    }

    // souris : un clic place la lecture a l'endroit clique ; cliquer-glisser attrape la forme d'onde
    // et la fait defiler (vers la droite = retour en arriere), comme dans un logiciel DJ
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto t = proc.track (deck);
        if (t == nullptr || t->numFrames <= 0 || getWidth() <= 0) return;
        grabPos = proc.view[deck].pos.load();
        grabX = e.position.x;
        dragged = false;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto t = proc.track (deck);
        if (t == nullptr || t->numFrames <= 0 || grabX < -1e5f) return;
        if (! dragged && std::abs (e.position.x - grabX) < 3.0f) return;
        dragged = true;
        const double fpp = 10.0 * t->sampleRate / juce::jmax (1, getWidth());
        seekTo (*t, grabPos - (e.position.x - grabX) * fpp);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        const auto t = proc.track (deck);
        if (t != nullptr && t->numFrames > 0 && grabX > -1e5f && ! dragged)
        {
            const double fpp = 10.0 * t->sampleRate / juce::jmax (1, getWidth());
            seekTo (*t, grabPos + (e.position.x - getWidth() * 0.5) * fpp);
        }
        grabX = -1e6f;
    }

private:
    void seekTo (const Track& t, double frame)
    {
        proc.post (deck, cmdSeekNorm, juce::jlimit (0.0, 1.0, frame / (double) t.numFrames));
    }

    SpinProcessor& proc;
    const int deck;
    juce::Image img;
    TrackPtr lastTrack;
    double lastPos = -1;
    double grabPos = 0;
    float grabX = -1e6f;
    bool dragged = false;
};

//==============================================================================
// vue d'ensemble du morceau (clic = deplacement)
class Overview : public Live
{
public:
    Overview (SpinProcessor& p, int d) : proc (p), deck (d) {}

    void tick()
    {
        const auto t = proc.track (deck);
        if (t != track || img.getWidth() != getWidth() || img.getHeight() != getHeight())
        {
            track = t;
            rebuild();
            ask();
        }
        if (t == nullptr) return;
        const int x = posX();
        if (x != lastX) { lastX = x; ask(); }
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        g.fillAll (col::screen);
        if (img.isValid()) g.drawImageAt (img, 0, 0);
        if (track != nullptr)
        {
            const int x = posX();
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRect (0, 0, x, getHeight());
            const float cx = (float) (proc.view[deck].cue.load() / (double) track->numFrames * getWidth());
            g.setColour (col::cue); g.fillRect (cx - 0.5f, 0.0f, 1.0f, (float) getHeight());
            g.setColour (juce::Colours::white); g.fillRect (x - 1, 0, 2, getHeight());
        }
        g.setColour (col::line); g.drawRect (getLocalBounds());
    }

    void mouseDown (const juce::MouseEvent& e) override { seek (e); }
    void mouseDrag (const juce::MouseEvent& e) override { seek (e); }

private:
    void seek (const juce::MouseEvent& e)
    {
        if (track != nullptr) proc.post (deck, cmdSeekNorm, juce::jlimit (0.0, 1.0, (double) e.x / juce::jmax (1, getWidth())));
    }
    int posX() const
    {
        if (track == nullptr || track->numFrames <= 0) return 0;
        return (int) std::lround (proc.view[deck].pos.load() / (double) track->numFrames * getWidth());
    }
    void rebuild()
    {
        const int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0 || track == nullptr || track->wPeak.empty()) { img = {}; return; }
        img = juce::Image (juce::Image::ARGB, w, h, true);
        juce::Graphics g (img);
        const int cols = (int) track->wPeak.size();
        const auto c = col::deck (deck);
        for (int x = 0; x < w; ++x)
        {
            const int c0 = (int) ((long long) x * cols / w), c1 = juce::jmax (c0 + 1, (int) ((long long) (x + 1) * cols / w));
            int pk = 0, lo = 0;
            for (int k = c0; k < c1 && k < cols; ++k) { pk = std::max (pk, (int) track->wPeak[(size_t) k]); lo = std::max (lo, (int) track->wLow[(size_t) k]); }
            const float a = juce::jmax (1.0f, pk / 255.0f * (h * 0.5f - 1.0f));
            g.setColour (c.interpolatedWith (juce::Colours::white, 0.12f * (1.0f - lo / 255.0f)));
            g.fillRect ((float) x, h * 0.5f - a, 1.0f, 2.0f * a);
        }
    }

    SpinProcessor& proc;
    const int deck;
    TrackPtr track;
    juce::Image img;
    int lastX = -1;
};

#include "SpokesView.h"

void spinOpenDialEditor (juce::Component* from, int deck);
void spinPickColour (juce::Component* from, const juce::String& title, juce::Colour start, std::function<void (juce::uint32)> set);   // nuancier NINE HANDS   // editeur du disque (defini apres SpinContent)

//==============================================================================
// platine : plateau metal, vinyle realiste (sillons, plages, reflet en noeud papillon fixe sous la lumiere),
// etiquette qui tourne avec la lecture, bras de lecture qui avance du bord vers le centre au fil du morceau.
// Scratch a la souris sur le disque.
class Platter : public Live
{
public:
    Platter (SpinProcessor& p, int d) : proc (p), deck (d) {}

    void tick()
    {
        const auto t = proc.track (deck);
        const double sr = t != nullptr ? t->sampleRate : 44100.0;
        const double pos = proc.view[deck].pos.load();
        const float audioA = (float) std::fmod (pos / (sr * 1.8) * juce::MathConstants<double>::twoPi, juce::MathConstants<double>::twoPi);
        const bool pl = proc.view[deck].playing.load(), sc = proc.view[deck].scratching.load(), sm = proc.scratchMode.load();
        const auto nowMs = juce::Time::getMillisecondCounter();
        const float dt = lastTickMs == 0 ? 0.0f : juce::jlimit (0.0f, 0.1f, (float) (nowMs - lastTickMs) * 0.001f);
        lastTickMs = nowMs;

        // bras : du sillon d'entree (bord) au sillon de sortie (centre) selon la progression
        const bool hasTrack = t != nullptr && t->numFrames > 0;
        const float prog = hasTrack ? (float) juce::jlimit (0.0, 1.0, pos / (double) t->numFrames) : 0.0f;
        // morceau termine (tete en fin de piste, platine arretee) : le bras retourne sur son repose-bras
        const bool finished = hasTrack && ! pl && pos >= (double) t->numFrames - 1.0;
        float rho = hasTrack && ! finished ? 0.95f - (0.95f - 0.47f) * prog : -1.0f;
        if (hasTrack && t->spokeMode > 0 && ! finished) rho = laneRho (proc.view[deck].lane.load(), t->spokeLanes);   // SPOKES : pointe sur l'anneau / le tour joue
        if (drag == DragArm) rho = armDragRho;                                    // bras tenu a la main

        // le bras pivote en douceur vers sa cible (pose sur le disque ou retour au repos)
        const float target = armAngleFor (rho);
        if (armAngle < -100.0f) armAngle = target;
        // retour au repos : mouvement chronometre de kArmReturnSec, depart et arrivee en douceur
        if (rho < 0.0f)
        {
            if (returnT < 0.0f && std::abs (target - armAngle) > 0.004f) { returnT = 0.0f; returnFrom = armAngle; }
        }
        else returnT = -1.0f;
        if (returnT >= 0.0f)
        {
            returnT += dt;
            const float u = juce::jmin (1.0f, returnT / kArmReturnSec);
            armAngle = returnFrom + (target - returnFrom) * (u * u * (3.0f - 2.0f * u));
            if (u >= 1.0f) { armAngle = target; returnT = -1.0f; }
        }
        else
        {
            const float da = target - armAngle;                            // pose sur le disque / suivi de la lecture
            armAngle = (drag == DragArm || std::abs (da) < 0.004f) ? target : armAngle + da * 0.16f;
        }
        const bool armMoving = returnT >= 0.0f || std::abs (target - armAngle) > 0.004f;

        // fin de morceau : le son s'arrete mais le disque continue de tourner jusqu'a ce que le bras soit
        // revenu au repos, puis le moteur freine (~0,3 s). Purement visuel ; aucun saut de l'etiquette ensuite.
        if (pl && dt > 0)
        {
            float w = audioA - lastAudioA;
            if (w > juce::MathConstants<float>::pi)  w -= juce::MathConstants<float>::twoPi;
            if (w < -juce::MathConstants<float>::pi) w += juce::MathConstants<float>::twoPi;
            playVel += (w / dt - playVel) * 0.3f;                               // vitesse de rotation mesuree (rad/s)
        }
        lastAudioA = audioA;
        if (finished)
        {
            if (armMoving) spinVel = playVel > 0.5f ? playVel : juce::MathConstants<float>::twoPi * (100.0f / 3.0f) / 60.0f;
            else           spinVel *= std::exp (-dt / 0.12f);
            if (spinVel < 0.02f) spinVel = 0.0f;
        }
        else spinVel = 0.0f;
        spinOffset = std::fmod (spinOffset + spinVel * dt, juce::MathConstants<float>::twoPi);
        const float a = std::fmod (audioA + spinOffset, juce::MathConstants<float>::twoPi);

        if (vinyl.getWidth() != getWidth() * kOver || vinyl.getHeight() != getHeight() * kOver) { buildImages(); ask(); }
        else if (shownLabelVersion != proc.labelVersion.load() && labelR > 0) { buildLabel (labelR); ask(); }   // etiquette modifiee

        const int ln = t != nullptr && t->spokeMode > 0 ? proc.view[deck].lane.load() : -1;
        const bool laneChanged = ln != lastLane;
        lastLane = ln;
        if (laneChanged || sc != scratching || pl != playing || sm != scratchMode || std::abs (rho - armRho) > 0.0015f || armMoving
            || (spinVel == 0.0f) != (lastSpinVel == 0.0f))
        {
            angle = a; playing = pl; scratching = sc; scratchMode = sm; armRho = rho; lastSpinVel = spinVel;
            ask();
            return;
        }
        if (std::abs (a - angle) > 0.002f)
        {
            angle = a;
            if (auto* e = findParentComponentOfClass<SpinEditor>()) e->askRepaint (*this, discArea());    // le disque tourne : poussieres, rayures, etiquette
            else repaint (discArea());
        }
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        const auto accent = col::deck (deck);
        const float R = discR(), cx = centre().x, cy = centre().y;

        // plateau : bord metal sombre avec rangee de points stroboscopiques argentes qui tournent avec le disque
        {
            const float pr = R + 8.0f;                                             // bord argente un peu plus large : deux rangees de points
            g.setColour (juce::Colours::black.withAlpha (0.45f));                  // ombre portee du plateau
            g.fillEllipse (cx - pr + 3, cy - pr + 5, 2 * pr, 2 * pr);
            juce::ColourGradient rim (juce::Colour (0xffd3d8df), cx - pr, cy - pr, juce::Colour (0xff3a3e45), cx + pr, cy + pr, false);
            rim.addColour (0.45, juce::Colour (0xff80868f));
            g.setGradientFill (rim);
            g.fillEllipse (cx - pr, cy - pr, 2 * pr, 2 * pr);
            g.setColour (juce::Colour (0xff1c1f23).withAlpha (0.7f));             // fine gorge entre les deux rangees
            g.drawEllipse (cx - (R + 4.2f), cy - (R + 4.2f), 2 * (R + 4.2f), 2 * (R + 4.2f), 0.6f);
            g.setColour (juce::Colour (0xff8a9099).withAlpha (0.6f));
            g.drawEllipse (cx - pr + 0.5f, cy - pr + 0.5f, 2 * pr - 1, 2 * pr - 1, 0.8f);

            // reflet rouge intense de la lampe stroboscopique sur le bord argente (dans l'axe bouton -> centre)
            {
                const auto lamp0 = strobeLamp();
                juce::Graphics::ScopedSaveState ss (g);
                juce::Path ring;
                ring.addEllipse (cx - pr, cy - pr, 2 * pr, 2 * pr);
                ring.addEllipse (cx - R, cy - R, 2 * R, 2 * R);
                ring.setUsingNonZeroWinding (false);                               // anneau : seulement le metal
                g.reduceClipRegion (ring);
                const float rr = R * 0.22f;
                const float gk = juce::jlimit (0.0f, 1.0f, 0.35f + 0.65f * col::glowScale);   // le reflet reste visible meme sans halo
                juce::ColourGradient hot (col::strobe.brighter (0.08f).withAlpha (gk), lamp0.x, lamp0.y,
                                          col::strobe.darker (0.1f).withAlpha (0.0f), lamp0.x + rr, lamp0.y, true);
                hot.addColour (0.22, col::strobe.withAlpha (0.95f * gk));
                hot.addColour (0.55, col::strobe.darker (0.15f).withAlpha (0.50f * gk));
                g.setGradientFill (hot);
                g.fillEllipse (lamp0.x - rr, lamp0.y - rr, 2 * rr, 2 * rr);
                // eclat speculaire au centre du reflet
                juce::ColourGradient spec (col::strobe.interpolatedWith (juce::Colours::white, 0.9f), lamp0.x, lamp0.y,
                                           col::strobe.brighter (0.4f).withAlpha (0.0f), lamp0.x + R * 0.09f, lamp0.y, true);
                g.setGradientFill (spec);
                g.fillEllipse (lamp0.x - R * 0.09f, lamp0.y - R * 0.09f, R * 0.18f, R * 0.18f);
            }
            // glow qui deborde un peu autour du plateau
            {
                const auto lamp0 = strobeLamp();
                // deux couches : halo large et doux + halo serre et intense
                for (auto [gr, al] : { std::pair<float, float> { R * 0.18f, 0.22f }, { R * 0.10f, 0.50f } })
                {
                    juce::ColourGradient out (col::strobe.withAlpha (juce::jmin (1.0f, al * col::glowScale)), lamp0.x, lamp0.y,
                                              col::strobe.withAlpha (0.0f), lamp0.x + gr * (0.6f + 0.4f * juce::jmin (1.6f, col::glowScale)), lamp0.y, true);
                    g.setGradientFill (out);
                    g.fillEllipse (lamp0.x - gr, lamp0.y - gr, 2 * gr, 2 * gr);
                }
            }

            // deux rangees de points stroboscopiques, comme sur une platine Technics :
            // la rangee interieure tourne avec le disque ; la rangee exterieure, plus espacee, donne
            // l'impression de tourner a l'envers (effet stroboscopique), d'autant plus vite que le disque tourne.
            const auto lamp = strobeLamp();
            const float lampReach = R * 0.17f;
            auto row = [&] (float radius, int count, float rot, float size)
            {
                for (int i = 0; i < count; ++i)
                {
                    const float a = rot + i * juce::MathConstants<float>::twoPi / count;
                    const float x = cx + std::sin (a) * radius, y = cy - std::cos (a) * radius;
                    const float lit = 0.45f + 0.55f * juce::jmax (0.0f, -(std::sin (a) - std::cos (a)) * 0.7071f);   // cote lumiere plus clair
                    // la lampe stroboscopique rouge eclaire les points proches
                    const float dl = lamp.getDistanceFrom ({ x, y }) / lampReach;
                    const float red = std::exp (-dl * dl);
                    const auto base = juce::Colour (0xffeef1f5).withAlpha (0.40f + 0.55f * lit);
                    g.setColour (base.interpolatedWith (col::strobe.interpolatedWith (juce::Colours::white, 0.65f), red));   // points eclaires
                    const float sz = size * (1.0f + 0.5f * red);
                    g.fillRect (x - sz * 0.5f, y - sz * 0.5f, sz, sz);
                }
            };
            // (a 30 images/s la rangee interieure avance de ~1/3 d'intervalle par image : elle suit le disque ;
            //  la rangee exterieure recule lentement, sans repliement, quel que soit le pitch)
            row (R + 2.3f, 180, angle, 1.2f);
            row (R + 6.2f, 72, -angle * 0.12f, 1.7f);
        }

        // vinyle (image fixe : les sillons sont des cercles, le reflet ne tourne pas avec le disque)
        g.setOpacity (1.0f);
        if (vinyl.isValid())
            g.drawImageTransformed (vinyl, juce::AffineTransform::scale (1.0f / kOver));

        drawSurface (g);
        drawSpokes (g, R, cx, cy, accent);
        g.setOpacity (1.0f);                     // l'etiquette ne doit pas prendre l'alpha de la derniere couleur

        // etiquette qui tourne
        if (label.isValid())
        {
            const float lw = (float) label.getWidth();
            g.drawImageTransformed (label, juce::AffineTransform::translation (-lw * 0.5f, -lw * 0.5f)
                                              .rotated (angle).scaled (1.0f / kOver).translated (cx, cy));
        }
        // brillance fixe du papier glace (la lumiere ne tourne pas avec le disque)
        {
            const float lr = R * 0.40f;
            juce::ColourGradient gl (juce::Colours::white.withAlpha (0.14f), cx - lr * 0.6f, cy - lr * 0.7f, juce::Colours::transparentWhite, cx, cy, true);
            g.setGradientFill (gl);
            g.fillEllipse (cx - lr, cy - lr, 2 * lr, 2 * lr);
        }
        // axe chrome
        {
            const float sr = juce::jmax (3.0f, R * 0.035f);
            juce::ColourGradient spin (juce::Colours::white, cx - sr, cy - sr, juce::Colour (0xff50555e), cx + sr, cy + sr, false);
            g.setGradientFill (spin);
            g.fillEllipse (cx - sr, cy - sr, 2 * sr, 2 * sr);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawEllipse (cx - sr, cy - sr, 2 * sr, 2 * sr, 0.8f);
        }


        drawArm (g);

        drawPowerBlock (g);

        if (scratchMode)                                           // mode scratch : petite main en bas a droite de la platine, couleur de la platine
        {
            const float sz = juce::jmax (10.0f, R * 0.11f);
            drawScratchIcon (g, { getWidth() - sz * 0.9f - 6.0f, getHeight() - sz * 0.9f - 6.0f }, sz, accent);
        }
    }

    // souris : bras (le prendre et le poser ailleurs, comme sur une vraie platine), poignee de fin d'un son SPOKES
    // (allonger / raccourcir), sinon scratch sur le disque
    void mouseMove (const juce::MouseEvent& e) override
    {
        int l, k;
        if (onArm (e.position)) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); return; }
        if (handleAt (e.position, l, k))   // double fleche perpendiculaire a la ligne de fin du son (qui tourne avec le disque)
        {
            const float step = juce::MathConstants<float>::twoPi / spokeMap.spokes, off = juce::degreesToRadians ((float) spokeMap.offsetDeg);
            setMouseCursor (spokesview::resizeCursor (spokeRot() - (off + (k + spokeMap.spans[(size_t) (l * spokeMap.spokes + k)]) * step)));
            return;
        }
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        int l, k;
        if (e.mods.isPopupMenu())
        {
            if (e.position.getDistanceFrom (centre()) < discR() * 0.40f) { labelMenu(); return; }   // rond central : etiquette
            if (soundAt (e.position, l, k)) soundMenu (l, k);
            return;
        }
        if (onArm (e.position))
        {
            drag = DragArm;
            armDragRho = rhoAt (e.position);
            lastDropLane = proc.view[deck].lane.load();
            ask();
            return;
        }
        if (handleAt (e.position, l, k))
        {
            drag = DragLen; dragLane = l; dragSpoke = k;
            dragSpan = spokeMap.spans[(size_t) (l * spokeMap.spokes + k)];
            dragStretch = e.mods.isShiftDown();
            lastAngle = discAngleAt (e.position);
            ask();
            return;
        }
        drag = DragScratch;
        lastAngle = angleAt (e.position);
        proc.post (deck, cmdTouchDown);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag == DragArm)
        {
            armDragRho = rhoAt (e.position);
            const auto t = proc.track (deck);
            if (t != nullptr && t->spokeMode > 0)                    // la pointe change de sillon : anneau / tour sous la pointe
            {
                const int L = laneAtRho (armDragRho, t->spokeLanes);
                if (L != lastDropLane) { lastDropLane = L; proc.post (deck, cmdLaneDrop, L); }
            }
            return;
        }
        if (drag == DragLen)
        {
            const float a = discAngleAt (e.position);
            float d = a - lastAngle;
            if (d > juce::MathConstants<float>::pi)  d -= juce::MathConstants<float>::twoPi;
            if (d < -juce::MathConstants<float>::pi) d += juce::MathConstants<float>::twoPi;
            lastAngle = a;
            const float maxSpan = (float) spokeMap.spokes * (spokeMap.mode == 0 ? 1.0f : 2.0f);
            dragSpan = juce::jlimit (0.1f, maxSpan, dragSpan + d / (juce::MathConstants<float>::twoPi / spokeMap.spokes));
            dragStretch = e.mods.isShiftDown();
            {
                const float step = juce::MathConstants<float>::twoPi / spokeMap.spokes, off = juce::degreesToRadians ((float) spokeMap.offsetDeg);
                setMouseCursor (spokesview::resizeCursor (spokeRot() - (off + (dragSpoke + dragSpan) * step)));
            }
            if (auto* ed = findParentComponentOfClass<SpinEditor>()) ed->askRepaint (*this, discArea()); else repaint();
            return;
        }
        const float a = angleAt (e.position);
        float d = a - lastAngle;
        if (d > juce::MathConstants<float>::pi)  d -= juce::MathConstants<float>::twoPi;
        if (d < -juce::MathConstants<float>::pi) d += juce::MathConstants<float>::twoPi;
        lastAngle = a;
        proc.post (deck, cmdTicks, d / juce::MathConstants<float>::twoPi * 128.0);
    }
    // double-clic sur le disque : editeur SPOKES du vinyle (placer, deplacer, allonger, retirer les sons)
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (onArm (e.position) || e.position.getDistanceFrom (centre()) > discR()) return;
        proc.post (deck, cmdTouchUp);
        spinOpenDialEditor (this, deck);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        const auto mode = drag;
        drag = DragNone;
        if (mode == DragArm)
        {
            const auto t = proc.track (deck);
            if (t != nullptr && t->spokeMode == 0 && t->numFrames > 0)      // piste normale : la pointe se pose a cet endroit du morceau
                proc.post (deck, cmdSeekNorm, juce::jlimit (0.0f, 1.0f, (0.95f - armDragRho) / (0.95f - 0.47f)));
            ask();
            return;
        }
        if (mode == DragLen)
        {
            auto& p = proc.spokes[deck];
            if (p.find (dragLane, dragSpoke) != nullptr)
            {
                p.setLength (dragLane, dragSpoke, dragSpan, dragStretch);
                proc.buildSpokes (deck, true);
            }
            ask();
            return;
        }
        proc.post (deck, cmdTouchUp);
    }

private:
    static constexpr int kOver = 2;                       // images calculees en 2x : nettes jusqu'a la taille maximale

    // bloc en bas a gauche (comme une platine Technics) : bouton marche / arret et lampe stroboscopique rouge
    juce::Point<float> powerKnob() const
    {
        const float R = discR();
        return { centre().x - R * 0.90f, centre().y + R * 0.92f };
    }
    juce::Point<float> strobeLamp() const                   // la lentille, juste au bord du plateau, tournee vers lui
    {
        // dans l'axe bouton -> centre du vinyle, juste au bord du plateau
        const float R = discR();
        auto d = powerKnob() - centre();
        d /= juce::jmax (1.0f, d.getDistanceFromOrigin());
        return centre() + d * (R + 4.5f);                      // sur le bord argente du plateau
    }

    void drawPowerBlock (juce::Graphics& g)
    {
        const float R = discR();
        const auto k = powerKnob();
        const float kr = juce::jmax (9.0f, R * 0.115f);

        // ombre portee
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (k.x - kr + 2.5f, k.y - kr + 3.5f, 2 * kr, 2 * kr);
        // jupe chromee
        juce::ColourGradient skirt (juce::Colour (0xffe3e7ec), k.x - kr, k.y - kr, juce::Colour (0xff3b3f46), k.x + kr, k.y + kr, false);
        skirt.addColour (0.5, juce::Colour (0xff8d939c));
        g.setGradientFill (skirt);
        g.fillEllipse (k.x - kr, k.y - kr, 2 * kr, 2 * kr);
        // bord moletee
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        for (int i = 0; i < 48; ++i)
        {
            const float a = i * juce::MathConstants<float>::twoPi / 48;
            g.drawLine (k.x + std::sin (a) * kr * 0.86f, k.y - std::cos (a) * kr * 0.86f, k.x + std::sin (a) * kr, k.y - std::cos (a) * kr, 0.5f);
        }
        // dessus noir
        const float tr = kr * 0.80f;
        juce::ColourGradient top (juce::Colour (0xff34383f), k.x - tr * 0.6f, k.y - tr * 0.7f, juce::Colour (0xff0b0c0e), k.x + tr * 0.5f, k.y + tr * 0.8f, false);
        g.setGradientFill (top);
        g.fillEllipse (k.x - tr, k.y - tr, 2 * tr, 2 * tr);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawEllipse (k.x - tr, k.y - tr, 2 * tr, 2 * tr, 0.6f);
        // reperes et inscriptions blanches
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        for (int i = 0; i < 7; ++i)
        {
            const float a = juce::degreesToRadians (-120.0f + i * 40.0f);
            const float r0 = tr * 0.72f, r1 = tr * (i % 3 == 0 ? 0.92f : 0.84f);
            g.drawLine (k.x + std::sin (a) * r0, k.y - std::cos (a) * r0, k.x + std::sin (a) * r1, k.y - std::cos (a) * r1, 0.6f);
        }
        g.setFont (fnt (juce::jmax (5.0f, tr * 0.30f), true));
        g.drawText ("START", juce::Rectangle<float> (k.x - tr, k.y - tr * 0.18f, 2 * tr, tr * 0.36f), juce::Justification::centred);
        // fleche du bouton (tourne : ON quand la platine joue)
        const float pa = juce::degreesToRadians (playing || spinVel > 0.0f ? 40.0f : -40.0f);
        g.setColour (juce::Colours::white);
        g.drawLine (k.x + std::sin (pa) * tr * 0.35f, k.y - std::cos (pa) * tr * 0.35f, k.x + std::sin (pa) * tr * 0.62f, k.y - std::cos (pa) * tr * 0.62f, 1.4f);

    }

    // le disque a gauche, la place du bras a droite
    float discR() const { return juce::jmax (20.0f, juce::jmin (getHeight() * 0.5f - 9.0f, (getWidth() - 86.0f) * 0.5f - 7.0f)); }
    juce::Point<float> centre() const { return { discR() + 9.0f, getHeight() * 0.5f }; }
    juce::Point<float> pivot() const  { const float R = discR(); return { centre().x + R + 20.0f, centre().y - R * 0.52f }; }
    float armLen() const              { return discR() * 1.12f; }

    juce::Rectangle<int> discArea() const
    {
        const float r = discR() + 13.0f;
        return juce::Rectangle<float> (centre().x - r, centre().y - r, 2 * r, 2 * r).getSmallestIntegerContainer();
    }

    juce::Rectangle<int> labelArea() const
    {
        const float lr = discR() * 0.40f + 2.0f;
        return juce::Rectangle<float> (centre().x - lr, centre().y - lr, 2 * lr, 2 * lr).getSmallestIntegerContainer();
    }

    float angleAt (juce::Point<float> p) const
    {
        const auto c = centre();
        return std::atan2 (p.x - c.x, -(p.y - c.y));
    }

    // ---- prises a la souris : bras, poignees des sons SPOKES
    enum DragMode { DragNone, DragScratch, DragArm, DragLen };
    DragMode drag = DragNone;
    float armDragRho = 0.7f, dragSpan = 1.0f;
    int dragLane = 0, dragSpoke = 0, lastDropLane = -1;
    bool dragStretch = false;

    float rhoAt (juce::Point<float> p) const
    {
        const auto t = proc.track (deck);
        const bool spk = t != nullptr && t->spokeMode > 0;
        return juce::jlimit (spk ? kSpkIn + 0.005f : 0.47f, spk ? kSpkOut - 0.005f : 0.95f, p.getDistanceFrom (centre()) / discR());
    }
    static int laneAtRho (float rho, int lanes)
    {
        return juce::jlimit (0, juce::jmax (0, lanes - 1), (int) ((kSpkOut - rho) / ((kSpkOut - kSpkIn) / (float) juce::jmax (1, lanes))));
    }
    bool onArm (juce::Point<float> p) const
    {
        if (proc.track (deck) == nullptr) return false;
        const auto P = pivot(), S = stylus();
        const juce::Line<float> arm (P + (S - P) * 0.25f, S);
        juce::Point<float> near;
        const float tol = juce::jmax (8.0f, discR() * 0.035f);
        return arm.getDistanceFromPoint (p, near) < tol || fingerLiftLine().getDistanceFromPoint (p, near) < tol;
    }
    // angle dans le repere du disque (celui des rayons) sous la souris
    float discAngleAt (juce::Point<float> p) const
    {
        float th = spokeRot() - angleAt (p);
        th = std::fmod (th, juce::MathConstants<float>::twoPi);
        return th < 0 ? th + juce::MathConstants<float>::twoPi : th;
    }
    bool spokeLaneAt (juce::Point<float> p, int& lane) const
    {
        const auto t = proc.track (deck);
        if (t == nullptr || t->spokeMode == 0 || ! spokeMap.valid()) return false;
        const float rho = p.getDistanceFrom (centre()) / discR();
        if (rho > kSpkOut || rho < kSpkIn) return false;
        lane = laneAtRho (rho, spokeMap.lanes);
        return true;
    }
    static float wrapPi (float a)
    {
        a = std::fmod (a, juce::MathConstants<float>::twoPi);
        if (a > juce::MathConstants<float>::pi) a -= juce::MathConstants<float>::twoPi;
        if (a < -juce::MathConstants<float>::pi) a += juce::MathConstants<float>::twoPi;
        return a;
    }
    // poignee = fin d'un son de l'anneau sous la souris (a quelques pixels pres)
    bool handleAt (juce::Point<float> p, int& lane, int& spoke) const
    {
        if (! spokeLaneAt (p, lane)) return false;
        const float th = discAngleAt (p), r = p.getDistanceFrom (centre());
        const float step = juce::MathConstants<float>::twoPi / spokeMap.spokes, off = juce::degreesToRadians ((float) spokeMap.offsetDeg);
        for (int k = 0; k < spokeMap.spokes; ++k)
        {
            const size_t i = (size_t) (lane * spokeMap.spokes + k);
            if (spokeMap.names[i].isEmpty()) continue;
            if (std::abs (wrapPi (th - (off + (k + spokeMap.spans[i]) * step))) * r < juce::jmax (6.0f, discR() * 0.025f)) { spoke = k; return true; }
        }
        return false;
    }
    // son sous la souris (le dernier qui demarre avant cet angle et le couvre encore)
    bool soundAt (juce::Point<float> p, int& lane, int& spoke) const
    {
        if (! spokeLaneAt (p, lane)) return false;
        const float th = discAngleAt (p);
        const float step = juce::MathConstants<float>::twoPi / spokeMap.spokes, off = juce::degreesToRadians ((float) spokeMap.offsetDeg);
        for (int k = spokeMap.spokes - 1; k >= 0; --k)
        {
            const size_t i = (size_t) (lane * spokeMap.spokes + k);
            if (spokeMap.names[i].isEmpty()) continue;
            float d = std::fmod (th - (off + k * step), juce::MathConstants<float>::twoPi);
            if (d < 0) d += juce::MathConstants<float>::twoPi;
            if (d <= spokeMap.spans[i] * step) { spoke = k; return true; }
        }
        return false;
    }
    void soundMenu (int lane, int spoke)
    {
        auto& p = proc.spokes[deck];
        const auto* s = p.find (lane, spoke);
        if (s == nullptr) return;
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoPreset, col::deck (deck), spin::slotLabel (*s), (p.mode == 0 ? "Ring " : "Turn ") + juce::String (lane + 1) + "  |  spoke " + juce::String (spoke + 1));
        m.addItem (1, "Original Length", s->lengthSpokes > 0);
        m.addItem (2, "Stretch (Pitch Follows, Like A Faster / Slower Record)", s->lengthSpokes > 0, s->stretch);
        m.addItem (3, "Fit To 1 Spoke");
        m.addItem (4, "Fit To 2 Spokes");
        m.addSeparator();
        m.addItem (6, "Rename...");
        m.addItem (5, "Remove Sound");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, lane, spoke] (int r)
        {
            auto& pp = proc.spokes[deck];
            const auto* ss = pp.find (lane, spoke);
            if (ss == nullptr || r == 0) return;
            if (r == 1) pp.setLength (lane, spoke, 0.0f, false);
            else if (r == 2) pp.setLength (lane, spoke, ss->lengthSpokes, ! ss->stretch);
            else if (r == 3 || r == 4) pp.setLength (lane, spoke, (float) (r - 2), true);
            else if (r == 5) pp.clear (lane, spoke);
            else if (r == 6)
            {
                spinAskName ("Rename sound", spin::slotLabel (*ss), [this, lane, spoke] (const juce::String& t)
                {
                    for (auto& x : proc.spokes[deck].slots) if (x.lane == lane && x.spoke == spoke) x.label = t;
                    proc.buildSpokes (deck, true);
                });
                return;
            }
            proc.buildSpokes (deck, true);
        });
    }

    // pointe de lecture posee au rayon rho (fraction du rayon du disque), ou sur le repose-bras
    // angle du bras (autour du pivot) pour une pointe posee au rayon rho, ou au repos si rho < 0
    float armAngleFor (float rho) const
    {
        const auto S = stylusFor (rho), P = pivot();
        return std::atan2 (S.y - P.y, S.x - P.x);
    }

    juce::Point<float> stylus() const
    {
        const auto P = pivot();
        const float L = armLen();
        const float a = armAngle < -100.0f ? armAngleFor (armRho) : armAngle;
        return { P.x + std::cos (a) * L, P.y + std::sin (a) * L };
    }

    juce::Point<float> stylusFor (float rhoFrac) const
    {
        const auto P = pivot();
        const float L = armLen();
        if (rhoFrac < 0) return { P.x + 2.0f, P.y + L };                      // au repos, a droite du disque
        const auto C = centre();
        const float rho = rhoFrac * discR();
        const auto D = C - P;
        const float d = D.getDistanceFromOrigin();
        const float a = (L * L - rho * rho + d * d) / (2 * d);
        const float h = std::sqrt (juce::jmax (0.0f, L * L - a * a));
        const auto u = D / d;
        const juce::Point<float> perp (-u.y, u.x);
        const auto s1 = P + u * a + perp * h, s2 = P + u * a - perp * h;
        return s1.y > s2.y ? s1 : s2;
    }

    // ---- bras, socle et levier : images fournies (assets/arm*.png, lever*.png) -------------------------------
    // reperes dans arm.png : centre du cardan (pivot) et pointe de lecture
    static constexpr float kArmPivX = 232.0f, kArmPivY = 298.0f, kArmTipX = 8.0f, kArmTipY = 957.0f;
    static constexpr float kShadowPad = 24.0f;                // arm_shadow.png = arm.png avec 24 px de marge
    static constexpr float kLeverCapX = 27.0f, kLeverCapY = 28.0f;

    static const juce::Image& srcImage (int i)
    {
        static juce::Image im[5] = {
            juce::ImageCache::getFromMemory (BinaryData::arm_png,        BinaryData::arm_pngSize),
            juce::ImageCache::getFromMemory (BinaryData::arm_shadow_png, BinaryData::arm_shadow_pngSize),
            juce::ImageCache::getFromMemory (BinaryData::arm_base_png,   BinaryData::arm_base_pngSize),
            juce::ImageCache::getFromMemory (BinaryData::lever_png,      BinaryData::lever_pngSize),
            juce::ImageCache::getFromMemory (BinaryData::lever_up_png,   BinaryData::lever_up_pngSize) };
        return im[i];
    }
    static float armImgLen() { return std::hypot (kArmTipX - kArmPivX, kArmTipY - kArmPivY); }

    // copies reduites une fois pour la taille du disque (2x pour les ecrans haute densite) : jamais de grossissement
    void ensureArmImages (float k)
    {
        if (std::abs (k - cachedK) < 1.0e-5f && armC.isValid()) return;
        cachedK = k;
        auto shrink = [] (const juce::Image& src, float sc)
        {
            sc = juce::jmin (1.0f, sc);
            const int w = juce::jmax (1, juce::roundToInt (src.getWidth() * sc)), h = juce::jmax (1, juce::roundToInt (src.getHeight() * sc));
            return src.rescaled (w, h, juce::Graphics::highResamplingQuality);
        };
        cacheSc = juce::jmin (1.0f, 2.0f * k);
        armC = shrink (srcImage (0), cacheSc);
        shadowC = shrink (srcImage (1), cacheSc);
        const float bs = baseScale (k) * 2.0f, ls = leverScale (k) * 2.0f;
        baseSc = juce::jmin (1.0f, bs); leverSc = juce::jmin (1.0f, ls);
        baseC = shrink (srcImage (2), baseSc);
        leverC = shrink (srcImage (3), leverSc);
        leverUpC = shrink (srcImage (4), leverSc);
    }
    static float baseScale (float k)  { return 215.0f * k / 310.0f; }       // socle un peu plus large que le cardan
    static float leverScale (float k) { return 1.6f * k; }

    void drawArm (juce::Graphics& g)
    {
        const float R = discR();
        const auto P = pivot();
        const auto S = stylus();
        const float k = armLen() / armImgLen();
        ensureArmImages (k);
        const float imgAng = std::atan2 (kArmTipY - kArmPivY, kArmTipX - kArmPivX);
        const float a = std::atan2 (S.y - P.y, S.x - P.x);
        const juce::Point<float> light (R * 0.025f + 2.0f, R * 0.035f + 3.0f);   // lumiere en haut a gauche : ombres en bas a droite

        juce::Graphics::ScopedSaveState ss (g);
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);

        // repose-bras
        {
            const juce::Point<float> rest (P.x + 2.0f, P.y + armLen() - R * 0.10f);
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillEllipse (rest.x - R * 0.05f + light.x * 0.5f, rest.y - R * 0.05f + light.y * 0.5f, R * 0.10f, R * 0.10f);
            g.setColour (juce::Colour (0xff2a2d33));
            g.fillEllipse (rest.x - R * 0.05f, rest.y - R * 0.05f, R * 0.10f, R * 0.10f);
        }

        // socle : ombre douce puis image, centre sur le pivot
        const float bD = srcImage (2).getWidth() * baseScale (k);
        {
            g.setColour (juce::Colours::black.withAlpha (0.40f));
            g.fillEllipse (P.x - bD * 0.5f + light.x, P.y - bD * 0.5f + light.y, bD, bD);
            const float s = baseScale (k) / baseSc;
            g.setOpacity (1.0f);
            g.drawImageTransformed (baseC, juce::AffineTransform::translation (-baseC.getWidth() * 0.5f, -baseC.getHeight() * 0.5f)
                                               .scaled (s).translated (P));
        }

        // levier de pose du bras, a droite du socle (sa plaque rejoint le socle) : baisse quand le bras est sur le disque
        {
            const bool down = armRho >= 0.0f && returnT < 0.0f;
            const auto& lv = down ? leverC : leverUpC;
            const float s = leverScale (k) / leverSc;
            const juce::Point<float> capAt (P.x + bD * 0.5f + 2.0f * leverScale (k), P.y + bD * 0.12f);
            const auto t = juce::AffineTransform::translation (-kLeverCapX * leverSc, -kLeverCapY * leverSc).scaled (s).translated (capAt);
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.drawImageTransformed (lv, t.translated (light.x * 0.6f, light.y * 0.6f), true);
            g.setOpacity (1.0f);
            g.drawImageTransformed (lv, t);
        }

        // bras : ombre portee puis image, tournee autour du cardan
        {
            const float s = k / cacheSc;
            const auto rot = juce::AffineTransform::rotation (a - imgAng);
            const auto tA = juce::AffineTransform::translation (-kArmPivX * cacheSc, -kArmPivY * cacheSc).scaled (s).followedBy (rot).translated (P);
            const auto tS = juce::AffineTransform::translation (-(kArmPivX + kShadowPad) * cacheSc, -(kArmPivY + kShadowPad) * cacheSc)
                                .scaled (s).followedBy (rot).translated (P + light * 1.6f);
            g.setOpacity (0.85f);
            g.drawImageTransformed (shadowC, tS);
            drawFingerLift (g, juce::AffineTransform::translation (-kArmPivX, -kArmPivY).scaled (k).followedBy (rot).translated (P), light);
            g.setOpacity (1.0f);
            g.drawImageTransformed (armC, tA);
        }
    }

    // patte de levage (finger lift) : simple tige ronde gris clair qui sort de dessous la coquille, a l'arriere
    // (cote collier), perpendiculaire au bras, vers l'exterieur du disque, comme sur une vraie platine.
    // Reperes dans arm.png (pixels de l'image) ; axe de la coquille (-0.63, 0.78).
    static constexpr float kLiftX0 = 104.0f, kLiftY0 = 826.0f, kLiftDX = 0.776f, kLiftDY = 0.630f, kLiftLen = 64.0f;
    juce::Line<float> fingerLiftLine() const
    {
        const auto P = pivot(), S = stylus();
        const float k = armLen() / armImgLen();
        const float imgAng = std::atan2 (kArmTipY - kArmPivY, kArmTipX - kArmPivX);
        const auto t = juce::AffineTransform::translation (-kArmPivX, -kArmPivY).scaled (k)
                           .followedBy (juce::AffineTransform::rotation (std::atan2 (S.y - P.y, S.x - P.x) - imgAng)).translated (P);
        juce::Point<float> a (kLiftX0, kLiftY0), b (kLiftX0 + kLiftDX * kLiftLen, kLiftY0 + kLiftDY * kLiftLen);
        return { a.transformedBy (t), b.transformedBy (t) };
    }
    // dessinee AVANT l'image du bras : elle sort de dessous la coquille
    void drawFingerLift (juce::Graphics& g, const juce::AffineTransform& t, juce::Point<float> light)
    {
        const float ang = std::atan2 (kLiftDY, kLiftDX);
        const auto local = juce::AffineTransform::rotation (ang).translated (kLiftX0, kLiftY0).followedBy (t);
        const float w = 10.0f;
        juce::Path rod;
        rod.addRoundedRectangle (-14.0f, -w * 0.5f, kLiftLen + 14.0f, w, w * 0.5f);     // part de sous la coquille, bout arrondi

        // ombre portee vers le bas a droite (la tige est un peu au-dessus du disque)
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        g.fillPath (rod, local.translated (light.x * 0.9f, light.y * 0.9f));

        // tige ronde mate : clair du cote de la lumiere (haut gauche), sombre de l'autre
        const auto e0 = juce::Point<float> (kLiftLen * 0.5f, -w * 0.5f).transformedBy (local);
        const auto e1 = juce::Point<float> (kLiftLen * 0.5f,  w * 0.5f).transformedBy (local);
        const bool litTop = (e0.x + e0.y) < (e1.x + e1.y);                                 // bord le plus en haut a gauche
        juce::ColourGradient metal (juce::Colour (0xffd4d8dd), litTop ? e0.x : e1.x, litTop ? e0.y : e1.y,
                                    juce::Colour (0xff5d626a), litTop ? e1.x : e0.x, litTop ? e1.y : e0.y, false);
        metal.addColour (0.35, juce::Colour (0xffb9bec5));
        metal.addColour (0.75, juce::Colour (0xff8a9098));
        g.setGradientFill (metal);
        g.fillPath (rod, local);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.strokePath (rod, juce::PathStrokeType (0.5f), local);
    }

    // texture de grain chrome : stries fines et irregulieres (le metal poli/brosse), tuilable, calculee une fois
    static const juce::Image& grainTexture()
    {
        static juce::Image tex = []
        {
            const int N = 128;
            juce::Image im (juce::Image::ARGB, N, N, true, juce::SoftwareImageType());
            juce::Random rnd (777);
            std::vector<float> row ((size_t) N), phase ((size_t) N);
            for (int y = 0; y < N; ++y) { row[(size_t) y] = rnd.nextFloat() * 2 - 1; phase[(size_t) y] = rnd.nextFloat() * 6.2832f; }
            for (int y = 0; y < N; ++y)
                for (int x = 0; x < N; ++x)
                {
                    // stries le long de x (bruit par ligne, tres etire) + pointilles tres fins
                    const float along = std::sin (x * 6.2832f / N * 3 + phase[(size_t) y]) * 0.35f;
                    const float v = row[(size_t) y] * 0.65f + along * row[(size_t) ((y + 37) % N)] + (rnd.nextFloat() * 2 - 1) * 0.35f;
                    const float a = juce::jlimit (0.0f, 1.0f, std::abs (v)) * 0.30f;
                    im.setPixelAt (x, y, (v > 0 ? juce::Colours::white : juce::Colours::black).withAlpha (a));
                }
            return im;
        }();
        return tex;
    }

    // applique le grain a une forme, stries orientees selon dir (axe du tube)
    static void grain (juce::Graphics& g, const juce::Path& shape, float strength, juce::Point<float> origin, float dirAngle = 0.785f)
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (shape);
        g.setFillType (juce::FillType (grainTexture(), juce::AffineTransform::scale (0.35f, 0.35f).rotated (dirAngle).translated (origin)));
        g.setOpacity (strength);
        g.fillPath (shape);
    }

    // tige chrome de a a b : degrade en travers (bandes claires/sombres comme un vrai cylindre poli), grain dans l'axe
    static void chromeRod (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, float width, bool roundCaps = true)
    {
        auto d = b - a;
        const float len = d.getDistanceFromOrigin();
        if (len < 0.5f) return;
        d /= len;
        juce::Point<float> n (-d.y, d.x);
        if (n.x + n.y > 0) n = -n;                                // n regarde vers la lumiere (haut gauche)
        juce::Path rod;
        rod.startNewSubPath (a); rod.lineTo (b);
        juce::Path body;
        juce::PathStrokeType (width, juce::PathStrokeType::curved, roundCaps ? juce::PathStrokeType::rounded : juce::PathStrokeType::butt)
            .createStrokedPath (body, rod);

        const auto hi = a + n * (width * 0.5f), lo = a - n * (width * 0.5f);
        juce::ColourGradient cg (juce::Colour (0xff2c2f35), hi.x, hi.y, juce::Colour (0xff1d1f23), lo.x, lo.y, false);
        cg.addColour (0.10, juce::Colour (0xff9aa1ab));
        cg.addColour (0.22, juce::Colour (0xfff7f9fc));          // reflet principal
        cg.addColour (0.34, juce::Colour (0xffb7bec8));
        cg.addColour (0.52, juce::Colour (0xff5b616b));          // bande sombre (reflet du sol)
        cg.addColour (0.70, juce::Colour (0xffaab1bb));          // contre-reflet
        cg.addColour (0.86, juce::Colour (0xff6c727c));
        g.setGradientFill (cg);
        g.fillPath (body);
        grain (g, body, 0.9f, a, std::atan2 (d.y, d.x));
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.strokePath (body, juce::PathStrokeType (0.6f));
    }

    // ------------------------------------------------------------ icone du mode scratch (6 propositions)
    static void glow (juce::Graphics& g, juce::Point<float> c, float r, juce::Colour cc)
    {
        if (col::glowScale < 0.01f) return;
        r *= 0.6f + 0.4f * juce::jmin (1.6f, col::glowScale);
        juce::ColourGradient gl (cc.withAlpha (0.45f), c.x, c.y, cc.withAlpha (0.0f), c.x + r, c.y, true);
        g.setGradientFill (gl);
        g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r);
    }

    // silhouette de main ouverte (une seule forme fermee), boite 24 x 24 centree sur c, hauteur s
    static juce::Path handPath (juce::Point<float> c, float s)
    {
        juce::Path p;
        p.startNewSubPath (7.2f, 23.0f);
        p.lineTo (6.0f, 17.5f);
        p.quadraticTo (5.2f, 15.8f, 4.0f, 14.2f);              // pouce
        p.lineTo (2.0f, 11.6f);
        p.quadraticTo (1.4f, 10.4f, 2.6f, 10.1f);
        p.quadraticTo (3.6f, 9.9f, 4.4f, 11.0f);
        p.lineTo (6.4f, 13.4f);
        p.lineTo (6.4f, 5.0f);                                 // index
        p.quadraticTo (7.5f, 3.0f, 8.6f, 5.0f);
        p.lineTo (8.7f, 11.2f);
        p.lineTo (9.1f, 11.2f);
        p.lineTo (9.2f, 3.2f);                                 // majeur
        p.quadraticTo (10.35f, 1.2f, 11.5f, 3.2f);
        p.lineTo (11.6f, 11.0f);
        p.lineTo (12.0f, 11.0f);
        p.lineTo (12.1f, 4.0f);                                // annulaire
        p.quadraticTo (13.2f, 2.1f, 14.3f, 4.0f);
        p.lineTo (14.4f, 11.6f);
        p.lineTo (14.8f, 11.6f);
        p.lineTo (14.9f, 6.6f);                                // auriculaire
        p.quadraticTo (15.9f, 4.9f, 16.9f, 6.6f);
        p.lineTo (16.9f, 15.0f);
        p.quadraticTo (16.8f, 18.5f, 15.4f, 20.5f);
        p.lineTo (15.2f, 23.0f);
        p.closeSubPath();
        const float k = s / 22.0f;
        p.applyTransform (juce::AffineTransform::translation (-9.5f, -12.0f).scaled (k).translated (c));
        return p;
    }

    // icone du mode scratch : main pleine a la couleur de la platine, avec halo
    static void drawScratchIcon (juce::Graphics& g, juce::Point<float> c, float s, juce::Colour acc)
    {
        glow (g, c, s * 0.95f, acc);
        const auto h = handPath (c, s);
        g.setColour (acc);
        g.fillPath (h);
        g.setColour (acc.brighter (0.6f).withAlpha (0.8f));
        g.strokePath (h, juce::PathStrokeType (0.7f));
    }

    // ------------------------------------------------------------ surface du disque qui tourne
    // Les sillons etant des cercles, un disque parfait ne montrerait pas qu'il tourne : comme sur un vrai vinyle,
    // ce sont les poussieres, les micro-rayures et les marques de pressage qui trahissent la rotation.
    // Les poussieres scintillent en passant dans le reflet de la lampe.
    struct Speck { float rho, phi, size, alpha; };
    struct Mark  { float rho, phi, span, alpha, width; };
    std::vector<Speck> specks;
    std::vector<Mark> marks;

    void buildSurface()
    {
        specks.clear(); marks.clear();
        juce::Random rnd (4242 + deck * 31);
        for (int i = 0; i < 45; ++i)
            specks.push_back ({ 0.38f + 0.59f * std::sqrt (rnd.nextFloat()), rnd.nextFloat() * juce::MathConstants<float>::twoPi,
                                0.35f + rnd.nextFloat() * (rnd.nextFloat() < 0.1f ? 0.9f : 0.4f), 0.05f + rnd.nextFloat() * 0.12f });
        // micro-rayures dans le sens des sillons
        for (int i = 0; i < 7; ++i)
            marks.push_back ({ 0.42f + 0.52f * rnd.nextFloat(), rnd.nextFloat() * juce::MathConstants<float>::twoPi,
                               0.08f + rnd.nextFloat() * 0.35f, 0.07f + rnd.nextFloat() * 0.08f, 0.5f });
        // marques de pressage : bandes de sillons un peu plus claires sur un secteur
        for (int i = 0; i < 3; ++i)
        {
            const float r0 = 0.45f + 0.45f * rnd.nextFloat(), p0 = rnd.nextFloat() * juce::MathConstants<float>::twoPi, sp = 0.6f + rnd.nextFloat() * 0.9f;
            for (int k = 0; k < 6; ++k)
                marks.push_back ({ r0 + k * 0.006f, p0 + k * 0.03f, sp, 0.022f, 1.2f });
        }
    }

    // SPOKES : la forme d'onde de chaque anneau (ABS) ou de chaque tour (REL, du bord vers le centre comme un vrai sillon)
    // est dessinee sur le vinyle et tourne avec lui ; ce qui passe sous la pointe de lecture est ce qu'on entend.
    static constexpr float kSpkOut = 0.88f, kSpkIn = 0.43f;
    static float laneRho (int lane, int lanes) { return kSpkOut - (lane + 0.5f) * (kSpkOut - kSpkIn) / (float) juce::jmax (1, lanes); }
    float spokeRot() const { return angle + angleAt (stylus()); }        // rotation du dessin : position actuelle sous la pointe

    void drawSpokes (juce::Graphics& g, float R, float cx, float cy, juce::Colour accent)
    {
        const auto t = proc.track (deck);
        if (t == nullptr || t->spokeMode == 0) return;
        if (spokeMapId != t->id || std::abs (spokeDialR - R) > 0.5f || std::abs (spokeDialX - cx) > 0.5f)
        {
            spokeMap = spokesview::Map::fromTrack (*t); spokeMapId = t->id; spokeDialR = R; spokeDialX = cx;
            spokeDial.build (spokeMap, { cx, cy }, R * kSpkOut, R * kSpkIn, -1.0f, false);
        }
        const int lane = proc.view[deck].lane.load();
        const float rot = spokeRot();
        spokeDial.paint (g, rot, lane, spokeMap);
        spokesview::drawSpokesAndNames (g, { cx, cy }, R * kSpkOut, R * kSpkIn, rot, -1.0f, spokeMap, lane, false, true, 0.9f);

        // poignees de fin de son (anneau / tour joue) : on les tire pour allonger ou raccourcir le son
        const float step = juce::MathConstants<float>::twoPi / spokeMap.spokes, off = juce::degreesToRadians ((float) spokeMap.offsetDeg);
        const float bw = R * (kSpkOut - kSpkIn) / spokeMap.lanes;
        auto bandOf = [&] (int L) { const float r1 = R * kSpkOut - L * bw; return std::pair<float, float> (r1 - bw, r1); };
        for (int k = 0; k < spokeMap.spokes; ++k)
        {
            const size_t i = (size_t) (lane * spokeMap.spokes + k);
            if (i >= spokeMap.names.size() || spokeMap.names[i].isEmpty()) continue;
            if (drag == DragLen && dragLane == lane && dragSpoke == k) continue;
            const float a = rot - (off + (k + spokeMap.spans[i]) * step);
            auto [r0, r1] = bandOf (lane);
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.drawLine (cx + std::sin (a) * (r0 + 1), cy - std::cos (a) * (r0 + 1), cx + std::sin (a) * (r1 - 1), cy - std::cos (a) * (r1 - 1), 2.2f);
        }
        // reglage en cours : contour du son a sa nouvelle longueur
        if (drag == DragLen)
        {
            auto [r0, r1] = bandOf (dragLane);
            const float a0 = rot - (off + dragSpoke * step), a1 = rot - (off + (dragSpoke + dragSpan) * step);
            juce::Path p;
            p.addPieSegment (cx - r1, cy - r1, 2 * r1, 2 * r1, juce::jmin (a0, a1), juce::jmax (a0, a1), r0 / r1);
            g.setColour (accent.withAlpha (0.25f)); g.fillPath (p);
            g.setColour (accent); g.strokePath (p, juce::PathStrokeType (2.0f));
            g.drawLine (cx + std::sin (a1) * r0, cy - std::cos (a1) * r0, cx + std::sin (a1) * r1, cy - std::cos (a1) * r1, 3.0f);
            const juce::String txt = juce::String (dragSpan, 2) + " spokes  " + juce::String (dragSpan * spin::kTurnSec / spokeMap.spokes, 3) + " s"
                                   + (dragStretch ? "  STRETCH" : "");
            g.setFont (fnt (juce::jmax (11.0f, R * 0.05f), true));
            juce::Rectangle<float> box (R * 0.9f, R * 0.09f);
            box.setCentre (cx, cy - R * 0.52f);
            g.setColour (juce::Colours::black.withAlpha (0.75f)); g.fillRoundedRectangle (box, 4.0f);
            g.setColour (accent); g.drawText (txt, box, juce::Justification::centred);
        }

        // anneau / tour en cours, sous l'etiquette
        const juce::String txt = (t->spokeMode == 1 ? "RING " : "TURN ") + juce::String (lane + 1) + " / " + juce::String (t->spokeLanes);
        g.setFont (fnt (juce::jmax (11.0f, R * 0.055f), true));
        juce::Rectangle<float> box (R * 0.5f, R * 0.09f);
        box.setCentre (cx, cy + R * 0.52f);
        g.setColour (juce::Colours::black.withAlpha (0.65f));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (accent);
        g.drawText (txt, box, juce::Justification::centred);
    }

    void drawSurface (juce::Graphics& g)
    {
        if (specks.empty()) buildSurface();
        const float R = discR() - 1.0f;
        const auto c = centre();
        const float lightA = juce::degreesToRadians (-135.0f);
        auto sheenAt = [lightA] (float x, float y)
        {
            float th = std::atan2 (y, x) - lightA;
            th = std::fmod (std::abs (th), juce::MathConstants<float>::pi);
            th = juce::jmin (th, juce::MathConstants<float>::pi - th);
            return std::exp (-(th * th) / (0.17f * 0.17f));
        };

        for (const auto& m : marks)
        {
            juce::Path arc;
            const float r = m.rho * R;
            arc.addCentredArc (c.x, c.y, r, r, 0.0f, m.phi + angle, m.phi + angle + m.span, true);
            g.setColour (juce::Colours::white.withAlpha (m.alpha));
            g.strokePath (arc, juce::PathStrokeType (m.width));
        }
        for (const auto& sp : specks)
        {
            const float a = sp.phi + angle;
            const float x = std::sin (a) * sp.rho * R, y = -std::cos (a) * sp.rho * R;
            const float glint = sheenAt (x, y);
            g.setColour (juce::Colours::white.withAlpha (juce::jlimit (0.0f, 1.0f, sp.alpha + 0.45f * glint)));
            const float s = sp.size * (1.0f + 0.6f * glint);
            g.fillEllipse (c.x + x - s * 0.5f, c.y + y - s * 0.5f, s, s);
        }
    }

    // ------------------------------------------------------------ images (construites par le timer, jamais dans paint)
    static float hash (int n)
    {
        n = (n << 13) ^ n;
        return 1.0f - (float) ((n * (n * n * 15731 + 789221) + 1376312589) & 0x7fffffff) / 1073741824.0f * 0.5f;
    }

    void buildImages()
    {
        const int W = getWidth() * kOver, H = getHeight() * kOver;
        if (W <= 0 || H <= 0) return;
        const float R = (discR() - 1.0f) * kOver;              // vinyle un peu plus petit que le plateau
        const float cx = centre().x * kOver, cy = centre().y * kOver;
        const float lightA = juce::degreesToRadians (-135.0f);  // lumiere en haut a gauche

        vinyl = juce::Image (juce::Image::ARGB, W, H, true, juce::SoftwareImageType());
        {
            juce::Image::BitmapData bd (vinyl, juce::Image::BitmapData::readWrite);
            const int x0 = juce::jmax (0, (int) (cx - R - 2)), x1 = juce::jmin (W, (int) (cx + R + 2));
            const int y0 = juce::jmax (0, (int) (cy - R - 2)), y1 = juce::jmin (H, (int) (cy + R + 2));
            const float gaps[5] = { 0.895f, 0.805f, 0.715f, 0.625f, 0.535f };   // plages entre les morceaux
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                {
                    const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
                    const float dist = std::sqrt (dx * dx + dy * dy);
                    const float rho = dist / R;
                    if (rho > 1.0f + 1.0f / R) continue;
                    const float cover = juce::jlimit (0.0f, 1.0f, (R - dist) + 0.5f);

                    // reflet en noeud papillon (deux secteurs opposes, axe vers la lumiere)
                    float th = std::atan2 (dy, dx) - lightA;
                    th = std::fmod (std::abs (th), juce::MathConstants<float>::pi);
                    th = juce::jmin (th, juce::MathConstants<float>::pi - th);
                    const float ambient = 0.035f * (1.0f - (dx + dy) / (2.8f * R));

                    float lum = 0.050f + ambient;
                    float r = 1.0f, gr = 1.0f, b = 1.0f;
                    const bool grooved = rho > 0.43f && rho < 0.972f;
                    bool smooth = ! grooved;
                    for (float gp : gaps) if (std::abs (rho - gp) < 0.0042f) smooth = true;

                    if (rho >= 0.985f)                              // bord arrondi du disque
                    {
                        const float e = (rho - 0.985f) / 0.015f;
                        lum += 0.10f * (1.0f - e) * (0.5f + 0.5f * std::cos (th * 2.0f));
                    }
                    else if (smooth)                                // surfaces lisses : reflet net et brillant
                    {
                        lum += 0.42f * std::exp (-(th * th) / (0.05f * 0.05f)) * (0.4f + 0.6f * rho);
                        lum += 0.055f;                              // fin cercle plus clair visible tout autour
                    }
                    else                                            // sillons : fine modulation + reflet granuleux et large
                    {
                        const float ring = dist * 0.55f;
                        const int ringIdx = (int) (dist * 0.18f);
                        const float amp = 0.55f + 0.45f * hash (ringIdx + deck * 7919);
                        const float groove = 0.5f + 0.5f * std::sin (ring * juce::MathConstants<float>::twoPi);
                        lum += 0.012f * groove;
                        const float sheen = std::exp (-(th * th) / (0.19f * 0.19f)) * (0.35f + 0.65f * rho);
                        const float spec = sheen * (0.21f + 0.30f * groove * (0.75f + 0.25f * amp));
                        // diffraction : la couleur change avec le rayon et l'ecart au centre du reflet (arc-en-ciel des vinyles)
                        float hue = std::fmod (0.55f + rho * 2.6f + th * 1.6f, 1.0f);
                        if (hue < 0) hue += 1.0f;
                        const auto rainbow = juce::Colour::fromHSV (hue, 0.48f, 1.0f, 1.0f);
                        const float w = juce::jlimit (0.0f, 0.9f, spec * 2.0f);
                        lum += spec;
                        r  = 1.0f + w * (rainbow.getFloatRed()   * 1.6f - 1.0f);
                        gr = 1.0f + w * (rainbow.getFloatGreen() * 1.6f - 1.0f);
                        b  = 1.0f + w * (rainbow.getFloatBlue()  * 1.6f - 1.0f);
                    }
                    lum = juce::jlimit (0.0f, 1.0f, lum);
                    const auto px = juce::Colour::fromFloatRGBA (juce::jlimit (0.0f, 1.0f, lum * r * 0.96f),
                                                                 juce::jlimit (0.0f, 1.0f, lum * gr * 0.98f),
                                                                 juce::jlimit (0.0f, 1.0f, lum * b * 1.03f), cover);
                    bd.setPixelColour (x, y, px);
                }
        }

        buildLabel (R / kOver);
    }

    // etiquette du vinyle : papier (couleur de la platine ou choisie) ou image importee, textes personnalisables
    void buildLabel (float Rdisc)
    {
        labelR = Rdisc;
        shownLabelVersion = proc.labelVersion.load();
        const float R = Rdisc * kOver;
        const auto& st = proc.labels[deck];
        const int LW = (int) std::ceil (R * 0.80f) | 1;
        label = juce::Image (juce::Image::ARGB, LW, LW, true, juce::SoftwareImageType());
        juce::Graphics lg (label);
        const float lr = LW * 0.5f;
        const auto paper = st.colour != 0 ? juce::Colour (st.colour) : col::deck (deck);
        juce::ColourGradient pg (paper.brighter (0.12f), 0, 0, paper.darker (0.18f), (float) LW, (float) LW, false);
        lg.setGradientFill (pg);
        lg.fillEllipse (0, 0, (float) LW, (float) LW);
        // image importee : remplit le rond (recadree au centre), sous les textes
        const juce::File imgFile (st.image);
        if (st.image.isNotEmpty() && imgFile.existsAsFile())
        {
            auto img = juce::ImageCache::getFromFile (imgFile);
            if (img.isValid())
            {
                juce::Graphics::ScopedSaveState ss (lg);
                juce::Path clip; clip.addEllipse (0, 0, (float) LW, (float) LW);
                lg.reduceClipRegion (clip);
                const float sc = juce::jmax ((float) LW / img.getWidth(), (float) LW / img.getHeight());
                lg.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                lg.drawImageTransformed (img, juce::AffineTransform::scale (sc).translated ((LW - img.getWidth() * sc) * 0.5f, (LW - img.getHeight() * sc) * 0.5f));
            }
        }
        lg.setColour (juce::Colours::black.withAlpha (0.25f));
        lg.drawEllipse (0.5f, 0.5f, LW - 1.0f, LW - 1.0f, 1.0f);
        // encre : sombre sur papier clair, claire sur papier sombre
        const auto ink = paper.getPerceivedBrightness() > 0.45f || st.image.isNotEmpty() ? juce::Colour (0xff0d1014) : juce::Colour (0xfff2f2f2);
        if (! st.hideText)
        {
            lg.setColour (ink.withAlpha (0.35f));
            lg.drawEllipse (lr * 0.08f, lr * 0.08f, LW - lr * 0.16f, LW - lr * 0.16f, juce::jmax (1.0f, lr * 0.012f));
            lg.setColour (ink);
            auto line = [&] (const juce::String& t, float y, float h, float size)
            {
                if (t.isEmpty()) return;
                lg.setFont (fnt (lr * size, true));
                lg.drawFittedText (t, juce::Rectangle<float> (lr * 0.22f, lr * y, LW - lr * 0.44f, lr * h).toNearestInt(), juce::Justification::centred, 1, 0.6f);
            };
            line (st.title, 0.38f, 0.32f, 0.27f);
            line (st.sub, 0.70f, 0.16f, 0.12f);
            line (st.side.isNotEmpty() ? st.side : juce::String (deck == 0 ? "SIDE A" : "SIDE B"), 1.22f, 0.20f, 0.15f);
            line (st.rpm, 1.44f, 0.15f, 0.10f);
            if (st.rpm.isNotEmpty())
            {
                lg.fillRect (lr * 0.52f, lr * 1.515f, lr * 0.16f, juce::jmax (1.0f, lr * 0.012f));
                lg.fillRect (lr * 1.32f, lr * 1.515f, lr * 0.16f, juce::jmax (1.0f, lr * 0.012f));
            }
        }
        // grain du papier
        juce::Random rnd (1234 + deck);
        for (int i = 0; i < LW * LW / 6; ++i)
        {
            const float x = rnd.nextFloat() * LW, y = rnd.nextFloat() * LW;
            if ((x - lr) * (x - lr) + (y - lr) * (y - lr) > lr * lr) continue;
            lg.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.05f));
            lg.fillRect (x, y, 1.0f, 1.0f);
        }
    }

    // clic droit sur le rond central : personnaliser l'etiquette
    void labelMenu()
    {
        auto& st = proc.labels[deck];
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoSettings, col::deck (deck), "Label", juce::String ("Deck ") + (deck == 0 ? "A" : "B"));
        m.addItem (1, "Title...  (" + st.title + ")");
        m.addItem (2, "Subtitle...  (" + st.sub + ")");
        m.addItem (3, "Side...  (" + (st.side.isNotEmpty() ? st.side : juce::String (deck == 0 ? "SIDE A" : "SIDE B")) + ")");
        m.addItem (4, "Speed...  (" + st.rpm + ")");
        m.addItem (5, "Hide Text", true, st.hideText);
        m.addSeparator();
        m.addItem (6, "Label Colour...");
        m.addItem (7, "Deck Colour (Default)", st.colour != 0);
        m.addSeparator();
        m.addItem (8, "Import Image...");
        m.addItem (9, "Remove Image", st.image.isNotEmpty());
        m.addSeparator();
        m.addItem (10, "Reset Label");
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this] (int r)
        {
            auto& L = proc.labels[deck];
            auto ask = [this] (const juce::String& title, const juce::String& cur, std::function<void (SpinProcessor::LabelStyle&, const juce::String&)> set)
            {
                spinAskName (title, cur, [this, set] (const juce::String& t) { set (proc.labels[deck], t); proc.syncLabelToVinyl (deck); ++proc.labelVersion; });
            };
            switch (r)
            {
                case 1: ask ("Label title", L.title, [] (auto& x, auto& t) { x.title = t; }); break;
                case 2: ask ("Label subtitle", L.sub, [] (auto& x, auto& t) { x.sub = t; }); break;
                case 3: ask ("Label side", L.side.isNotEmpty() ? L.side : juce::String (deck == 0 ? "SIDE A" : "SIDE B"), [] (auto& x, auto& t) { x.side = t; }); break;
                case 4: ask ("Label speed", L.rpm, [] (auto& x, auto& t) { x.rpm = t; }); break;
                case 5: L.hideText = ! L.hideText; ++proc.labelVersion; break;
                case 6: if (auto* e = findParentComponentOfClass<SpinEditor>()) e->openLabelColourPicker (deck); break;
                case 7: L.colour = 0; proc.syncLabelToVinyl (deck); ++proc.labelVersion; break;
                case 8:
                    labelChooser = std::make_unique<juce::FileChooser> ("Label image", juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif");
                    labelChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
                    {
                        if (! fc.getResult().existsAsFile()) return;
                        juce::ImageCache::releaseUnusedImages();
                        proc.labels[deck].image = fc.getResult().getFullPathName();
                        proc.syncLabelToVinyl (deck);
                        ++proc.labelVersion;
                    });
                    break;
                case 9: L.image = {}; proc.syncLabelToVinyl (deck); ++proc.labelVersion; break;
                case 10: L = SpinProcessor::LabelStyle(); ++proc.labelVersion; break;
                default: break;
            }
        });
    }

    SpinProcessor& proc;
    const int deck;
    juce::Image vinyl, label;
    float labelR = 0;
    int shownLabelVersion = -1;
    std::unique_ptr<juce::FileChooser> labelChooser;
    juce::Image armC, shadowC, baseC, leverC, leverUpC;
    float cachedK = -1.0f, cacheSc = 1.0f, baseSc = 1.0f, leverSc = 1.0f;
    float angle = 0, lastAngle = 0, armRho = -2.0f, armAngle = -1000.0f;
    spokesview::Map spokeMap;
    spokesview::Dial spokeDial;
    float spokeDialR = 0, spokeDialX = 0;
    int spokeMapId = -1, lastLane = -1;
    float playVel = 0, spinVel = 0, lastSpinVel = 0, spinOffset = 0, lastAudioA = 0;
    float returnT = -1.0f, returnFrom = 0.0f;
    static constexpr float kArmReturnSec = 2.0f;          // duree du retour du bras au repos
    juce::uint32 lastTickMs = 0;
    bool playing = false, scratching = false, scratchMode = false;
};

//==============================================================================
// titre, artiste, temps, BPM
class DeckHeader : public Live
{
public:
    DeckHeader (SpinProcessor& p, int d) : proc (p), deck (d) {}

    void tick()
    {
        const auto t = proc.track (deck);
        const float rate = proc.view[deck].rate.load();
        const double pos = proc.view[deck].pos.load();
        const int tenth = t != nullptr ? (int) (pos / t->sampleRate * 10.0) : 0;
        const auto st = proc.deckStatus (deck);
        if (t != track || tenth != lastTenth || std::abs (rate - lastRate) > 1e-5f || st != status)
        {
            track = t; lastTenth = tenth; lastRate = rate; status = st;
            ask();
        }
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        const auto accent = col::deck (deck);
        auto b = getLocalBounds();
        const bool right = deck == 1;

        // lettre de la platine
        auto badge = (right ? b.removeFromRight (44) : b.removeFromLeft (44)).reduced (4, 6);
        badge = badge.withSizeKeepingCentre (badge.getWidth(), badge.getWidth());   // carre
        g.setColour (accent); g.fillRoundedRectangle (badge.toFloat(), 6);
        g.setColour (juce::Colours::black); g.setFont (fnt (26.0f, true));
        g.drawText (deck == 0 ? "A" : "B", badge, juce::Justification::centred);
        if (right) b.removeFromRight (10); else b.removeFromLeft (10);

        // BPM + pitch
        auto bpmBox = right ? b.removeFromLeft (110) : b.removeFromRight (110);
        const float bpm = effBpm (track.get(), lastRate);
        g.setColour (col::text); g.setFont (fnt (30.0f, true));
        g.drawText (bpm > 0 ? juce::String (bpm, 1) : juce::String ("--.-"), bpmBox.removeFromTop (34), juce::Justification::centredRight);
        g.setColour (col::dim); g.setFont (fnt (13.0f));
        const float pct = (lastRate - 1.0f) * 100.0f;
        g.drawText ("BPM  " + juce::String (pct >= 0 ? "+" : "") + juce::String (pct, 2) + " %", bpmBox, juce::Justification::centredRight);

        // temps
        auto timeBox = right ? b.removeFromLeft (150) : b.removeFromRight (150);
        if (track != nullptr)
        {
            const double el = proc.view[deck].pos.load() / track->sampleRate;
            const double rem = juce::jmax (0.0, track->lengthSeconds() - el);
            g.setColour (rem < 30.0 && proc.view[deck].playing.load() ? col::red : col::text);
            g.setFont (fnt (26.0f, true));
            g.drawText ("-" + formatTime (rem, true), timeBox.removeFromTop (34), juce::Justification::centredRight);
            g.setColour (col::dim); g.setFont (fnt (13.0f));
            g.drawText (formatTime (el) + "  /  " + formatTime (track->lengthSeconds()), timeBox, juce::Justification::centredRight);
        }

        // titre / artiste / etat
        if (right) b.removeFromLeft (24); else b.removeFromRight (8);
        const auto just = right ? juce::Justification::centredRight : juce::Justification::centredLeft;
        if (status.isNotEmpty())
        {
            g.setColour (proc.isLoading (deck) ? accent : col::red);
            g.setFont (fnt (18.0f, true));
            g.drawText (status, b, just);
        }
        else if (track != nullptr)
        {
            g.setColour (col::text); g.setFont (fnt (20.0f, true));
            // bloc titre + artiste centre verticalement sur le carre A / B
            const int top = badge.getCentreY() - 22;
            const auto lineT = b.withY (top).withHeight (24), lineA = b.withY (top + 25).withHeight (19);
            g.drawText (track->title, lineT, just, true);
            g.setColour (col::dim); g.setFont (fnt (15.0f));
            g.drawText (track->artist.isNotEmpty() ? track->artist + "   " + track->format : track->format, lineA, just, true);
        }
        else
        {
            g.setColour (col::faint); g.setFont (fnt (16.0f));
            g.drawText ("Drop a track here, or press LOAD", b, just);
        }
    }

private:
    SpinProcessor& proc;
    const int deck;
    TrackPtr track;
    int lastTenth = -1;
    float lastRate = 0;
    juce::String status;
};

//==============================================================================
class Vu : public Live
{
public:
    explicit Vu (std::function<float()> src) : source (std::move (src)) {}
    void tick()
    {
        const float v = source ? source() : 0.0f;
        level = juce::jmax (v, level * 0.82f);
        if (level < 0.0005f) level = 0.0f;
        const int px = (int) (meterPos (level) * getHeight());
        if (px != lastPx) { lastPx = px; ask(); }
    }
    void paint (juce::Graphics& g) override
    {
        painted();
        auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colours::black); g.fillRoundedRectangle (b, 2);
        const int segs = 16;
        const float sh = b.getHeight() / segs;
        const int lit = (int) std::round ((float) lastPx / getHeight() * segs);
        for (int i = 0; i < segs; ++i)
        {
            const auto c = i >= 14 ? col::red : (i >= 11 ? col::cue : col::play);
            g.setColour (i < lit ? c : c.withAlpha (0.10f));
            g.fillRect (b.getX() + 1, b.getBottom() - (i + 1) * sh + 1, b.getWidth() - 2, sh - 2);
        }
    }
private:
    std::function<float()> source;
    float level = 0;
    int lastPx = -1;
};

//==============================================================================
// position dans la mesure (4 temps), pour caler les deux platines a l'oreille et a l'oeil
class BeatPhase : public Live
{
public:
    BeatPhase (SpinProcessor& p, int d) : proc (p), deck (d) {}
    void tick()
    {
        const auto t = proc.track (deck);
        int s = -1;
        if (t != nullptr && t->bpm > 0)
        {
            const double beats = (proc.view[deck].pos.load() - t->firstBeat) / t->beatLength();
            const double b = std::floor (beats);
            s = (int) (((long long) b % 4 + 4) % 4) * 8 + (int) ((beats - b) * 8.0);
        }
        if (s != state) { state = s; ask(); }
    }
    void paint (juce::Graphics& g) override
    {
        painted();
        auto b = getLocalBounds().toFloat();
        const float w = (b.getWidth() - 3 * 6.0f) / 4.0f;
        const auto c = col::deck (deck);
        for (int i = 0; i < 4; ++i)
        {
            auto r = juce::Rectangle<float> (b.getX() + i * (w + 6.0f), b.getY(), w, b.getHeight());
            g.setColour (col::screen); g.fillRoundedRectangle (r, 3);
            if (state >= 0 && state / 8 == i)
            {
                const float k = 1.0f - (state % 8) / 8.0f;
                g.setColour ((i == 0 ? juce::Colours::white : c).withAlpha (0.35f + 0.65f * k));
                g.fillRoundedRectangle (r, 3);
            }
            g.setColour (col::line); g.drawRoundedRectangle (r, 3, 1);
        }
    }
private:
    SpinProcessor& proc;
    const int deck;
    int state = -2;
};

//==============================================================================
// une platine complete (tete, vue d'ensemble, disque, pitch, boutons)
// disposition des platines (maquettes) : 1 = boutons sous le disque, 2 = colonne compacte, 3 = deux rangees, 4 = platines maximales
int gLayout = 2;
static int layoutMixerW()  { const int w[5] = { 396, 300, 272, 250, 236 }; return w[juce::jlimit (0, 4, gLayout)]; }
static int layoutLaneH()   { const int h[5] = { 84, 76, 64, 70, 56 };     return h[juce::jlimit (0, 4, gLayout)]; }

//==============================================================================
// banques de vinyles SPOKES : 8 banques de 4 cases (communes aux deux platines, gardees sur l'ordinateur).
// Clic sur une case = ce vinyle part sur la platine ; case vide = y enregistrer le vinyle de la platine ;
// clic droit = enregistrer ici / choisir un fichier .spokes / renommer / vider ; fleches = banque precedente / suivante.
namespace vinylbank
{
    constexpr int kBanks = 8, kSlots = 4;
    struct Slot { juce::String name, file; };
    inline juce::File folder()
    {
        auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("NINE HANDS").getChildFile ("Spindeck").getChildFile ("Vinyls");
        d.createDirectory();
        return d;
    }
    inline std::vector<Slot>& slots()
    {
        static std::vector<Slot> v;
        static bool loaded = false;
        if (! loaded)
        {
            loaded = true;
            v.assign ((size_t) (kBanks * kSlots), {});
            if (auto x = juce::XmlDocument::parse (folder().getChildFile ("banks.xml")))
                for (auto* e : x->getChildIterator())
                {
                    const int i = e->getIntAttribute ("i", -1);
                    if (i >= 0 && i < kBanks * kSlots) v[(size_t) i] = { e->getStringAttribute ("name"), e->getStringAttribute ("file") };
                }
        }
        return v;
    }
    inline int& version() { static int n = 0; return n; }
    inline void save()
    {
        juce::XmlElement x ("VINYLBANKS");
        auto& v = slots();
        for (int i = 0; i < (int) v.size(); ++i)
            if (v[(size_t) i].file.isNotEmpty())
            {
                auto* e = x.createNewChildElement ("SLOT");
                e->setAttribute ("i", i); e->setAttribute ("name", v[(size_t) i].name); e->setAttribute ("file", v[(size_t) i].file);
            }
        x.writeTo (folder().getChildFile ("banks.xml"));
        ++version();
    }
}

class VinylBank : public Live
{
public:
    VinylBank (SpinProcessor& p, int d) : proc (p), deck (d) {}

    void tick()
    {
        const auto t = proc.track (deck);
        const int sig = vinylbank::version() * 97 + bank * 7 + (t != nullptr ? t->id % 1000 : 0) * 1009 + (hoverCell + 1);
        if (sig != shown) { shown = sig; ask(); }
    }
    void paint (juce::Graphics& g) override
    {
        painted();
        auto b = getLocalBounds();
        auto head = b.removeFromTop (14);
        g.setFont (fnt (10.5f, true)); g.setColour (col::dim);
        g.drawText ("VINYLS", head, juce::Justification::centredLeft);
        nextR = head.removeFromRight (16); bankR = head.removeFromRight (52); prevR = head.removeFromRight (16);
        auto arrow = [&] (juce::Rectangle<int> r, bool left)
        {
            juce::Path a; const auto c = r.toFloat().getCentre();
            if (left) a.addTriangle (c.x + 3, c.y - 4, c.x + 3, c.y + 4, c.x - 3, c.y);
            else      a.addTriangle (c.x - 3, c.y - 4, c.x - 3, c.y + 4, c.x + 3, c.y);
            g.setColour (col::text.withAlpha (0.8f)); g.fillPath (a);
        };
        arrow (prevR, true); arrow (nextR, false);
        g.setColour (col::deck (deck)); g.drawText ("BANK " + juce::String (bank + 1), bankR, juce::Justification::centred);
        b.removeFromTop (3);
        const int w = (b.getWidth() - 3 * 4) / 4;
        auto& v = vinylbank::slots();
        for (int i = 0; i < vinylbank::kSlots; ++i)
        {
            cells[i] = b.withX (b.getX() + i * (w + 4)).withWidth (w);
            const auto& sl = v[(size_t) (bank * vinylbank::kSlots + i)];
            const bool used = sl.file.isNotEmpty(), loaded = used && sl.file == proc.vinylFile[deck];
            auto r = cells[i].toFloat();
            g.setColour (loaded ? col::deck (deck).withAlpha (0.30f) : (hoverCell == i ? col::padTop.brighter (0.1f) : col::padBottom));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (loaded ? col::deck (deck) : (used ? col::line.brighter (0.3f) : col::line));
            g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
            g.setFont (fnt (used ? 10.0f : 12.0f, used));
            g.setColour (used ? col::text : col::faint);
            g.drawFittedText (used ? sl.name : juce::String ("+"), cells[i].reduced (3, 1), juce::Justification::centred, 2, 0.75f);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        int h = -1;
        for (int i = 0; i < vinylbank::kSlots; ++i) if (cells[i].contains (e.getPosition())) h = i;
        hoverCell = h;
    }
    void mouseExit (const juce::MouseEvent&) override { hoverCell = -1; }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto pt = e.getPosition();
        if (prevR.contains (pt)) { bank = (bank + vinylbank::kBanks - 1) % vinylbank::kBanks; ask(); return; }
        if (nextR.contains (pt) || bankR.contains (pt)) { bank = (bank + 1) % vinylbank::kBanks; ask(); return; }
        for (int i = 0; i < vinylbank::kSlots; ++i)
            if (cells[i].contains (pt))
            {
                const int idx = bank * vinylbank::kSlots + i;
                if (e.mods.isPopupMenu()) { slotMenu (idx); return; }
                if (vinylbank::slots()[(size_t) idx].file.isNotEmpty()) loadSlot (idx); else saveHere (idx);
                return;
            }
    }

private:
    SpinProcessor& proc;
    const int deck;
    int bank = 0, shown = -1, hoverCell = -1;
    juce::Rectangle<int> prevR, nextR, bankR, cells[vinylbank::kSlots];
    std::unique_ptr<juce::FileChooser> chooser;

    // le vinyle de la case part sur la platine (sans s'arreter si elle joue deja un vinyle SPOKES)
    void loadSlot (int idx)
    {
        const auto sl = vinylbank::slots()[(size_t) idx];
        spin::SpokeProject pr;
        if (! spin::loadSpokesFile (pr, juce::File (sl.file))) return;
        if (pr.name.isEmpty()) pr.name = sl.name;
        proc.spokes[deck] = pr;
        proc.vinylFile[deck] = sl.file;
        proc.applyVinylLabel (deck);
        proc.buildSpokes (deck, proc.isSpokeTrack (deck));
        ask();
    }
    void saveHere (int idx)
    {
        if (proc.spokes[deck].slots.empty()) { assignFile (idx); return; }
        spinAskName ("Save the deck " + juce::String (deck == 0 ? "A" : "B") + " vinyl in this slot", "Vinyl " + juce::String (idx + 1), [this, idx] (const juce::String& name)
        {
            auto f = vinylbank::folder().getChildFile (juce::File::createLegalFileName (name)).withFileExtension ("spokes");
            proc.spokes[deck].name = name;
            if (! spin::saveSpokesFile (proc.spokes[deck], f)) return;
            vinylbank::slots()[(size_t) idx] = { name, f.getFullPathName() };
            proc.vinylFile[deck] = f.getFullPathName();
            vinylbank::save();
            ask();
        });
    }
    void assignFile (int idx)
    {
        chooser = std::make_unique<juce::FileChooser> ("Vinyl for this slot", vinylbank::folder(), "*.spokes");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, idx] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            vinylbank::slots()[(size_t) idx] = { f.getFileNameWithoutExtension(), f.getFullPathName() };
            vinylbank::save();
            ask();
        });
    }
    void slotMenu (int idx)
    {
        const auto sl = vinylbank::slots()[(size_t) idx];
        const bool used = sl.file.isNotEmpty();
        const juce::String D (deck == 0 ? "A" : "B");
        juce::PopupMenu m;
        spinMenuHeader (m, NineHandsMenu::icoPreset, col::deck (deck), used ? sl.name : juce::String ("Empty slot"),
                        "Bank " + juce::String (idx / vinylbank::kSlots + 1) + ", slot " + juce::String (idx % vinylbank::kSlots + 1));
        m.addItem (1, "Load On Deck " + D, used);
        m.addItem (2, "Save Deck " + D + " Vinyl Here", ! proc.spokes[deck].slots.empty());
        m.addItem (3, "Load A Vinyl File Into This Slot...");
        m.addItem (4, "Rename...", used);
        m.addSeparator();
        m.addItem (5, "Clear Slot", used);
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, idx] (int r)
        {
            auto& s2 = vinylbank::slots()[(size_t) idx];
            if (r == 1) loadSlot (idx);
            else if (r == 2)
            {
                if (s2.file.isNotEmpty())                      // la case a deja son fichier : il est remplace par le vinyle de la platine
                {
                    spin::saveSpokesFile (proc.spokes[deck], juce::File (s2.file));
                    proc.vinylFile[deck] = s2.file;
                    vinylbank::save();
                }
                else saveHere (idx);
            }
            else if (r == 3) assignFile (idx);
            else if (r == 4) spinAskName ("Rename vinyl", s2.name, [this, idx] (const juce::String& t) { vinylbank::slots()[(size_t) idx].name = t; vinylbank::save(); ask(); });
            else if (r == 5) { s2 = {}; vinylbank::save(); }
            ask();
        });
    }
};

class DeckPanel : public juce::Component, public juce::FileDragAndDropTarget, public juce::DragAndDropTarget
{
public:
    DeckPanel (SpinProcessor& p, int d)
        : proc (p), deck (d), header (p, d), overview (p, d), platter (p, d),
          pitch (p, deckParam (pPitchA, d), juce::Slider::LinearVertical, col::deck (d), true),
          cue ("CUE", col::cue), play ("PLAY", col::play), sync ("SYNC", col::deck (d)), rev ("REV", col::red),
          pDown ("PITCH -", col::dim), pUp ("PITCH +", col::dim), range ("8 %", col::dim), beat (p, d), vinyls (p, d)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &header, &overview, &platter, &pitch, &cue, &play, &sync, &rev, &pDown, &pUp, &range, &beat, &vinyls })
            addAndMakeVisible (c);
        cue.setBig (true); play.setBig (true);

        auto& v = proc.view[d];
        cue.onDown  = [this] { proc.post (deck, cmdCueDown); };
        cue.onUp    = [this] { proc.post (deck, cmdCueUp); };
        cue.isLit   = [this, &v] { const auto t = proc.track (deck); return t != nullptr && (v.cueHeld.load() || (! v.playing.load() && std::abs (v.pos.load() - v.cue.load()) < 2.0)); };
        play.onDown = [this] { proc.post (deck, cmdPlay); };
        play.isLit  = [&v] { return v.playing.load(); };
        sync.onDown = [this] { proc.post (deck, cmdSync); };
        sync.isLit  = [this, &v]
        {
            const auto t = proc.track (deck);
            if (t == nullptr || t->bpm <= 0 || ! v.playing.load()) return false;
            const double ph = (v.pos.load() - t->firstBeat) / t->beatLength();
            return ph - std::floor (ph) < 0.18;
        };
        rev.onDown  = [this] { proc.post (deck, cmdRevDown); };
        rev.onUp    = [this] { proc.post (deck, cmdRevUp); };
        rev.isLit   = [&v] { return v.reverse.load(); };
        pDown.onDown = [this] { proc.post (deck, cmdPitchDown); };
        pDown.onUp   = [this] { proc.post (deck, cmdPitchRelease); };
        pUp.onDown   = [this] { proc.post (deck, cmdPitchUp); };
        pUp.onUp     = [this] { proc.post (deck, cmdPitchRelease); };
        range.onDown = [this]
        {
            auto* prm = proc.apvts.getParameter (kParamIds[deckParam (pRangeA, deck)]);
            const int cur = (int) proc.apvts.getRawParameterValue (kParamIds[deckParam (pRangeA, deck)])->load();
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) ((cur + 1) % 4)));
        };
    }

    void tick()
    {
        header.tick(); overview.tick(); platter.tick(); pitch.tick(); beat.tick(); vinyls.tick();
        for (auto* p : { &cue, &play, &sync, &rev, &pDown, &pUp, &range }) p->tick();
        {   // SPOKES : PITCH - / + deviennent RING - / + (ABS) ou TURN - / + (REL)
            const auto t = proc.track (deck);
            const int sm = t != nullptr ? t->spokeMode : 0;
            pDown.setText (sm == 1 ? "RING -" : (sm == 2 ? "TURN -" : "PITCH -"));
            pUp.setText   (sm == 1 ? "RING +" : (sm == 2 ? "TURN +" : "PITCH +"));
        }
        const int r = (int) proc.apvts.getRawParameterValue (kParamIds[deckParam (pRangeA, deck)])->load();
        range.setText (juce::String (juce::roundToInt (kRanges[juce::jlimit (0, 3, r)] * 100.0f)) + " %");
        const bool hot = dragOver;
        if (hot != drawnHot) { drawnHot = hot; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (col::panel); g.fillRoundedRectangle (b, col::radius);
        g.setColour (drawnHot ? col::deck (deck) : col::line); g.drawRoundedRectangle (b.reduced (0.5f), col::radius, drawnHot ? 2.0f : 1.0f);
        // legendes du pitch
        g.setColour (col::dim); g.setFont (fnt (12.0f, true));
        if (gLayout > 0) g.setFont (fnt (10.5f, true));
        g.drawText ("PITCH", pitchLabel, juce::Justification::centred);
        g.setColour (col::text); g.setFont (fnt (gLayout > 0 ? 12.0f : 15.0f, true));
        const float pct = (proc.view[deck].rate.load() - 1.0f) * 100.0f;
        g.drawText ((pct >= 0 ? "+" : "") + juce::String (pct, 2), pitchValue, juce::Justification::centred);
        g.setColour (col::dim); g.setFont (fnt (12.0f, true));
        if (gLayout > 0) g.setFont (fnt (10.5f, true));
        g.drawText ("BEAT", beatLabel.reduced (4, 0), juce::Justification::centredLeft);
    }

    void resized() override
    {
        for (auto* p : { &cue, &play, &sync, &rev, &pDown, &pUp, &range }) p->setCompact (gLayout > 0);
        if (gLayout == 0) { resizedClassic(); return; }
        const bool right = deck == 1;
        auto b = getLocalBounds().reduced (8);
        header.setBounds (b.removeFromTop (gLayout == 4 ? 46 : 54));
        b.removeFromTop (4);
        overview.setBounds (b.removeFromTop (gLayout == 4 ? 26 : 30));
        b.removeFromTop (6);

        // pitch fin, cote exterieur
        auto pitchCol = right ? b.removeFromRight (42) : b.removeFromLeft (42);
        pitchLabel = pitchCol.removeFromTop (14);
        pitchValue = pitchCol.removeFromTop (18);
        range.setBounds (pitchCol.removeFromBottom (22).reduced (2, 0));
        pitchCol.removeFromBottom (4);
        pitch.setBounds (pitchCol.reduced (0, 6));
        if (right) b.removeFromRight (4); else b.removeFromLeft (4);

        auto rowOf = [] (juce::Rectangle<int> r, std::initializer_list<juce::Component*> cs)
        {
            const int n = (int) cs.size(), w = r.getWidth() / n; int i = 0;
            for (auto* c : cs) { c->setBounds ((i == n - 1 ? r : r.removeFromLeft (w)).reduced (3, 0)); ++i; }
        };

        if (gLayout == 1 || gLayout == 4)   // une rangee de petits boutons sous le disque
        {
            auto row = b.removeFromBottom (32);
            b.removeFromBottom (6);
            auto beatR = b.removeFromBottom (18);
            beatLabel = beatR.removeFromLeft (44); beat.setBounds (beatR.reduced (2, 2));
            b.removeFromBottom (4);
            rowOf (row, { &cue, &play, &sync, &rev, &pDown, &pUp });
            platter.setBounds (b);
        }
        else if (gLayout == 2)       // vinyle sur toute la largeur : les boutons sont sous le mixer (ButtonsPanel)
        {
            beatLabel = {};
            platter.setBounds (b);
        }
        else                         // deux rangees sous le disque
        {
            auto r2 = b.removeFromBottom (30);
            b.removeFromBottom (5);
            auto r1 = b.removeFromBottom (28);
            b.removeFromBottom (6);
            rowOf (r1, { &sync, &rev, &pDown, &pUp });
            auto beatR = r2.removeFromRight (r2.getWidth() / 3);
            beatLabel = beatR.removeFromLeft (40); beat.setBounds (beatR.reduced (2, 6));
            rowOf (r2, { &cue, &play });
            platter.setBounds (b);
        }
    }

    void resizedClassic()
    {
        auto b = getLocalBounds().reduced (10);
        header.setBounds (b.removeFromTop (64));
        b.removeFromTop (6);
        overview.setBounds (b.removeFromTop (40));
        b.removeFromTop (10);
        const bool right = deck == 1;

        auto pitchCol = right ? b.removeFromRight (64) : b.removeFromLeft (64);
        pitchLabel = pitchCol.removeFromTop (16);
        pitchValue = pitchCol.removeFromTop (20);
        range.setBounds (pitchCol.removeFromBottom (26).reduced (4, 0));
        pitchCol.removeFromBottom (4);
        pitch.setBounds (pitchCol.reduced (0, 10));

        auto btns = right ? b.removeFromLeft (200) : b.removeFromRight (200);
        platter.setBounds (right ? b.withTrimmedLeft (6) : b.withTrimmedRight (6));

        btns.removeFromTop (4);
        auto row1 = btns.removeFromTop (44);
        sync.setBounds (row1.removeFromLeft (row1.getWidth() / 2).reduced (4, 0));
        rev.setBounds (row1.reduced (4, 0));
        btns.removeFromTop (8);
        auto row2 = btns.removeFromTop (40);
        pDown.setBounds (row2.removeFromLeft (row2.getWidth() / 2).reduced (4, 0));
        pUp.setBounds (row2.reduced (4, 0));
        btns.removeFromTop (18);
        beatLabel = btns.removeFromTop (16);
        beat.setBounds (btns.removeFromTop (22).reduced (4, 0));
        auto row3 = btns.removeFromBottom (88);
        cue.setBounds (row3.removeFromLeft (row3.getWidth() / 2).reduced (4, 0));
        play.setBounds (row3.reduced (4, 0));
    }

    // boutons places sous le mixer (disposition 2)
    juce::Array<juce::Component*> movableButtons() { return { &pDown, &pUp, &sync, &rev, &cue, &play, &beat, &vinyls }; }
    // groupe de la platine dans r : PITCH - / PITCH + en haut, BEAT, puis SYNC / REV a cote de CUE / PLAY ; rend la zone de la legende BEAT
    juce::Rectangle<int> placeButtons (juce::Rectangle<int> r)
    {
        const bool right = deck == 1;
        const int gap = 6;
        auto rowPitch = r.removeFromTop (30);
        pDown.setBounds (rowPitch.removeFromLeft ((rowPitch.getWidth() - gap) / 2));
        pUp.setBounds (rowPitch.removeFromRight (rowPitch.getWidth() - gap));
        r.removeFromTop (10);
        auto beatL = r.removeFromTop (14);
        beat.setBounds (r.removeFromTop (16));
        r.removeFromTop (10);
        vinyls.setBounds (r.removeFromTop (42));               // banques de vinyles SPOKES
        auto rowP = r.removeFromBottom (48);
        r.removeFromBottom (gap);
        auto rowC = r.removeFromBottom (48);
        // CUE / PLAY cote centre (mixer), SYNC / REV cote platine
        auto half = [right] (juce::Rectangle<int> q, bool centreSide)
        {
            const int w = (q.getWidth() - 6) / 2;
            return (centreSide != right) ? q.removeFromRight (w) : q.removeFromLeft (w);
        };
        cue.setBounds (half (rowC, true));  sync.setBounds (half (rowC, false));
        play.setBounds (half (rowP, true)); rev.setBounds (half (rowP, false));
        return beatL;
    }

    // glisser-deposer : fichiers de l'explorateur, ou ligne de la bibliotheque
    bool isInterestedInFileDrag (const juce::StringArray& files) override { return files.size() == 1; }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; }
    void filesDropped (const juce::StringArray& files, int, int) override { dragOver = false; proc.loadFile (deck, juce::File (files[0])); }
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("lib:"); }
    void itemDragEnter (const SourceDetails&) override { dragOver = true; }
    void itemDragExit (const SourceDetails&) override { dragOver = false; }
    void itemDropped (const SourceDetails& d) override
    {
        dragOver = false;
        const int row = d.description.toString().fromFirstOccurrenceOf ("lib:", false, false).getIntValue();
        if (row >= 0 && row < (int) proc.visible.size()) proc.loadFile (deck, proc.library[(size_t) proc.visible[(size_t) row]].file);
    }

private:
    SpinProcessor& proc;
    const int deck;
    DeckHeader header;
    Overview overview;
    Platter platter;
    ParamSlider pitch;
    Pad cue, play, sync, rev, pDown, pUp, range;
    BeatPhase beat;
    VinylBank vinyls;
    juce::Rectangle<int> pitchLabel, pitchValue, beatLabel;
    bool dragOver = false, drawnHot = false;
};

//==============================================================================
// mixer central : EQ 3 bandes, filtre, volume, VU, crossfader, master
class MixerPanel : public juce::Component
{
public:
    explicit MixerPanel (SpinProcessor& p)
        : proc (p),
          hiA (p, pHiA, juce::Slider::RotaryHorizontalVerticalDrag, col::deckA, true),
          lowA (p, pLowA, juce::Slider::RotaryHorizontalVerticalDrag, col::deckA, true),
          filtA (p, pFiltA, juce::Slider::RotaryHorizontalVerticalDrag, col::cue, true),
          hiB (p, pHiB, juce::Slider::RotaryHorizontalVerticalDrag, col::deckB, true),
          lowB (p, pLowB, juce::Slider::RotaryHorizontalVerticalDrag, col::deckB, true),
          filtB (p, pFiltB, juce::Slider::RotaryHorizontalVerticalDrag, col::cue, true),
          volA (p, pVolA, juce::Slider::LinearVertical, col::deckA),
          volB (p, pVolB, juce::Slider::LinearVertical, col::deckB),
          xf (p, pXf, juce::Slider::LinearHorizontal, col::text),
          master (p, pMaster, juce::Slider::RotaryHorizontalVerticalDrag, col::text),
          vuA ([&p] { return nhTakeLevel (p.view[0].level); }),
          vuB ([&p] { return nhTakeLevel (p.view[1].level); }),
          loadA ("LOAD A", col::deckA), loadB ("LOAD B", col::deckB), curve ("MIX", col::dim), lib ("LIBRARY", col::text), spk ("SPOKES", col::cue)
    {
        for (auto* c : std::initializer_list<juce::Component*> { &hiA, &lowA, &filtA, &hiB, &lowB, &filtB,
                                                                 &volA, &volB, &xf, &master, &vuA, &vuB, &loadA, &loadB, &curve, &lib, &spk })
            addAndMakeVisible (c);
        // la bibliotheque ne s'ouvre que par ce bouton
        lib.onDown = [this] { const bool on = ! proc.libraryToggle.load(); proc.libraryToggle = on; if (on) proc.spokesToggle = false; };
        lib.isLit  = [this] { return proc.libraryToggle.load(); };
        // SPOKES : panneau de construction des outils de scratch (la bibliotheque reste dessous pour y prendre les sons)
        spk.onDown = [this] { const bool on = ! proc.spokesToggle.load(); proc.spokesToggle = on; if (on) proc.libraryToggle = false; };
        spk.isLit  = [this] { return proc.spokesToggle.load(); };
        loadA.onDown = [this] { proc.loadSelected (0); };
        loadB.onDown = [this] { proc.loadSelected (1); };
        curve.onDown = [this]
        {
            auto* prm = proc.apvts.getParameter (kParamIds[pXfCurve]);
            prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.0f : 1.0f);
        };
        curve.isLit = [this] { return proc.apvts.getRawParameterValue (kParamIds[pXfCurve])->load() > 0.5f; };
    }

    void tick()
    {
        for (auto* s : { &hiA, &lowA, &filtA, &hiB, &lowB, &filtB, &volA, &volB, &xf, &master }) s->tick();
        vuA.tick(); vuB.tick();
        loadA.tick(); loadB.tick(); curve.tick(); lib.tick(); spk.tick();
        curve.setText (proc.apvts.getRawParameterValue (kParamIds[pXfCurve])->load() > 0.5f ? "SCRATCH" : "MIX");
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (col::panel); g.fillRoundedRectangle (b, col::radius);
        g.setColour (col::line); g.drawRoundedRectangle (b.reduced (0.5f), col::radius, 1.0f);
        g.setFont (fnt (11.0f, true));
        for (const auto& l : labels) { g.setColour (l.c); g.drawText (l.t, l.r, juce::Justification::centred); }
    }

    void resized() override
    {
        labels.clear();
        lib.setVisible (gLayout > 0);
        spk.setVisible (gLayout > 0);
        if (gLayout > 0 && gLayout != 2) { resizedCompact(); return; }
        auto b = getLocalBounds().reduced (10);
        auto top = b.removeFromTop (40);
        const int lw = juce::jmin (110, (b.getWidth() - 56) / 2);
        loadA.setBounds (top.removeFromLeft (lw));
        loadB.setBounds (top.removeFromRight (lw));
        master.setBounds (top.withSizeKeepingCentre (40, 40));
        addLabel ("MASTER", master.getBounds().translated (0, 34).withHeight (14).expanded (20, 0), col::dim);

        auto bottom = b.removeFromBottom (74);
        auto xfRow = bottom.removeFromTop (44);
        xf.setBounds (xfRow.reduced (40, 0));
        auto curveRow = bottom.reduced (0, 2);
        if (gLayout == 2)       // MIX, LIBRARY et SPOKES cote a cote
        {
            auto r = curveRow.withSizeKeepingCentre (curveRow.getWidth(), 26);
            const int w3 = (r.getWidth() - 12) / 3;
            for (auto* p : { &curve, &lib, &spk }) p->setCompact (true);
            curve.setBounds (r.removeFromLeft (w3)); r.removeFromLeft (6);
            lib.setBounds (r.removeFromLeft (w3)); r.removeFromLeft (6);
            spk.setBounds (r);
        }
        else
            curve.setBounds (curveRow.withSizeKeepingCentre (110, 26));
        addLabel ("A", { xfRow.getX(), xfRow.getY(), 30, xfRow.getHeight() }, col::deckA);
        addLabel ("B", { xfRow.getRight() - 30, xfRow.getY(), 30, xfRow.getHeight() }, col::deckB);

        b.removeFromTop (18);
        auto colA = b.removeFromLeft (b.getWidth() / 2);
        auto colB = b;
        layoutStrip (colA, false, hiA, lowA, filtA, volA, vuA, col::deckA);
        layoutStrip (colB, true,  hiB, lowB, filtB, volB, vuB, col::deckB);
    }

private:
    // mixer etroit : LOAD A / MASTER / LOAD B, deux voies, crossfader, puis MIX et LIBRARY
    void resizedCompact()
    {
        for (auto* p : { &loadA, &loadB, &curve, &lib, &spk }) p->setCompact (true);
        auto b = getLocalBounds().reduced (8);
        auto top = b.removeFromTop (30);
        const int lw = (top.getWidth() - 44) / 2;
        loadA.setBounds (top.removeFromLeft (lw));
        loadB.setBounds (top.removeFromRight (lw));
        master.setBounds (top.withSizeKeepingCentre (32, 32));
        addLabel ("MASTER", master.getBounds().translated (0, 30).withHeight (12).expanded (20, 0), col::dim);

        auto libRow = b.removeFromBottom (30);
        b.removeFromBottom (6);
        auto curveRow = b.removeFromBottom (26);
        b.removeFromBottom (2);
        auto xfRow = b.removeFromBottom (34);
        {
            auto lr = libRow.reduced (4, 0);
            lib.setBounds (lr.removeFromLeft ((lr.getWidth() - 6) / 2));
            spk.setBounds (lr.removeFromRight ((lr.getWidth() - 6)));
        }
        curve.setBounds (curveRow.withSizeKeepingCentre (juce::jmin (110, curveRow.getWidth()), 24));
        xf.setBounds (xfRow.reduced (24, 0));
        addLabel ("A", { xfRow.getX(), xfRow.getY(), 20, xfRow.getHeight() }, col::deckA);
        addLabel ("B", { xfRow.getRight() - 20, xfRow.getY(), 20, xfRow.getHeight() }, col::deckB);

        b.removeFromTop (16);
        b.removeFromBottom (6);
        auto colA = b.removeFromLeft (b.getWidth() / 2);
        layoutStrip (colA, false, hiA, lowA, filtA, volA, vuA, col::deckA, 48, 44);
        layoutStrip (b,    true,  hiB, lowB, filtB, volB, vuB, col::deckB, 48, 44);
    }

    struct Label { juce::String t; juce::Rectangle<int> r; juce::Colour c; };
    std::vector<Label> labels;
    void addLabel (const juce::String& t, juce::Rectangle<int> r, juce::Colour c) { labels.push_back ({ t, r, c }); }

    // voie : HIGH, LOW (comme la Discover DJ, sans MID), FILTER, fader de volume et VU
    void layoutStrip (juce::Rectangle<int> b, bool right, ParamSlider& hi, ParamSlider& lo, ParamSlider& fl,
                      ParamSlider& vol, Vu& vu, juce::Colour c, int knobW = 64, int knobMax = 52)
    {
        auto knobs = right ? b.removeFromRight (knobW) : b.removeFromLeft (knobW);
        auto vuR = right ? b.removeFromLeft (knobW < 64 ? 10 : 14) : b.removeFromRight (knobW < 64 ? 10 : 14);
        const int kh = knobs.getHeight() / 3;
        int i = 0;
        for (auto* k : { &hi, &lo, &fl })
        {
            auto cell = knobs.withY (knobs.getY() + i * kh).withHeight (kh);
            const char* names[3] = { "HIGH", "LOW", "FILTER" };
            if (knobW < 64)        // compact : etiquette collee sous le potard
            {
                const int ks = juce::jmin (knobMax, cell.getHeight() - 16);
                auto kr = cell.withSizeKeepingCentre (ks, ks).translated (0, -8);
                k->setBounds (kr);
                addLabel (names[i], kr.translated (0, ks + 2).withHeight (12).expanded (14, 0), i == 2 ? col::cue : col::dim);
                ++i;
                continue;
            }
            addLabel (names[i], cell.removeFromBottom (14), i == 2 ? col::cue : col::dim);
            k->setBounds (cell.withSizeKeepingCentre (juce::jmin (knobMax, cell.getHeight()), juce::jmin (knobMax, cell.getHeight())));
            ++i;
        }
        vu.setBounds (vuR.reduced (2, 10));
        auto fader = b.reduced (6, 0);
        addLabel ("VOL", fader.removeFromBottom (14), c);
        vol.setBounds (fader.reduced (0, 14));
    }

    SpinProcessor& proc;
    ParamSlider hiA, lowA, filtA, hiB, lowB, filtB, volA, volB, xf, master;
    Vu vuA, vuB;
    Pad loadA, loadB, curve, lib, spk;
};

//==============================================================================
// sous le mixer : boutons de la platine A (a gauche) et de la platine B (a droite)
class ButtonsPanel : public juce::Component
{
public:
    ButtonsPanel (DeckPanel& a, DeckPanel& b) : deckA (a), deckB (b)
    {
        for (auto* c : a.movableButtons()) addAndMakeVisible (c);
        for (auto* c : b.movableButtons()) addAndMakeVisible (c);
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (col::panel); g.fillRoundedRectangle (r, col::radius);
        g.setColour (col::line); g.drawRoundedRectangle (r.reduced (0.5f), col::radius, 1.0f);
        g.setColour (col::line); g.drawLine ((float) divX, 12.0f, (float) divX, (float) getHeight() - 12.0f, 1.0f);
        g.setFont (fnt (10.5f, true));
        g.setColour (col::deckA); g.drawText ("A", labA, juce::Justification::centredLeft);
        g.setColour (col::deckB); g.drawText ("B", labB, juce::Justification::centredRight);
        g.setColour (col::dim);
        g.drawText ("BEAT", beatA, juce::Justification::centredLeft);
        g.drawText ("BEAT", beatB, juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        auto heads = r.removeFromTop (14);
        labA = heads.removeFromLeft (heads.getWidth() / 2); labB = heads;
        r.removeFromTop (6);
        const int w = (r.getWidth() - 17) / 2;
        auto ra = r.removeFromLeft (w); r.removeFromLeft (8); divX = r.getX(); r.removeFromLeft (9);
        beatA = deckA.placeButtons (ra);
        beatB = deckB.placeButtons (r);
    }
private:
    DeckPanel& deckA; DeckPanel& deckB;
    juce::Rectangle<int> labA, labB, beatA, beatB;
    int divX = 0;
};

//==============================================================================
// en-tete de la bibliotheque : LIBRARY, compteur, nouveau scan, dossier ; recherche, pre-ecoute, LOAD A / B
class LibBar : public Live
{
public:
    explicit LibBar (SpinProcessor& p) : proc (p)
    {
        search.setTextToShowWhenEmpty ("Search artist, title, folder...", col::faint);
        search.setFont (fnt (14.0f));
        search.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        search.setColour (juce::TextEditor::textColourId, col::text);
        search.setCaretVisible (false);                           // pas de curseur clignotant tant qu'on n'a rien tape
        search.onTextChange = [this] { search.setCaretVisible (search.getText().isNotEmpty()); proc.setFilter (search.getText()); ask(); };
        search.onFocusLost = [this] { if (search.getText().isEmpty()) { searchOpen = false; resized(); } ask(); };
        search.onEscapeKey = [this] { search.clear(); proc.setFilter ({}); searchOpen = false; resized(); unfocusAllComponents(); ask(); };
        search.onReturnKey = [this] { unfocusAllComponents(); };
        addAndMakeVisible (search);

        vol.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        vol.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        vol.setRotaryParameters (juce::degreesToRadians (-140.0f), juce::degreesToRadians (140.0f), true);
        vol.setRange (0.0, 1.0);
        vol.setValue (proc.previewVolume.load(), juce::dontSendNotification);
        vol.setDoubleClickReturnValue (true, 0.7);
        vol.getProperties().set ("accent", (juce::int64) col::play.getARGB());
        vol.onValueChange = [this] { proc.previewVolume = (float) vol.getValue(); };
        vol.onDragEnd     = [this] { NineHandsSettings::setString (WigaWindowSize::file (SpinProcessor::settingsName()), "previewVolume", juce::String (vol.getValue(), 4)); };    // enregistre une fois le geste fini
        addAndMakeVisible (vol);
        setRepaintsOnMouseActivity (false);
    }

    std::function<void()> onFolder;
    int preferredHeight() const { return 46; }

    void tick()
    {
        bool dirty = false;
        const int st = (proc.isPreviewing() ? 1 : 0) * 1000000 + (proc.previewPlaying.load() ? 1 : 0) * 500000
                     + (int) (proc.previewPosSec.load() * 10.0) + (proc.isScanning() ? 7 : 0) + (int) proc.visible.size() * 13 + (int) proc.library.size() * 17;
        level = juce::jmax (nhTakeLevel (proc.previewLevel), level * 0.8f);
        const int lv = (int) (meterPos (level) * 30.0f);
        const auto dir = proc.getLibraryFolder().getFullPathName();
        if (st != drawnState || lv != drawnLevel || proc.previewFile() != drawnFile || dir != drawnDir || search.hasKeyboardFocus (true) != drawnFocus)
        {
            drawnState = st; drawnLevel = lv; drawnFile = proc.previewFile(); drawnDir = dir; drawnFocus = search.hasKeyboardFocus (true);
            dirty = true;
        }
        if (const auto ct = countText(); ct != layoutCount) { layoutCount = ct; resized(); dirty = true; }   // largeur du compteur suit le texte
        if (dirty) ask();
    }

    void resized() override
    {
        hits.clear();
        // une seule ligne, centree verticalement dans le bandeau :
        // LIBRARY, nouveau scan, dossier, nombre de morceaux, loupe | pre-ecoute (centree) | A  B
        auto r2 = getLocalBounds();
        const int barH = 28;
        titleTop = r2.removeFromLeft ((int) std::ceil (juce::GlyphArrangement::getStringWidth (fnt (15.0f, true), "LIBRARY")) + 12);
        addHit (r2.removeFromLeft (26).withSizeKeepingCentre (24, 24), idRescan);
        r2.removeFromLeft (2);
        addHit (r2.removeFromLeft (26).withSizeKeepingCentre (24, 24), idFolder);
        r2.removeFromLeft (8);
        const auto cnt = countText();
        countArea = r2.removeFromLeft ((int) std::ceil (juce::GlyphArrangement::getStringWidth (fnt (12.5f), cnt.isEmpty() ? "0000 / 0000 tracks" : cnt)) + 8);
        r2.removeFromLeft (4);
        // recherche : juste la loupe ; un clic l'ouvre en champ de saisie, elle se referme vide quand on clique ailleurs
        const bool open = searchOpen || search.getText().isNotEmpty();
        searchPill = r2.withWidth (open ? 230 : barH).withSizeKeepingCentre (open ? 230 : barH, barH);
        r2.removeFromLeft (searchPill.getWidth());
        if (! open) addHit (searchPill, idSearch);
        search.setVisible (open);
        search.setBounds (searchPill.withTrimmedLeft (30).withTrimmedRight (10).reduced (0, 3));
        const auto boxB = r2.removeFromRight (60).withSizeKeepingCentre (60, barH); r2.removeFromRight (6);
        const auto boxA = r2.removeFromRight (60).withSizeKeepingCentre (60, barH);
        addHit (boxB, idLoadB);
        addHit (boxA, idLoadA);
        // lecteur de pre-ecoute plus etroit, centre sur la largeur de la bibliotheque
        const int cardW = juce::jmin (640, boxA.getX() - searchPill.getRight() - 32);
        card = juce::Rectangle<int> (cardW, barH).withCentre ({ getWidth() / 2, r2.getCentreY() });
        card.setX (juce::jlimit (searchPill.getRight() + 16, boxA.getX() - 16 - cardW, card.getX()));
        r2 = card;
        auto c = r2.reduced (4, 3);
        addHit (c.removeFromLeft (22), idPlay);
        c.removeFromLeft (10);
        vol.setBounds (c.removeFromRight (24));
        c.removeFromRight (6);
        timeArea = c.removeFromRight (92);
        titleArea = c.removeFromLeft (juce::jmin (300, c.getWidth() / 2));
        c.removeFromLeft (10);
        barArea = c;
        addHit (barArea, idSeek);
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        g.setColour (col::text); g.setFont (fnt (15.0f, true));
        g.drawText ("LIBRARY", titleTop, juce::Justification::centredLeft);
        g.setColour (proc.isScanning() ? col::deckA : col::faint); g.setFont (fnt (12.5f));
        g.drawText (countText(), countArea, juce::Justification::centredLeft);
        for (int id : { (int) idRescan, (int) idFolder })
        {
            const auto rr = hitRect (id).toFloat();
            if (hover == id) { g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillEllipse (rr); }
            icon (g, id == idFolder ? "folder" : "rescan", rr.getCentre(), 15, hover == id ? col::text : col::dim);
        }
        if (search.isVisible()) searchBox (g, searchPill.toFloat(), true, false);
        else
        {
            const auto rr = searchPill.toFloat();
            g.setColour (col::screen); g.fillEllipse (rr);
            g.setColour (hover == idSearch ? col::dim : col::line); g.drawEllipse (rr.reduced (0.5f), 1.0f);
            icon (g, "search", rr.getCentre(), 14, hover == idSearch ? col::text : col::dim);
        }
        auto cr = card.toFloat();
        g.setColour (col::screen); g.fillRoundedRectangle (cr, cr.getHeight() * 0.5f);
        g.setColour (col::line); g.drawRoundedRectangle (cr.reduced (0.5f), cr.getHeight() * 0.5f, 1);
        playButton (g, hitRect (idPlay).toFloat(), true);
        titleText (g, titleArea.toFloat(), false);
        progressBar (g, barArea.toFloat(), 4, false);
        g.setColour (col::dim); g.setFont (fnt (12.0f));
        g.drawText (timeText(), timeArea, juce::Justification::centredRight);
        loadPill (g, idLoadA, true, true);
        loadPill (g, idLoadB, true, true);
    }

    void mouseMove (const juce::MouseEvent& e) override { const int h = hitAt (e.getPosition()); if (h != hover) { hover = h; ask(); } }
    void mouseExit (const juce::MouseEvent&) override   { if (hover != -1) { hover = -1; ask(); } }
    void mouseDown (const juce::MouseEvent& e) override
    {
        pressed = hitAt (e.getPosition());
        if (pressed == idSeek) seek (e.x);
        ask();
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (pressed == idSeek) seek (e.x); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int h = hitAt (e.getPosition());
        if (h == pressed && h >= 0 && h != idSeek)
            switch (h)
            {
                case idFolder: if (onFolder) onFolder(); break;
                case idRescan: proc.rescanLibrary(); break;
                case idSearch: searchOpen = true; resized(); search.grabKeyboardFocus(); break;
                case idLoadA:  proc.loadSelected (0); break;
                case idLoadB:  proc.loadSelected (1); break;
                case idPlay:   proc.togglePreviewSelected(); break;
                default: break;
            }
        pressed = -1;
        ask();
    }

private:
    enum { idFolder, idRescan, idLoadA, idLoadB, idPlay, idSeek, idSearch };
    struct Hit { juce::Rectangle<int> r; int id; };
    void addHit (juce::Rectangle<int> r, int id) { hits.push_back ({ r, id }); }
    int hitAt (juce::Point<int> p) const { for (auto it = hits.rbegin(); it != hits.rend(); ++it) if (it->r.contains (p)) return it->id; return -1; }
    juce::Rectangle<int> hitRect (int id) const { for (auto& h : hits) if (h.id == id) return h.r; return {}; }
    void seek (int x) { proc.seekPreview ((double) (x - barArea.getX()) / juce::jmax (1, barArea.getWidth())); }

    bool previewing() const { return proc.isPreviewing() && proc.previewPlaying.load(); }
    juce::String countText() const
    {
        if (proc.isScanning()) return "Scanning...";
        const int v = (int) proc.visible.size(), n = (int) proc.library.size();
        return v == n ? juce::String (n) + " tracks" : juce::String (v) + " / " + juce::String (n) + " tracks";
    }
    juce::String previewTitle() const
    {
        if (! proc.isPreviewing()) return {};
        juce::String a, t;
        spin::splitName (drawnFile.getFileNameWithoutExtension(), a, t);
        return a.isNotEmpty() ? a + " - " + t : t;
    }
    juce::String timeText() const
    {
        return proc.isPreviewing() ? formatTime (proc.previewPosSec.load()) + " / " + formatTime (proc.previewLenSec.load()) : juce::String ("--:-- / --:--");
    }
    float progress() const
    {
        const double len = proc.previewLenSec.load();
        return proc.isPreviewing() && len > 0 ? (float) juce::jlimit (0.0, 1.0, proc.previewPosSec.load() / len) : 0.0f;
    }

    // ---------------------------------------------------------------- icones
    void icon (juce::Graphics& g, const juce::String& which, juce::Point<float> c, float s, juce::Colour ink) const
    {
        const float lw = juce::jmax (1.4f, s * 0.09f);
        const juce::PathStrokeType st (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (ink);
        if (which == "folder")
        {
            juce::Path p;
            p.startNewSubPath (c.x - s * 0.42f, c.y + s * 0.32f);
            p.lineTo (c.x - s * 0.42f, c.y - s * 0.30f);
            p.lineTo (c.x - s * 0.12f, c.y - s * 0.30f);
            p.lineTo (c.x - s * 0.02f, c.y - s * 0.18f);
            p.lineTo (c.x + s * 0.42f, c.y - s * 0.18f);
            p.lineTo (c.x + s * 0.42f, c.y + s * 0.32f);
            p.closeSubPath();
            g.strokePath (p, st);
        }
        else if (which == "rescan")
        {
            juce::Path a;
            a.addCentredArc (c.x, c.y, s * 0.34f, s * 0.34f, 0, juce::degreesToRadians (40.0f), juce::degreesToRadians (320.0f), true);
            g.strokePath (a, st);
            const float an = juce::degreesToRadians (40.0f);
            const juce::Point<float> e (c.x + std::sin (an) * s * 0.34f, c.y - std::cos (an) * s * 0.34f);
            juce::Path h; h.addTriangle (e.x - s * 0.16f, e.y - s * 0.10f, e.x + s * 0.12f, e.y - s * 0.16f, e.x + s * 0.02f, e.y + s * 0.14f);
            g.fillPath (h);
        }
        else if (which == "search")
        {
            const float r = s * 0.26f;
            g.drawEllipse (c.x - r - s * 0.08f, c.y - r - s * 0.08f, 2 * r, 2 * r, lw);
            g.drawLine (c.x + r * 0.55f, c.y + r * 0.55f, c.x + s * 0.38f, c.y + s * 0.38f, lw * 1.2f);
        }
        else if (which == "play")
        {
            juce::Path p; p.addTriangle (c.x - s * 0.24f, c.y - s * 0.32f, c.x - s * 0.24f, c.y + s * 0.32f, c.x + s * 0.34f, c.y);
            g.fillPath (p);
        }
        else if (which == "stop")
            g.fillRoundedRectangle (c.x - s * 0.26f, c.y - s * 0.26f, s * 0.52f, s * 0.52f, s * 0.06f);
        else if (which == "left" || which == "right")
        {
            const float d = which == "left" ? -1.0f : 1.0f;
            juce::Path p;
            p.startNewSubPath (c.x - d * s * 0.36f, c.y); p.lineTo (c.x + d * s * 0.36f, c.y);
            p.startNewSubPath (c.x + d * s * 0.08f, c.y - s * 0.28f); p.lineTo (c.x + d * s * 0.36f, c.y); p.lineTo (c.x + d * s * 0.08f, c.y + s * 0.28f);
            g.strokePath (p, st);
        }
    }

    void searchBox (juce::Graphics& g, juce::Rectangle<float> r, bool pill, bool underline) const
    {
        const bool foc = search.hasKeyboardFocus (true);
        if (underline)
        {
            g.setColour (foc ? col::deckA : col::line);
            g.fillRect (r.getX(), r.getBottom() - (foc ? 2.0f : 1.0f), r.getWidth(), foc ? 2.0f : 1.0f);
        }
        else
        {
            const float rr = pill ? r.getHeight() * 0.5f : 6.0f;
            g.setColour (col::screen); g.fillRoundedRectangle (r, rr);
            g.setColour (col::line); g.drawRoundedRectangle (r.reduced (0.5f), rr, 1.0f);   // meme lucarne que la pre-ecoute, sans couleur
        }
        icon (g, "search", { r.getX() + 17, r.getCentreY() }, 15, foc ? col::dim : col::faint);
    }

    void loadPill (juce::Graphics& g, int id, bool solid, bool compact) const
    {
        auto r = hitRect (id).toFloat();
        const int d = id == idLoadA ? 0 : 1;
        const auto cc = col::deck (d);
        const bool hov = hover == id, prs = pressed == id;
        const float rr = compact ? 8.0f : r.getHeight() * 0.5f;
        juce::Colour ink;
        if (solid)
        {
            g.setColour (prs ? cc.darker (0.2f) : (hov ? cc.brighter (0.15f) : cc)); g.fillRoundedRectangle (r, rr);
            ink = juce::Colours::black.withAlpha (0.85f);
        }
        else
        {
            g.setColour (cc.withAlpha (hov ? 0.22f : 0.12f)); g.fillRoundedRectangle (r, rr);
            g.setColour (cc.withAlpha (0.7f)); g.drawRoundedRectangle (r.reduced (0.5f), rr, 1.2f);
            ink = cc;
        }
        g.setColour (ink);
        if (compact)
        {
            g.setFont (fnt (16.0f, true));
            if (d == 0)
            {
                icon (g, "left", { r.getX() + r.getWidth() * 0.32f, r.getCentreY() }, 14, ink);
                g.setColour (ink); g.drawText ("A", r.withTrimmedLeft (r.getWidth() * 0.55f), juce::Justification::centredLeft);
            }
            else
            {
                g.drawText ("B", r.withTrimmedRight (r.getWidth() * 0.55f), juce::Justification::centredRight);
                icon (g, "right", { r.getX() + r.getWidth() * 0.68f, r.getCentreY() }, 14, ink);
            }
            return;
        }
        g.setFont (fnt (13.0f, true));
        const auto arrowC = d == 0 ? juce::Point<float> (r.getX() + 20, r.getCentreY()) : juce::Point<float> (r.getRight() - 20, r.getCentreY());
        icon (g, d == 0 ? "left" : "right", arrowC, 14, ink);
        g.setColour (ink);
        g.drawText (d == 0 ? "LOAD A" : "LOAD B", d == 0 ? r.withTrimmedLeft (30) : r.withTrimmedRight (30), juce::Justification::centred);
    }

    void playButton (juce::Graphics& g, juce::Rectangle<float> r, bool round) const
    {
        const bool on = previewing(), hov = hover == idPlay;
        const float rr = round ? r.getHeight() * 0.5f : 8.0f;
        if (on) { g.setColour (col::play.withAlpha (0.25f)); g.fillRoundedRectangle (r.expanded (3), rr + 3); }
        g.setColour (on ? col::play : (hov ? col::play.withAlpha (0.30f) : col::play.withAlpha (0.16f)));
        g.fillRoundedRectangle (r, rr);
        if (! on) { g.setColour (col::play.withAlpha (0.8f)); g.drawRoundedRectangle (r.reduced (0.5f), rr, 1.2f); }
        icon (g, on ? "stop" : "play", r.getCentre(), r.getHeight() * 0.62f, on ? juce::Colour (0xff0b0d10) : col::play);
    }

    void progressBar (juce::Graphics& g, juce::Rectangle<float> r, float thick, bool knob) const
    {
        auto t = r.withSizeKeepingCentre (r.getWidth(), thick);
        g.setColour (col::screen); g.fillRoundedRectangle (t, thick * 0.5f);
        g.setColour (col::line); g.drawRoundedRectangle (t, thick * 0.5f, 1.0f);
        const float p = progress();
        if (proc.isPreviewing())
        {
            juce::ColourGradient gr (col::play.darker (0.3f), t.getX(), 0, col::play, t.getX() + t.getWidth() * juce::jmax (0.05f, p), 0, false);
            g.setGradientFill (gr);
            g.fillRoundedRectangle (t.withWidth (juce::jmax (thick, t.getWidth() * p)), thick * 0.5f);
            if (knob)
            {
                const float x = t.getX() + t.getWidth() * p;
                g.setColour (juce::Colours::white); g.fillEllipse (x - 5, t.getCentreY() - 5, 10, 10);
            }
        }
    }

    void titleText (juce::Graphics& g, juce::Rectangle<float> r, bool caption) const
    {
        if (caption)
        {
            g.setColour (col::play); g.setFont (fnt (10.0f, true));
            g.drawText ("PREVIEW", r.removeFromTop (r.getHeight() * 0.42f), juce::Justification::bottomLeft);
        }
        if (proc.isPreviewing()) { g.setColour (col::text); g.setFont (fnt (14.0f, true)); g.drawText (previewTitle(), r, juce::Justification::centredLeft, true); }
        else { g.setColour (col::faint); g.setFont (fnt (13.0f)); g.drawText ("Preview: select a track and press play", r, juce::Justification::centredLeft, true); }
    }

    SpinProcessor& proc;
    NineHandsTextField search;
    juce::Slider vol;
    std::vector<Hit> hits;
    juce::Rectangle<int> titleTop, countArea, searchPill, titleArea, barArea, timeArea, card;
    bool searchOpen = false;
    juce::String layoutCount;
    int hover = -1, pressed = -1, drawnState = -1, drawnLevel = -1;
    bool drawnFocus = false;
    juce::File drawnFile;
    juce::String drawnDir;
    float level = 0;
};

//==============================================================================
// bibliotheque : dossier, recherche, pre-ecoute, liste des morceaux
class LibraryPanel : public juce::Component, private juce::TableListBoxModel
{
public:
    explicit LibraryPanel (SpinProcessor& p) : proc (p), bar (p)
    {
        addAndMakeVisible (table);
        addAndMakeVisible (bar);
        bar.onFolder = [this] { chooseFolder(); };

        table.setModel (this);
        table.setRowHeight (24);
        table.setMultipleSelectionEnabled (false);
        table.setColour (juce::ListBox::outlineColourId, col::line);
        table.setOutlineThickness (1);
        auto& h = table.getHeader();
        h.addColumn ("#", 1, 66, 56, 90, juce::TableHeaderComponent::notSortable);
        h.addColumn ("Artist", 2, 260);
        h.addColumn ("Title", 3, 420);
        h.addColumn ("BPM", 4, 70, 50, 90);
        h.addColumn ("Format", 5, 70, 50, 90);
        h.addColumn ("Folder", 6, 420);
        h.setStretchToFitActive (true);
    }

    void tick()
    {
        const int ph = bar.preferredHeight();
        bar.tick();
        if (bar.preferredHeight() != ph) resized();
        const juce::File pf = proc.isPreviewing() ? proc.previewFile() : juce::File();
        if (pf != shownPreview) { shownPreview = pf; table.repaint(); }
        if (proc.libraryVersion != shownVersion)
        {
            shownVersion = proc.libraryVersion;
            table.updateContent();
            if (proc.selected >= 0)
            {
                table.selectRow (proc.selected, true, true);
                table.scrollToEnsureRowIsOnscreen (proc.selected);
            }
            repaint();
        }
        const bool sc = proc.isScanning();
        if (sc != scanning) { scanning = sc; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (col::panel); g.fillRoundedRectangle (b, col::radius);
        g.setColour (col::line); g.drawRoundedRectangle (b.reduced (0.5f), col::radius, 1.0f);
    }

    void resized() override
    {
        // bandeau fin : ses elements sont centres entre la bordure du haut et la liste
        auto b = getLocalBounds().reduced (12, 0);
        bar.setBounds (b.removeFromTop (bar.preferredHeight()));
        b.removeFromBottom (10);
        table.setBounds (b.withTrimmedLeft (-2).withTrimmedRight (-2));
    }

private:
    int getNumRows() override { return (int) proc.visible.size(); }

    void paintRowBackground (juce::Graphics& g, int row, int, int, bool selected) override
    {
        if (selected) g.fillAll (col::deckA.withAlpha (0.28f));
        else if (row % 2) g.fillAll (juce::Colours::white.withAlpha (0.025f));
    }

    void paintCell (juce::Graphics& g, int row, int colId, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) proc.visible.size()) return;
        const auto& e = proc.library[(size_t) proc.visible[(size_t) row]];
        juce::String s;
        if (colId == 1)                                            // icone de pre-ecoute (lecture / en cours)
        {
            const bool playingRow = proc.isPreviewing() && e.file == proc.previewFile();
            const float cx = 14.0f, cy = h * 0.5f, r = 6.0f;
            if (playingRow)
            {
                g.setColour (col::play);
                const float hs[3] = { 7.0f, 11.0f, 5.0f };       // barres = pre-ecoute en cours
                for (int k = 0; k < 3; ++k) g.fillRect (cx - 6.0f + k * 4.5f, cy + 6.0f - hs[k], 3.0f, hs[k]);
            }
            else
            {
                juce::Path tri; tri.addTriangle (cx - r * 0.55f, cy - r, cx - r * 0.55f, cy + r, cx + r * 0.85f, cy);
                g.setColour (selected ? col::text : col::faint);
                g.fillPath (tri);
            }
            g.setColour (selected ? col::text : col::dim);
            g.setFont (fnt (14.0f));
            g.drawText (juce::String (row + 1), 26, 0, w - 30, h, juce::Justification::centredRight, true);
            return;
        }
        switch (colId)
        {
            case 1: s = juce::String (row + 1); break;
            case 2: s = e.artist; break;
            case 3: s = e.title; break;
            case 4: s = e.bpm > 0 ? juce::String (e.bpm, 1) : juce::String(); break;
            case 5: s = e.format; break;
            case 6: s = e.folder; break;
            default: break;
        }
        g.setColour (colId == 3 || selected ? col::text : col::dim);
        g.setFont (fnt (14.0f, colId == 3));
        g.drawText (s, 6, 0, w - 10, h, colId == 1 || colId == 4 ? juce::Justification::centredRight : juce::Justification::centredLeft, true);
    }

    void selectedRowsChanged (int row) override { proc.selected = row; }

    // clic sur l'icone de lecture (colonne #) : pre-ecoute de la ligne, ou arret si elle joue deja
    void cellClicked (int row, int colId, const juce::MouseEvent& e) override
    {
        if (colId != 1 || e.x > 26 || row < 0 || row >= (int) proc.visible.size()) return;
        proc.selected = row;
        table.selectRow (row);
        proc.togglePreviewSelected();
        table.repaint();
    }

    void cellDoubleClicked (int row, int, const juce::MouseEvent&) override
    {
        proc.selected = row;
        const int d = ! proc.view[0].playing.load() ? 0 : (! proc.view[1].playing.load() ? 1 : -1);
        if (d >= 0) proc.loadSelected (d);
    }

    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        return rows.size() > 0 ? juce::var ("lib:" + juce::String (rows[0])) : juce::var();
    }

public:
    void chooseFolder()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose your music folder", proc.getLibraryFolder());
        juce::Component::SafePointer<LibraryPanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto r = fc.getResult();
            if (r.isDirectory()) { safe->proc.setLibraryFolder (r); safe->repaint(); }
        });
    }

private:
    SpinProcessor& proc;
    LibBar bar;
    juce::TableListBox table;
    juce::File shownPreview;
    std::unique_ptr<juce::FileChooser> chooser;
    int shownVersion = -1;
    bool scanning = false;
};

//==============================================================================
// barre du haut : logo, platine detectee, resume des platines + heure, VU master, boutons SCRATCH / LIBRARY / FULL / MENU
class TopBar : public Live
{
public:
    explicit TopBar (SpinProcessor& p) : proc (p)
    {
        logo = col::bg.getBrightness() > 0.5f   // logo noir sur fond clair, blanc sur fond sombre
             ? juce::ImageCache::getFromMemory (BinaryData::nine_hands_logo_noir_png, BinaryData::nine_hands_logo_noir_pngSize)
             : juce::ImageCache::getFromMemory (BinaryData::nine_hands_logo_blanc_png, BinaryData::nine_hands_logo_blanc_pngSize);
        setRepaintsOnMouseActivity (false);
    }

    std::function<void()> onMenu;

    void tick()
    {
        bool dirty = false;
        const int act = proc.midiActivity.load();
        if (act != lastActivity) { lastActivity = act; blink = 6; }
        const bool on = blink > 0;
        if (blink > 0) --blink;
        if (on != drawnOn) { drawnOn = on; dirty = true; }
        for (int c = 0; c < 2; ++c)
        {
            const float v = nhTakeLevel ((c == 0 ? proc.masterLevelL : proc.masterLevelR));
            level[c] = juce::jmax (v, level[c] * 0.82f);
            if (level[c] < 0.0005f) level[c] = 0.0f;
            if (level[c] >= peak[c]) { peak[c] = level[c]; peakHold[c] = 30; }
            else if (peakHold[c] > 0) --peakHold[c];
            else peak[c] *= 0.93f;
        }
        const int px = (int) (meterPos (level[0]) * 200) * 1000 + (int) (meterPos (level[1]) * 200) + (int) (meterPos (peak[0]) * 50) * 7;
        if (px != lastPx) { lastPx = px; dirty = true; }
        const int st = (proc.scratchMode.load() ? 1 : 0) | (proc.libraryToggle.load() ? 2 : 0) | (isFull() ? 4 : 0) | (proc.controller.load() << 3);
        if (st != lastState) { lastState = st; dirty = true; }
        // etat des platines (styles 1 et 3) : BPM et temps restant a la seconde
        int deckSig = 0;
        for (int d = 0; d < 2; ++d)
            if (auto t = proc.track (d))
                deckSig = deckSig * 7919 + (int) (effBpm (t.get(), proc.view[d].rate.load()) * 10.0f) * 131
                        + (int) ((t->lengthSeconds() - proc.view[d].pos.load() / t->sampleRate)) + (proc.view[d].playing.load() ? 1 : 0);
        const int minute = juce::Time::getCurrentTime().getMinutes();
        if (deckSig != lastDeckSig || minute != lastMinute) { lastDeckSig = deckSig; lastMinute = minute; dirty = true; }
        if (dirty) ask();
    }

    void paint (juce::Graphics& g) override
    {
        painted();
        paintCombined (g);
    }

    void resized() override
    {
        btn.clear();
        const int H = getHeight();
        auto r = getLocalBounds().reduced (12, 8);              // memes marges que les formes d'onde (12 px)
        const int bw = 100;
        // SCRATCH / FULL / MENU : la bibliotheque s'ouvre par le bouton LIBRARY du mixer
        // application autonome : pas de FULL, la fenetre Windows a son bouton Agrandir (plein ecran normal)
        const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
        std::vector<int> ids = standalone ? std::vector<int> { 0, 3 } : std::vector<int> { 0, 2, 3 };
        const int n = (int) ids.size();
        auto seg = r.removeFromRight (n * bw).withSizeKeepingCentre (n * bw, 36);
        for (int i = 0; i < n; ++i) btn.push_back ({ seg.withX (seg.getX() + i * bw).withWidth (bw), ids[(size_t) i] });
        r.removeFromRight (26);
        vuArea = r.removeFromRight (180).withSizeKeepingCentre (180, 18).translated (0, 7);
        r.removeFromRight (26);
        centreArea = juce::Rectangle<int> (468, 0, juce::jmax (300, r.getRight() - 468), H);
    }

    void mouseMove (const juce::MouseEvent& e) override { setHover (hit (e.getPosition())); }
    void mouseExit (const juce::MouseEvent&) override   { setHover (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; }
        pressed = hit (e.getPosition());
        ask();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const int h = hit (e.getPosition());
        if (h >= 0 && h == pressed) activate (h);
        pressed = -1;
        ask();
    }

private:
    struct Btn { juce::Rectangle<int> r; int id; };

    bool isFull() const { auto* e = findParentComponentOfClass<SpinEditor>(); return e != nullptr && e->isFullScreen(); }
    bool isLit (int id) const
    {
        switch (id) { case 0: return proc.scratchMode.load(); case 1: return proc.libraryToggle.load(); case 2: return isFull(); default: return false; }
    }
    static const char* label (int id) { static const char* L[4] = { "SCRATCH", "LIBRARY", "FULL", "MENU" }; return L[id]; }
    juce::Colour accentOf (int id) const { return id == 0 ? col::deckA : (id == 1 ? col::play : (id == 2 ? col::cue : col::text)); }

    int hit (juce::Point<int> p) const { for (auto& b : btn) if (b.r.contains (p)) return b.id; return -1; }
    void setHover (int h) { if (h != hover) { hover = h; ask(); } }
    void activate (int id)
    {
        switch (id)
        {
            case 0: proc.post (0, cmdScratchMode, proc.scratchMode.load() ? 0.0 : 1.0); break;
            case 1: proc.libraryToggle = ! proc.libraryToggle.load(); break;
            case 2: if (auto* e = findParentComponentOfClass<SpinEditor>()) e->toggleFullScreen(); break;
            case 3: if (onMenu) onMenu(); break;
            default: break;
        }
    }

    // icones vectorielles (centre c, taille s)
    void drawIcon (juce::Graphics& g, int id, juce::Point<float> c, float s, juce::Colour ink) const
    {
        const float lw = juce::jmax (1.4f, s * 0.09f);
        const juce::PathStrokeType st (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (ink);
        switch (id)
        {
            case 0:   // disque + fleches aller-retour
            {
                const float r = s * 0.30f;
                g.drawEllipse (c.x - r, c.y - r, 2 * r, 2 * r, lw);
                g.fillEllipse (c.x - r * 0.28f, c.y - r * 0.28f, r * 0.56f, r * 0.56f);
                juce::Path a;
                a.addCentredArc (c.x, c.y, s * 0.46f, s * 0.46f, 0, juce::degreesToRadians (-60.0f), juce::degreesToRadians (60.0f), true);
                g.strokePath (a, st);
                juce::Path b;
                b.addCentredArc (c.x, c.y, s * 0.46f, s * 0.46f, 0, juce::degreesToRadians (120.0f), juce::degreesToRadians (240.0f), true);
                g.strokePath (b, st);
                break;
            }
            case 1:   // liste de morceaux
            {
                for (int i = 0; i < 3; ++i)
                {
                    const float y = c.y - s * 0.25f + i * s * 0.25f;
                    g.fillEllipse (c.x - s * 0.36f, y - lw * 0.7f, lw * 1.4f, lw * 1.4f);
                    g.drawLine (c.x - s * 0.18f, y, c.x + s * 0.38f, y, lw);
                }
                break;
            }
            case 2:   // plein ecran : 4 coins (vers l'interieur quand on est deja en plein ecran)
            {
                const bool in = isFull();
                const float a = s * 0.36f, k = s * 0.16f;
                for (int sx : { -1, 1 })
                    for (int sy : { -1, 1 })
                    {
                        const juce::Point<float> corner (c.x + sx * a, c.y + sy * a);
                        juce::Path p;
                        if (! in) { p.startNewSubPath (corner.x, corner.y - sy * k); p.lineTo (corner); p.lineTo (corner.x - sx * k, corner.y); }
                        else
                        {
                            const juce::Point<float> q (c.x + sx * (a - k), c.y + sy * (a - k));
                            p.startNewSubPath (q.x, q.y + sy * k); p.lineTo (q); p.lineTo (q.x + sx * k, q.y);
                        }
                        g.strokePath (p, st);
                    }
                break;
            }
            default:  // menu : trois traits
                for (int i = -1; i <= 1; ++i) g.drawLine (c.x - s * 0.34f, c.y + i * s * 0.24f, c.x + s * 0.34f, c.y + i * s * 0.24f, lw);
                break;
        }
    }

    // logo + separateur + SPINDECK ; renvoie l'abscisse de fin
    float paintLogo (juce::Graphics& g, float x, float h, float lh = 18.0f, float gap = 16.0f) const
    {
        if (! logo.isValid()) return x;
        g.setOpacity (1.0f);
        const float lw = lh * logo.getWidth() / logo.getHeight();
        g.drawImage (logo, juce::Rectangle<float> (x, (getHeight() - lh) * 0.5f, lw, lh), juce::RectanglePlacement::centred);
        const float sepH = juce::jmin (getHeight() - 28.0f, lh * 1.6f);
        g.setColour (col::faint); g.fillRect (x + lw + gap, (getHeight() - sepH) * 0.5f, 1.0f, sepH);
        g.setColour (col::text); g.setFont (fnt (h, true));
        const float tx = x + lw + gap * 2;
        const float tw = juce::GlyphArrangement::getStringWidth (fnt (h, true), "SPINDECK");
        g.drawText ("SPINDECK", juce::Rectangle<float> (tx, 0, tw + 4, (float) getHeight()), juce::Justification::centredLeft);
        return tx + tw;
    }

    void paintController (juce::Graphics& g, juce::Rectangle<float> r, bool pill) const
    {
        if (pill)
        {
            g.setColour (col::panel2); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            g.setColour (col::line);   g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
        }
        const bool ion = lastState >> 3 == 0;
        const auto dot = juce::Rectangle<float> (r.getX() + 12, r.getCentreY() - 4, 8, 8);
        if (drawnOn) { g.setColour (col::play.withAlpha (0.35f)); g.fillEllipse (dot.expanded (4)); }
        g.setColour (drawnOn ? col::play : (ion ? col::play.withAlpha (0.45f) : col::faint));
        g.fillEllipse (dot);
        g.setColour (col::text); g.setFont (fnt (13.5f, true));
        g.drawText (ion ? "ION Discover DJ" : "MIDI Learn only", r.withTrimmedLeft (28), juce::Justification::centredLeft);
    }

    // VU stereo : deux barres fines en degrade + memoire de crete + valeur en dB
    void paintMeter (juce::Graphics& g, juce::Rectangle<float> r, bool segments, bool showDb) const
    {
        const float bh = segments ? (r.getHeight() - 3) * 0.5f : 4.0f;
        const float top = segments ? r.getY() : r.getCentreY() - 6.0f;
        const float textW = showDb ? 52.0f : 0.0f;
        auto bars = r.withTrimmedRight (textW);
        for (int c = 0; c < 2; ++c)
        {
            auto b = juce::Rectangle<float> (bars.getX(), top + c * (bh + 3), bars.getWidth(), bh);
            const float v = meterPos (level[c]);
            if (segments)
            {
                const int n = 24;
                const float sw = b.getWidth() / n;
                for (int i = 0; i < n; ++i)
                {
                    const float f = (i + 0.5f) / n;
                    const auto cc = f > 0.92f ? col::red : (f > 0.75f ? col::cue : col::play);
                    g.setColour (f <= v ? cc : cc.withAlpha (0.10f));
                    g.fillRoundedRectangle (b.getX() + i * sw + 1, b.getY(), sw - 2, b.getHeight(), 1.0f);
                }
            }
            else
            {
                g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (b, bh * 0.5f);
                juce::ColourGradient grad (col::play, b.getX(), 0, col::red, b.getRight(), 0, false);
                grad.addColour (0.72, col::play); grad.addColour (0.86, col::cue);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (b.withWidth (b.getWidth() * v), bh * 0.5f);
            }
            const float pk = meterPos (peak[c]);
            if (pk > 0.01f) { g.setColour (juce::Colours::white.withAlpha (0.85f)); g.fillRect (b.getX() + b.getWidth() * pk - 1.0f, b.getY(), 1.5f, b.getHeight()); }
        }
        if (showDb)
        {
            const float pkv = juce::jmax (peak[0], peak[1]);
            g.setColour (pkv > 0.89f ? col::red : col::dim); g.setFont (fnt (12.0f, true));
            g.drawText (pkv < 0.001f ? juce::String ("-inf") : juce::String (juce::Decibels::gainToDecibels (pkv), 1) + " dB",
                        r.withLeft (r.getRight() - textW + 4), juce::Justification::centredRight);
        }
    }

    // resume des deux platines : lettre, BPM, temps restant
    void paintDecks (juce::Graphics& g, juce::Rectangle<float> r) const
    {
        const float half = r.getWidth() * 0.5f;
        for (int d = 0; d < 2; ++d)
        {
            auto a = juce::Rectangle<float> (r.getX() + d * half, r.getY(), half, r.getHeight()).reduced (10, 0);
            const auto t = proc.track (d);
            const auto cc = col::deck (d);
            auto badge = a.removeFromLeft (22).withSizeKeepingCentre (22, 22);
            g.setColour (cc); g.fillRoundedRectangle (badge, 5);
            g.setColour (juce::Colours::black); g.setFont (fnt (13.0f, true));
            g.drawText (d == 0 ? "A" : "B", badge, juce::Justification::centred);
            a.removeFromLeft (10);
            const bool pl = proc.view[d].playing.load();
            g.setColour (pl ? col::play : col::faint);
            juce::Path ic;
            const float y = a.getCentreY();
            if (pl) ic.addTriangle (a.getX(), y - 5, a.getX(), y + 5, a.getX() + 8, y);
            else    { ic.addRectangle (a.getX(), y - 5, 3, 10); ic.addRectangle (a.getX() + 5, y - 5, 3, 10); }
            g.fillPath (ic);
            a.removeFromLeft (16);
            const float bpm = effBpm (t.get(), proc.view[d].rate.load());
            g.setColour (col::text); g.setFont (fnt (16.0f, true));
            g.drawText (bpm > 0 ? juce::String (bpm, 1) : juce::String ("--.-"), a.removeFromLeft (52), juce::Justification::centredLeft);
            g.setColour (col::dim); g.setFont (fnt (11.0f, true));
            g.drawText ("BPM", a.removeFromLeft (34), juce::Justification::centredLeft);
            if (t != nullptr)
            {
                const double rem = juce::jmax (0.0, t->lengthSeconds() - proc.view[d].pos.load() / t->sampleRate);
                g.setColour (rem < 30.0 && pl ? col::red : col::text); g.setFont (fnt (15.0f, true));
                g.drawText ("-" + formatTime (rem), a, juce::Justification::centredLeft);
            }
        }
    }

    juce::String clock() const { return juce::Time::getCurrentTime().formatted ("%H:%M"); }

    // ------------------------------------------------------------------ dessin
    void paintCombined (juce::Graphics& g)
    {
        juce::ColourGradient bg (col::panel, 0, 0, col::bg, 0, (float) getHeight(), false);
        g.setGradientFill (bg); g.fillAll();
        g.setColour (col::line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        // logo et nom reduits de 30 %, espaces reguliers entre les blocs
        const float endLogo = paintLogo (g, 12, 14.0f, 12.6f, 13.0f);
        paintController (g, { endLogo + 30, 10, (float) centreArea.getX() - endLogo - 44, 32 }, false);
        // bandeau des platines + heure
        auto c = centreArea.toFloat().reduced (0, 9);
        g.setColour (col::screen); g.fillRoundedRectangle (c, 8);
        g.setColour (col::line); g.drawRoundedRectangle (c, 8, 1);
        auto clk = c.removeFromRight (66);
        g.setColour (col::text); g.setFont (fnt (15.0f, true));
        g.drawText (clock(), clk, juce::Justification::centred);
        g.setColour (col::line); g.fillRect (clk.getX(), c.getY() + 7, 1.0f, c.getHeight() - 14);
        paintDecks (g, c);
        // VU master + boutons segmentes
        g.setColour (col::dim); g.setFont (fnt (11.0f, true));
        g.drawText ("MASTER", vuArea.toFloat().withY (vuArea.getY() - 12.0f).withHeight (12), juce::Justification::centredLeft);
        paintMeter (g, vuArea.toFloat(), false, true);
        if (btn.empty()) return;
        auto seg = btn.front().r.getUnion (btn.back().r).toFloat();
        g.setColour (col::panel2); g.fillRoundedRectangle (seg, 10);
        g.setColour (col::line); g.drawRoundedRectangle (seg.reduced (0.5f), 10, 1);
        for (auto& b : btn)
        {
            auto r = b.r.toFloat().reduced (3);
            const bool lit = isLit (b.id), hov = hover == b.id;
            const auto ac = accentOf (b.id);
            if (lit)
            {
                g.setColour (ac.withAlpha (0.20f)); g.fillRoundedRectangle (r, 8);
                g.setColour (ac.withAlpha (0.55f)); g.drawRoundedRectangle (r, 8, 1);
            }
            else if (hov || pressed == b.id) { g.setColour (juce::Colours::white.withAlpha (pressed == b.id ? 0.10f : 0.05f)); g.fillRoundedRectangle (r, 8); }
            if (b.id > 0) { g.setColour (col::line); g.fillRect ((float) b.r.getX(), seg.getY() + 9, 1.0f, seg.getHeight() - 18); }
            const auto ink = lit ? ac : (hov ? col::text : col::dim);
            drawIcon (g, b.id, { r.getX() + 18, r.getCentreY() }, 17, ink);
            g.setColour (ink); g.setFont (fnt (12.0f, true));
            g.drawText (label (b.id), r.withTrimmedLeft (31), juce::Justification::centredLeft);
        }
    }

    SpinProcessor& proc;
    juce::Image logo;
    std::vector<Btn> btn;
    juce::Rectangle<int> vuArea, centreArea;
    int hover = -1, pressed = -1;
    int lastActivity = 0, blink = 0, lastPx = -1, lastState = -1, lastDeckSig = -1, lastMinute = -1;
    bool drawnOn = false;
    float level[2] {}, peak[2] {};
    int peakHold[2] {};
};

#include "SpokesPanel.h"

// mise a jour de l'application autonome (rempli par StandaloneApp.cpp ; vide dans le VST3)
std::function<void (bool)> spinCheckForUpdates;

// carte imprimable d'une piste SPOKES (aussi utilisee par l'outil de verification)
juce::Image spinRenderSpokeMap (const spin::Track& t, const juce::String& title) { return spokesview::renderMap (spokesview::Map::fromTrack (t), title); }

//==============================================================================
class SpinContent : public juce::Component, public juce::DragAndDropContainer
{
public:
    explicit SpinContent (SpinProcessor& p)
        : proc (p), themeInit ((col::apply (p.theme.load()), 0)), top (p), laneA (p, 0), laneB (p, 1), deckA (p, 0), deckB (p, 1), mixer (p),
          buttons (deckA, deckB), library (p), spokes (p), dialEd (p)
    {
        addChildComponent (dialEd);
        setLookAndFeel (&look);
        for (auto* c : std::initializer_list<juce::Component*> { &top, &laneA, &laneB, &deckA, &deckB, &mixer, &buttons, &library, &spokes })
            addAndMakeVisible (c);
        buttons.setVisible (gLayout == 2);
        top.onMenu = [this] { showMenu(); };
    }
    ~SpinContent() override { setLookAndFeel (nullptr); }

    void tick()
    {
        top.tick(); laneA.tick(); laneB.tick();
        const bool spk = proc.spokesToggle.load() && gLayout > 0;
        const bool libMax = proc.libraryToggle.load() || spk;
        if (libMax != libraryMax || spk != spokesOpen) { libraryMax = libMax; spokesOpen = spk; resized(); }
        if (spokesOpen) spokes.tick();
        dialEd.tick();
        if (! libraryMax) { deckA.tick(); deckB.tick(); }
        if (! libraryMax || gLayout > 0) mixer.tick();
        library.tick();
    }

    void paint (juce::Graphics& g) override { g.fillAll (col::bg); }

    void resized() override
    {
        auto b = getLocalBounds();
        dialEd.setBounds (b);
        top.setBounds (b.removeFromTop (52));
        b.reduce (12, 8);
        laneA.setBounds (b.removeFromTop (layoutLaneH()));
        b.removeFromTop (4);
        laneB.setBounds (b.removeFromTop (layoutLaneH()));
        b.removeFromTop (gLayout > 0 ? 8 : 10);

        if (gLayout > 0)
        {
            // platines sur toute la hauteur ; la bibliotheque remplace les platines quand on l'ouvre (bouton LIBRARY du mixer),
            // le mixer reste au centre pour pouvoir la refermer
            const int mw = layoutMixerW(), dw = (b.getWidth() - mw - 16) / 2;
            auto mixR = b.withX (b.getX() + dw + 8).withWidth (mw);
            deckA.setVisible (! libraryMax); deckB.setVisible (! libraryMax); library.setVisible (libraryMax);
            deckA.setBounds (b.withWidth (dw));
            deckB.setBounds (b.withX (b.getRight() - dw).withWidth (dw));
            mixer.setVisible (true);
            auto mixCol = libraryMax ? b.withX (b.getRight() - mw).withWidth (mw) : mixR;
            if (gLayout == 2)   // mixer compact en haut, boutons des platines dessous
            {
                buttons.setVisible (! libraryMax);
                mixer.setBounds (libraryMax ? mixCol : mixCol.removeFromTop (420));
                if (! libraryMax) { mixCol.removeFromTop (8); buttons.setBounds (mixCol); }
            }
            else mixer.setBounds (mixCol);
            spokes.setVisible (spokesOpen);
            if (libraryMax)     // bibliotheque ouverte : elle prend la place des platines, le mixer passe a droite (LOAD A / B, LIBRARY pour refermer)
            {
                auto area = b.withWidth (b.getWidth() - mw - 8);
                if (spokesOpen)  // SPOKES : panneau en haut, bibliotheque dessous pour y prendre les sons
                {
                    spokes.setBounds (area.removeFromTop (juce::jmax (420, area.getHeight() * 68 / 100)));
                    area.removeFromTop (8);
                }
                library.setBounds (area);
            }
            return;
        }

        spokes.setVisible (false);
        deckA.setVisible (! libraryMax); deckB.setVisible (! libraryMax); mixer.setVisible (! libraryMax);
        if (! libraryMax)
        {
            auto mid = b.removeFromTop (390);
            deckA.setBounds (mid.removeFromLeft (590));
            deckB.setBounds (mid.removeFromRight (590));
            mixer.setBounds (mid.reduced (10, 0));
            b.removeFromTop (10);
        }
        library.setBounds (b);
    }

    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu()) showMenu(); }

    void showMenu();
    juce::PopupMenu buildMenu();

private:
    SpinProcessor& proc;
    int themeInit;
    SpinLook look;
    TopBar top;
    WaveLane laneA, laneB;
    DeckPanel deckA, deckB;
    MixerPanel mixer;
    ButtonsPanel buttons;
    LibraryPanel library;
    SpokesPanel spokes;
    DialEditor dialEd;
    bool libraryMax = false, spokesOpen = false;

public:
    // double-clic sur une platine : editeur du disque SPOKES par-dessus toute la fenetre
    void openDialEditor (int d) { dialEd.setBounds (getLocalBounds()); dialEd.open (d); }
    void dialSelect (int l, int k) { dialEd.selectSound (l, k); }
    bool spokesKey (const juce::KeyPress& k) { return spokesOpen && (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && spokes.deleteSelected(); }
};

//==============================================================================
// menu : controleur, crossfader, jog, taille de la fenetre (comme les autres plugins NINE HANDS | DSP)
static bool isDefaultSize (const SpinEditor* ed)
{
    return ed != nullptr && std::abs ((float) ed->getWidth() / (float) kRefW - kDefaultScale) < 0.02f;
}

static juce::String spinAssign (SpinProcessor& p, int param)
{
    for (int i = 0; i < 128; ++i) if (p.ccMap[i].load() == param) return "CC " + juce::String (i);
    return "Not Assigned";
}

// menu d'une commande (tronc commun) : en-tete, MIDI Learn, Clear MIDI, Cancel MIDI learn
static juce::PopupMenu spinControlMenu (SpinProcessor& p, int param)
{
    juce::PopupMenu m;
    const juce::String name (spin::kParamNames[param]);
    const auto a = spinAssign (p, param);
    spinMenuHeader (m, NineHandsMenu::icoKnob, col::deckA, name, "MIDI: " + a);
    m.addItem (1000 + param, "MIDI Learn: " + name, true, p.learnTarget.load() == param);
    m.addItem (1100 + param, "Clear MIDI: " + name, a != "Not Assigned");
    m.addItem (1200, "Cancel MIDI Learn", p.learnTarget.load() >= 0);
    return m;
}

static bool spinHandleLearn (int r, SpinProcessor& p)
{
    if (r >= 1000 && r < 1000 + spin::numParams) { p.learnTarget = p.learnTarget.load() == r - 1000 ? -1 : r - 1000; return true; }
    if (r >= 1100 && r < 1100 + spin::numParams) { for (auto& x : p.ccMap) if (x.load() == r - 1100) x = -1; return true; }
    if (r == 1200) { p.learnTarget = -1; return true; }
    return false;
}

juce::PopupMenu SpinContent::buildMenu()
{
    auto* ed = findParentComponentOfClass<SpinEditor>();
    if (ed == nullptr) ed = dynamic_cast<SpinEditor*> (getParentComponent());
    juce::PopupMenu m, ctl, jog, size, defSizes;
    spinMenuHeader (m, NineHandsMenu::icoPedal, col::deckA, "Spindeck", "DJ decks  v" JucePlugin_VersionString);
    m.addItem (16, "Choose Music Folder...");
    m.addSeparator();
    ctl.addItem (10, "ION Discover DJ", true, proc.controller.load() == 0);
    ctl.addItem (11, "None (MIDI Learn Only)", true, proc.controller.load() == 1);
    m.addSubMenu ("Controller", ctl);
    m.addItem (12, "Invert Crossfader", true, proc.invertXf.load());
    const char* sens[4] = { "25 %", "50 %  (default)", "75 %", "100 %" };
    for (int i = 0; i < 4; ++i) jog.addItem (40 + i, sens[i], true, proc.jogSens.load() == i);
    m.addSubMenu ("Scratch Sensitivity", jog);
    m.addItem (15, "Refresh Controller LEDs");
    juce::PopupMenu pout;
    pout.addItem (50, "Master (Mixed In)", true, proc.previewOutput.load() == 0);
    pout.addItem (51, "Outputs 3-4 (Preview Bus)", true, proc.previewOutput.load() == 1);
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    if (standalone)     // application autonome : carte son et MIDI choisis ici ; la pre-ecoute est melangee au master
        m.addItem (18, "Audio / MIDI Settings...");
        if (standalone) m.addItem (19, "Check For Updates...");
    else
    {
        m.addSubMenu ("Preview Output", pout);
        m.addItem (17, "Reaper Setup Help");
    }
    m.addSeparator();

    // MIDI (tronc commun ; pas de footswitch ni de presets usine sur Spindeck)
    juce::PopupMenu midi;
    const int nCur = proc.mappingCount(), nDef = proc.defaultMappingCount();
    midi.addSectionHeader ("MIDI Learn");
    for (int i = 0; i < spin::numParams; ++i)
        midi.addItem (1000 + i, juce::String ("Learn: ") + spin::kParamNames[i] + "  (" + spinAssign (proc, i) + ")", true, proc.learnTarget.load() == i);
    midi.addSeparator();
    midi.addItem (1200, "Cancel MIDI Learn", proc.learnTarget.load() >= 0);
    midi.addItem (72, "Clear All MIDI Assignments", nCur > 0);
    midi.addSeparator();
    midi.addItem (70, "Save Assignments As Default (Every New Project)", nCur > 0);
    midi.addItem (71, "Load Default Assignments", nDef > 0);
    midi.addItem (73, "Delete Default Assignments", nDef > 0);
    m.addSubMenu ("MIDI", midi);
    m.addSeparator();

    juce::PopupMenu skins;
    const char* skinNames[4] = { "Midnight", "Neon Club", "Amber Mono", "Pro Red / Blue" };
    for (int i = 0; i < 4; ++i) skins.addItem (30 + i, skinNames[i], true, proc.theme.load() == i);
    m.addSubMenu ("Skin", skins);

    const int cur = ed != nullptr ? ed->getScaleIndex() : -1;
    const int def = WigaWindowSize::defaultIndex (SpinProcessor::settingsName(), SpinEditor::numSizes);
    const char* names[SpinEditor::numSizes] = { "100 %", "125 %", "150 %" };
    const int ids[SpinEditor::numSizes] = { 104, 102, 103 };
    for (int i = 0; i < SpinEditor::numSizes; ++i)
    {
        size.addItem (ids[i], juce::String (names[i]) + (i == def ? "  (Default)" : ""), true, i == 0 ? isDefaultSize (ed) : cur == i);
        defSizes.addItem (120 + i, names[i], true, i == def);
    }
    size.addSeparator();
    size.addSubMenu ("Default Size", defSizes);
    m.addSubMenu ("Plugin Size", size, ed == nullptr || ! ed->isFullScreen());
    if (proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone)   // application autonome : bouton Agrandir de la fenetre
        m.addItem (60, "Full Screen", ed != nullptr, ed != nullptr && ed->isFullScreen());

    juce::PopupMenu colM, glowM;
    colM.addItem (80, "Deck A Colour...");
    colM.addItem (81, "Deck B Colour...");
    colM.addItem (82, "Strobe Light Colour...");
    const char* glowNames[4] = { "Off", "Low", "Medium (design)", "High" };
    const float glowVals[4] = { 0.0f, 0.5f, 1.0f, 1.6f };
    for (int i = 0; i < 4; ++i) glowM.addItem (83 + i, glowNames[i], true, std::abs (col::glowScale - glowVals[i]) < 0.01f);
    colM.addSubMenu ("Glow", glowM);
    colM.addSeparator();
    colM.addItem (87, "Reset Colours To The Skin");
    m.addSubMenu ("Glow Intensity & Colours", colM);
    return m;
}

void SpinContent::showMenu()
{
    auto m = buildMenu();
    juce::Component::SafePointer<SpinContent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        if (spinHandleLearn (r, p)) return;
        auto saveSetting = [] (const char* key, int v)
        {
            NineHandsSettings::setInt (WigaWindowSize::file (SpinProcessor::settingsName()), key, v);
        };
        auto* e = safe->findParentComponentOfClass<SpinEditor>();
        switch (r)
        {
            case 10: case 11: p.controller = r - 10; saveSetting ("controller", r - 10); break;
            case 12: p.invertXf = ! p.invertXf.load(); saveSetting ("invertXf", p.invertXf.load() ? 1 : 0); break;
            case 40: case 41: case 42: case 43: p.jogSens = r - 40; saveSetting ("jogSens", r - 40); break;
            case 50: case 51: p.previewOutput = r - 50; saveSetting ("previewOutput", r - 50); break;
            case 70: p.saveDefaultMapping(); break;
            case 71: p.loadDefaultMapping(); break;
            case 72: for (auto& c : p.ccMap) c = -1; break;
            case 73: p.clearDefaultMapping(); break;
            case 60: if (e) e->toggleFullScreen(); break;
            case 15: p.refreshLeds(); break;
            case 16: safe->library.chooseFolder(); break;
            case 18:
               #if JucePlugin_Build_Standalone
                if (auto* h = juce::StandalonePluginHolder::getInstance()) h->showAudioSettingsDialog();
               #endif
                break;
            case 19: if (spinCheckForUpdates) spinCheckForUpdates (true); break;   // application autonome : mise a jour GitHub
            case 17:
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Spindeck in Reaper",
                    "1. Insert Spindeck on a track (it is an instrument).\n"
                    "2. Record-arm the track and turn record monitoring ON.\n"
                    "3. Track input: MIDI > ION Discover DJ > All channels.\n"
                    "4. For the controller LEDs: track Routing > MIDI Hardware Output > ION Discover DJ.\n"
                    "5. For scratching, use an ASIO buffer of 128 or 256 samples.\n\n"
                    "Music folder: FOLDER button above the track list.");
                break;
            case 80: case 81: case 82: if (e) e->openColourPicker (r - 80); break;
            case 83: case 84: case 85: case 86:
            {
                const float gv[4] = { 0.0f, 0.5f, 1.0f, 1.6f };
                SpinSettings::setGlowAttr (SpinProcessor::settingsName(), "glow", gv[r - 83]);
                if (e) e->rebuildContent();
                break;
            }
            case 87:
                for (const char* k : { "deckAColour", "deckBColour", "strobeColour" }) SpinSettings::setColourAttr (SpinProcessor::settingsName(), k, 0);
                if (e) e->rebuildContent();
                break;
            case 30: case 31: case 32: case 33:
                p.theme = r - 30;
                saveSetting ("skin", r - 30);
                if (e) e->rebuildContent();
                break;
            case 102: if (e) e->setScaleIndex (1); break;
            case 103: if (e) e->setScaleIndex (2); break;
            case 104: if (e) e->setScaleIndex (0); break;
            case 120: case 121: case 122:
                WigaWindowSize::setDefaultIndex (SpinProcessor::settingsName(), r - 120);
                if (e) e->setScaleIndex (-1);
                break;
            default: break;
        }
    });
}

//==============================================================================
SpinEditor::SpinEditor (SpinProcessor& p) : juce::AudioProcessorEditor (&p), proc (p)
{
    if (spinEditorsOpen++ == 0) juce::LookAndFeel::setDefaultLookAndFeel (&spinMenuLnf());   // tous les menus clic droit au design NINE HANDS | DSP
    setOpaque (true);
    content = std::make_unique<SpinContent> (proc);
    addAndMakeVisible (*content);
    setResizable (true, true);
    normalLimits();                                            // proportions fixes dans l'hote, fenetre libre en application autonome
    // plein ecran rouvert une fois la fenetre affichee (dans le DAW seulement) ; l'application autonome s'ouvre toujours
    // dans une fenetre Windows normale (Reduire / Agrandir / Fermer), meme si un ancien reglage avait garde le plein ecran
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone) proc.uiFullScreen = false;
    else if (proc.uiFullScreen) openTicks = 6;
    const int saved = juce::jlimit (-1, 2, proc.uiScaleIdx.load());
    if (saved >= 0) setScaleIndex (saved);
    else            applyScaleIndex (WigaWindowSize::defaultIndex (SpinProcessor::settingsName(), numSizes));
    startTimerHz (30);
}

SpinEditor::~SpinEditor()
{
    stopTimer();
    juce::PopupMenu::dismissAllActiveMenus();
    if (--spinEditorsOpen == 0) juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

void SpinEditor::normalLimits()
{
    const int minW = (int) std::lround (kRefW * kDefaultScale);          // jamais plus petite que la taille par defaut
    const int maxW = 2400;
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        // application autonome : fenetre Windows normale (bords, Agrandir, Aero Snap...) ; l'interface reste centree, fond autour
        getConstrainer()->setFixedAspectRatio (0.0);
        setResizeLimits (minW, (int) std::lround ((double) minW * kH / kW), 7680, 4320);
        return;
    }
    getConstrainer()->setFixedAspectRatio ((double) kW / (double) kH);
    setResizeLimits (minW, (int) std::lround ((double) minW * kH / kW), maxW, (int) std::lround ((double) maxW * kH / kW));
    hostLock.setLimits (minW, (int) std::lround ((double) minW * kH / kW), maxW, (int) std::lround ((double) maxW * kH / kW));
    hostLock.enforce();
}

void SpinEditor::toggleFullScreen()
{
    // application autonome : vrai plein ecran (sans barre de titre ni barre des taches), Echap ou FULL pour en sortir
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        auto* top = getTopLevelComponent();
        if (top == nullptr || top->getPeer() == nullptr) return;
        fullScreen = ! fullScreen;
        if (fullScreen)
        {
            getConstrainer()->setFixedAspectRatio (0.0);
            setResizeLimits (320, 180, 7680, 4320);
            juce::Desktop::getInstance().setKioskModeComponent (top, false);
        }
        else
        {
            juce::Desktop::getInstance().setKioskModeComponent (nullptr);
            normalLimits();
        }
        proc.uiFullScreen = fullScreen;
        return;
    }
    if (! fullScreen)
    {
        savedW = getWidth();
        haveSavedRoot = false;
        if (auto* peer = getPeer())
        {
            juce::Rectangle<int> root, self;
            if (nh::hostWindowRects (peer->getNativeHandle(), root, self)) { savedRootPhys = root.getTopLeft(); haveSavedRoot = true; }
        }
        fullScreen = true;
        fitToScreen();
    }
    else
    {
        fullScreen = false;
        normalLimits();
        const int w = juce::jmax ((int) std::lround (kRefW * kDefaultScale), savedW);
        setSize (w, (int) std::lround ((double) w * kH / kW));
        restoreTicks = haveSavedRoot ? 8 : 0;                  // remet la fenetre ou elle etait, une fois l'hote redimensionne
    }
    proc.uiFullScreen = fullScreen;
}

void SpinEditor::fitToScreen()
{
    auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* d = displays.getDisplayForRect (getScreenBounds());
    if (d == nullptr) d = displays.getPrimaryDisplay();
    if (d == nullptr) return;
    const auto area = d->userArea;                             // ecran sans la barre des taches / le Dock

    // place prise par la fenetre de l'hote autour du plugin (barre de titre, barre des presets de Reaper...)
    int chromeW = 0, chromeH = 72;
    fsCanMove = false;
    if (auto* peer = getPeer())
    {
        juce::Rectangle<int> root, self;
        if (nh::hostWindowRects (peer->getNativeHandle(), root, self))
        {
            const double sc = juce::jmax (0.5, d->scale);
            chromeW = juce::jmax (0, (int) std::lround ((root.getWidth()  - self.getWidth())  / sc));
            chromeH = juce::jmax (0, (int) std::lround ((root.getHeight() - self.getHeight()) / sc));
            fsCanMove = chromeW < 500 && chromeH < 300;        // fenetre FX flottante (jamais la fenetre principale de Reaper)
        }
        // application autonome : le plugin est dans la fenetre elle-meme -> on retire sa barre de titre et ses bords
        if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        {
            chromeW = 0; chromeH = 0;
            if (auto fr = peer->getFrameSizeIfPresent())
            {
                chromeW = fr->getLeftAndRight();
                chromeH = fr->getTopAndBottom();
            }
            else chromeH = 32;
            if (auto* tl = dynamic_cast<juce::ResizableWindow*> (getTopLevelComponent()))
                if (tl->isFullScreen()) tl->setFullScreen (false);   // fenetre agrandie : on la remet en taille libre
            fsCanMove = true;
        }
    }
    const int availW = juce::jmax (320, area.getWidth() - chromeW);
    const int availH = juce::jmax (180, area.getHeight() - chromeH);
    // plein ecran : la fenetre prend tout l'ecran, quelle que soit sa forme ; l'interface garde ses proportions,
    // reste centree et les cotes (ou le haut / bas) sont remplis avec le fond
    const int w = availW, h = availH;
    getConstrainer()->setFixedAspectRatio (0.0);
    setResizeLimits (juce::jmin (640, w), juce::jmin (360, h), juce::jmax (7680, w), juce::jmax (4320, h));
    hostLock.setLimits (juce::jmin (640, w), juce::jmin (360, h), juce::jmax (7680, w), juce::jmax (4320, h));
    hostLock.enforce();
    setSize (w, h);
    fsArea = area;
    placeTicks = fsCanMove ? 8 : 0;
}

// changement de skin : on reconstruit toute l'interface (couleurs, images en cache) apres la fermeture du menu
void SpinEditor::rebuildContent()
{
    juce::Component::SafePointer<SpinEditor> safe (this);
    juce::MessageManager::callAsync ([safe]
    {
        if (safe == nullptr) return;
        safe->removeChildComponent (safe->content.get());
        safe->content = std::make_unique<SpinContent> (safe->proc);
        safe->addAndMakeVisible (*safe->content);
        if (safe->pickerLayer != nullptr) safe->pickerLayer->toFront (false);   // le nuancier reste au-dessus
        safe->resized();
        safe->repaint();
    });
}

// nuancier (meme fenetre que dans Ampire / Octopus) : 0 = platine A, 1 = platine B, 2 = lampe stroboscopique
void SpinEditor::openColourPicker (int which)
{
    static const char* keys[3]   = { "deckAColour", "deckBColour", "strobeColour" };
    static const char* titles[3] = { "Deck A colour", "Deck B colour", "Strobe light colour" };
    which = juce::jlimit (0, 2, which);
    const juce::Colour start = which == 0 ? col::deckA : which == 1 ? col::deckB : col::strobe;
    const float k = juce::jlimit (0.85f, 1.6f, (float) getWidth() / 1100.0f);
    auto picker = std::make_unique<WigaColourPicker> (titles[which], start, k, SpinProcessor::settingsName());
    juce::Component::SafePointer<SpinEditor> sp (this);
    const juce::String key (keys[which]);
    picker->onChange = [sp, key] (juce::Colour c)
    {
        if (sp == nullptr) return;
        SpinSettings::setColourAttr (SpinProcessor::settingsName(), key.toRawUTF8(), c.getARGB());
        sp->colourRebuildTicks = 4;                            // applique quand le curseur s'arrete (~130 ms)
    };
    picker->onCommit = [sp, key] (juce::Colour c)
    {
        if (sp == nullptr) return;
        SpinSettings::setColourAttr (SpinProcessor::settingsName(), key.toRawUTF8(), c.getARGB());
        sp->colourRebuildTicks = 1;
    };
    picker->onDefault = [sp, key]
    {
        if (sp == nullptr) return;
        SpinSettings::setColourAttr (SpinProcessor::settingsName(), key.toRawUTF8(), 0);   // couleur du skin
        sp->colourRebuildTicks = 1;
    };
    const auto nearR = juce::Rectangle<int> (getWidth() - 260, 0, 240, (int) std::lround (52.0 * getWidth() / 1600.0));
    auto layer = std::make_unique<WigaPickerLayer> (std::move (picker), nearR, getLocalBounds());
    pickerLayer = layer.get();
    addAndMakeVisible (layer.release());                       // le calque se detruit lui-meme a la fermeture
}

void SpinEditor::openLabelColourPicker (int deck)
{
    deck = juce::jlimit (0, 1, deck);
    const auto cur = proc.labels[deck].colour;
    const juce::Colour start = cur != 0 ? juce::Colour (cur) : col::deck (deck);
    const float k = juce::jlimit (0.85f, 1.6f, (float) getWidth() / 1100.0f);
    auto picker = std::make_unique<WigaColourPicker> (juce::String ("Label colour  -  deck ") + (deck == 0 ? "A" : "B"), start, k, SpinProcessor::settingsName());
    juce::Component::SafePointer<SpinEditor> sp (this);
    auto set = [sp, deck] (juce::uint32 c) { if (sp == nullptr) return; sp->proc.labels[deck].colour = c; sp->proc.syncLabelToVinyl (deck); ++sp->proc.labelVersion; };
    picker->onChange = [set] (juce::Colour c) { set (c.getARGB() | 0xff000000u); };
    picker->onCommit = [set] (juce::Colour c) { set (c.getARGB() | 0xff000000u); };
    picker->onDefault = [set] { set (0); };
    const auto nearR = juce::Rectangle<int> (getWidth() - 260, 0, 240, (int) std::lround (52.0 * getWidth() / 1600.0));
    auto layer = std::make_unique<WigaPickerLayer> (std::move (picker), nearR, getLocalBounds());
    pickerLayer = layer.get();
    addAndMakeVisible (layer.release());
}

void SpinEditor::askRepaint (juce::Component& c, juce::Rectangle<int> area)
{
    if (repaintAskedMs == 0) repaintAskedMs = juce::Time::getMillisecondCounter();
    c.repaint (area);
}

void SpinEditor::useSoftwareRenderer()
{
    auto* peer = getPeer();
    if (peer == nullptr) return;
   #if JUCE_WINDOWS
    int sw = peer->getAvailableRenderingEngines().indexOf ("Software Renderer");
    if (sw < 0) sw = 0;
    if (peer->getCurrentRenderingEngine() != sw)
        peer->setCurrentRenderingEngine (sw);
   #endif
    if ((void*) peer != lastPeer) { lastPeer = (void*) peer; repaint(); }
    lastRendererCheck = juce::Time::getMillisecondCounter();
}

void SpinEditor::resetRenderer()
{
    lastPeer = nullptr;
    useSoftwareRenderer();
    repaint();
}

void SpinEditor::askRepaint (juce::Component& c)
{
    if (repaintAskedMs == 0) repaintAskedMs = juce::Time::getMillisecondCounter();
    c.repaint();
}

void SpinEditor::timerCallback()
{
    if (proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone      // application autonome : fenetre Windows libre
        && juce::Time::getMillisecondCounter() - lastLockCheck > 1000) { lastLockCheck = juce::Time::getMillisecondCounter(); hostLock.track (*this); }
    const auto now = juce::Time::getMillisecondCounter();
    if ((void*) getPeer() != lastPeer || now - lastRendererCheck >= 1000) useSoftwareRenderer();
    content->tick();
    if (colourRebuildTicks > 0 && --colourRebuildTicks == 0) rebuildContent();

    // fenetre du DAW : la taille par defaut choisie, meme si l'hote en remet une autre a l'ouverture
    if (! fullScreen && openTicks == 0 && restoreTicks == 0 && ! proc.uiFullScreen && proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone)
        sizeKeeper.tick (*this, getWidth(), [this] { return scaleWidth (NineHandsWindow::openIndex (SpinProcessor::settingsName(), proc.uiScaleIdx.load(), numSizes)); },
                         [this] (int) { applyScaleIndex (NineHandsWindow::openIndex (SpinProcessor::settingsName(), proc.uiScaleIdx.load(), numSizes)); });

    // plein ecran : placement de la fenetre de l'hote, suivi de l'ecran (deplacement, resolution)
    if (openTicks > 0 && --openTicks == 0 && ! fullScreen && isShowing()) toggleFullScreen();
    if (auto* peer = getPeer())
    {
        auto& displays = juce::Desktop::getInstance().getDisplays();
        if (placeTicks > 0 && --placeTicks == 0)
        {
            juce::Rectangle<int> root, self;
            if (nh::hostWindowRects (peer->getNativeHandle(), root, self))
            {
                const auto ap = displays.logicalToPhysical (fsArea);
                if (! ap.contains (root))
                    nh::moveHostWindow (peer->getNativeHandle(), ap.getX() + juce::jmax (0, (ap.getWidth() - root.getWidth()) / 2), ap.getY());
            }
        }
        if (restoreTicks > 0 && --restoreTicks == 0 && haveSavedRoot)
            nh::moveHostWindow (peer->getNativeHandle(), savedRootPhys.x, savedRootPhys.y);
        if (fullScreen && placeTicks == 0 && now - lastFsCheck >= 500
            && proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone)
        {
            lastFsCheck = now;
            if (const auto* d = displays.getDisplayForRect (getScreenBounds()))
                if (d->userArea != fsArea) fitToScreen();
        }
    }
    // chien de garde : une demande de dessin non servie depuis 1,5 s -> on relance le rendu
    if (repaintAskedMs != 0 && isShowing() && now - repaintAskedMs > 1500)
    {
        repaintAskedMs = 0;
        resetRenderer();
    }
}

void SpinEditor::paint (juce::Graphics& g)
{
    g.fillAll (col::bg);
    notePainted();
}

void SpinEditor::parentHierarchyChanged()
{
    useSoftwareRenderer();
    if (proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone) hostLock.track (*this);   // verrou : fenetre du DAW seulement
}

bool SpinEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey && fullScreen) { toggleFullScreen(); return true; }
    if (content->spokesKey (k)) return true;
    // SPOKES REL : touches 1-4 = tours 1-4 de la platine A, 7-0 = tours 1-4 de la platine B (comme SpokeBank)
    const auto ch = k.getTextCharacter();
    if (! k.getModifiers().isAnyModifierKeyDown() && ch >= '0' && ch <= '9')
    {
        const int digit = ch - '0';
        int d = -1, turn = 0;
        if (digit >= 1 && digit <= 4) { d = 0; turn = digit - 1; }
        else if (digit >= 7 || digit == 0) { d = 1; turn = digit == 0 ? 3 : digit - 7; }
        if (d >= 0 && proc.isSpokeTrack (d)) { proc.post (d, spin::cmdLaneSet, turn); return true; }
    }
    return false;
}

void SpinEditor::visibilityChanged()
{
    useSoftwareRenderer();
    if (isShowing()) repaint();
}

void SpinEditor::resized()
{
    // interface a l'echelle, centree ; le reste de la fenetre (plein ecran sur un ecran d'autres proportions) = fond
    const float s = juce::jmin ((float) getWidth() / (float) kW, (float) getHeight() / (float) kH);
    const float ox = std::floor (((float) getWidth()  - kW * s) * 0.5f);
    const float oy = std::floor (((float) getHeight() - kH * s) * 0.5f);
    content->setTransform (juce::AffineTransform::scale (s).translated (ox, oy));
    content->setBounds (0, 0, kW, kH);           // jamais de setSize ici (boucle avec l'hote a 125 / 150 %)
}

int SpinEditor::getScaleIndex() const
{
    const float s = (float) getWidth() / (float) kRefW;
    for (int i = 1; i < numSizes; ++i) if (std::abs (s - kScales[i]) < 0.02f) return i;
    return -1;
}

void SpinEditor::setScaleIndex (int idx)
{
    if (fullScreen)
    {
        if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone) toggleFullScreen();
        else { fullScreen = false; proc.uiFullScreen = false; normalLimits(); }
    }
    idx = juce::jlimit (-1, numSizes - 1, idx);
    proc.uiScaleIdx = idx;
    applyScaleIndex (idx < 0 ? WigaWindowSize::defaultIndex (SpinProcessor::settingsName(), numSizes) : idx);
}

int SpinEditor::scaleWidth (int idx)
{
    idx = juce::jlimit (0, numSizes - 1, idx);
    return (int) std::lround (kRefW * (idx == 0 ? kDefaultScale : kScales[idx]));
}

void SpinEditor::applyScaleIndex (int idx)
{
    const int w = scaleWidth (idx);
    setSize (w, (int) std::lround ((double) w * kH / kW));
    hostLock.enforce();
}

juce::PopupMenu SpinEditor::buildContextMenu (int learnIdx)
{
    return learnIdx >= 0 ? spinControlMenu (proc, learnIdx) : content->buildMenu();
}

void spinOpenDialEditor (juce::Component* from, int deck)
{
    if (auto* c = from->findParentComponentOfClass<SpinContent>()) c->openDialEditor (deck);
}

void spinDialSelect (juce::Component* from, int l, int k)      // outil de rendu : choisir un son dans l'editeur du disque
{
    if (auto* c = from->findParentComponentOfClass<SpinContent>()) c->dialSelect (l, k);
}


// apercu d'un menu clic droit (outil de verification) : en-tete + lignes ("-" = separateur, "*" en tete = coche, "!" = inactif)
juce::Image spinRenderMenuPreview (const juce::String& title, const juce::String& sub, const juce::StringArray& items, int highlight)
{
    auto& lnf = spinMenuLnf();
    const int W = 300, rowH = 32, sepH = 11, headH = 52;
    int H = 14 + headH + sepH;
    for (auto& it : items) H += it == "-" ? sepH : rowH;
    juce::Image img (juce::Image::ARGB, W * 2, H * 2, true);
    juce::Graphics g (img);
    g.addTransform (juce::AffineTransform::scale (2.0f));
    lnf.drawPopupMenuBackground (g, W, H);
    NineHandsMenu::Header hd (lnf.f, NineHandsMenu::icoPreset, juce::Colour (0xffffc23d), title, sub);
    hd.setBounds (7, 7, W - 14, headH);
    { juce::Graphics::ScopedSaveState ss (g); g.setOrigin (7, 7); hd.paint (g); }
    int y = 7 + headH;
    lnf.drawPopupMenuItem (g, { 7, y, W - 14, sepH }, true, false, false, false, false, {}, {}, nullptr, nullptr);
    y += sepH;
    int idx = 0;
    for (auto& it : items)
    {
        if (it == "-") { lnf.drawPopupMenuItem (g, { 7, y, W - 14, sepH }, true, false, false, false, false, {}, {}, nullptr, nullptr); y += sepH; continue; }
        auto t = it; const bool tick = t.startsWith ("*"), off = t.startsWith ("!");
        if (tick || off) t = t.substring (1);
        lnf.drawPopupMenuItem (g, { 7, y, W - 14, rowH }, false, ! off, idx == highlight, tick, false, t, {}, nullptr, nullptr);
        y += rowH; ++idx;
    }
    return img;
}

// nuancier NINE HANDS (couleur d'un son, du centre d'un vinyle...) ouvert au-dessus de toute la fenetre
void spinPickColour (juce::Component* from, const juce::String& title, juce::Colour start, std::function<void (juce::uint32)> set)
{
    if (from == nullptr) return;
    if (auto* e = from->findParentComponentOfClass<SpinEditor>()) e->openColourPicker (title, start, std::move (set));
}

void SpinEditor::openColourPicker (const juce::String& title, juce::Colour start, std::function<void (juce::uint32)> set)
{
    const float k = juce::jlimit (0.85f, 1.6f, (float) getWidth() / 1100.0f);
    auto picker = std::make_unique<WigaColourPicker> (title, start, k, SpinProcessor::settingsName());
    auto fn = std::make_shared<std::function<void (juce::uint32)>> (std::move (set));
    picker->onChange = [fn] (juce::Colour c) { (*fn) (c.getARGB() | 0xff000000u); };
    picker->onCommit = [fn] (juce::Colour c) { (*fn) (c.getARGB() | 0xff000000u); };
    picker->onDefault = [fn] { (*fn) (0); };
    const auto nearR = juce::Rectangle<int> (getWidth() - 260, 0, 240, (int) std::lround (52.0 * getWidth() / 1600.0));
    auto layer = std::make_unique<WigaPickerLayer> (std::move (picker), nearR, getLocalBounds());
    pickerLayer = layer.get();
    addAndMakeVisible (layer.release());
}

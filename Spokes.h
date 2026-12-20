#pragma once
// Spindeck (NINE HANDS | DSP) - SPOKES : outils de scratch et routines de battle, sur le principe de SpokeBank.
//
// Un tour de disque (33 1/3 tr/min = 1,8 s) est coupe en parts egales, les rayons (2 a 24). Chaque son est pose
// sur un rayon et demarre pile dessus ; un son long couvre plusieurs rayons.
//  - ABS : chaque anneau rejoue un seul tour en boucle, comme un disque skipless (sillon ferme) : un son est
//          toujours au meme endroit du disque. 1 a 15 anneaux, passage d'un anneau a l'autre par RING < / >.
//  - REL : les sons se suivent sur une bande, un bloc par tour (routine de battle), saut aux tours 1-8.
// La construction donne une piste chargee sur la platine, un .wav (pour un DVS) et la carte imprimable (.png).
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_dsp/juce_dsp.h>
#include "Track.h"

namespace spin
{
    constexpr double kTurnSec = 1.8;                  // 60 / 33,333 tr/min
    constexpr double kSpokeRate = 44100.0;            // frequence des pistes construites
    constexpr int kMaxSpokes = 24, kMaxRings = 15, kMaxTurns = 32;

    struct SpokeSlot
    {
        int lane = 0, spoke = 0;                      // anneau (ABS) ou tour (REL), rayon
        juce::String path;
        float gainDb = 0.0f;
        float lengthSpokes = 0.0f;                    // longueur voulue en rayons (0 = longueur du son) : plus court = coupe, plus long = etire
        bool stretch = false;                         // etire / compresse toujours (la hauteur suit, comme un disque accelere ou ralenti)
        double startSec = 0.0, endSec = 0.0;          // morceau choisi dans le fichier (chop) ; 0 / 0 = tout le fichier
        juce::String label;                           // nom affiche (vide = nom du fichier)
        int stems = 0;                                // separation grossiere : 1 = voix coupee, 2 = instruments coupes, 4 = basses coupees
        juce::uint32 colour = 0;                      // couleur choisie pour reperer le son sur le vinyle (0 = automatique)
        bool isChop() const { return endSec > startSec; }
    };

    // pad : un morceau coupe dans un long fichier (ou un son entier), pret a poser sur un rayon
    struct SpokePad
    {
        juce::String path, label;
        double startSec = 0.0, endSec = 0.0;
        int stems = 0;
        juce::uint32 colour = 0;                      // 0 = automatique
    };
    // couleur d'un son pour l'affichage : indice de la palette automatique, ou couleur choisie (bit 24 + RVB)
    inline int displayColour (juce::uint32 chosen, int autoIndex) { return chosen != 0 ? (int) (0x1000000u | (chosen & 0xffffffu)) : autoIndex; }
    constexpr int kPadBanks = 4;                      // banques A, B, C, D (gardees avec le projet)

    struct SpokeProject
    {
        int mode = 0;                                 // 0 = ABS, 1 = REL
        int spokes = 12;
        int lanes = 6;                                // anneaux (ABS) ou tours (REL) : 6 par vinyle par defaut
        int offsetDeg = 30;                           // decalage de depart (aligne la carte sur la platine)
        int master = 0;                               // 0 = off, 1 = Dynamic -18, 2 = Standard -14, 3 = Loud -10 LUFS
        bool trimSilence = true;                      // chaque son demarre pile sur son rayon
        juce::String name;                            // nom du vinyle (ecrit au centre)
        juce::uint32 labelColour = 0;                 // couleur du centre (0 = couleur de la platine)
        juce::String labelImage;                      // image du centre (vide = aucune)
        std::vector<SpokeSlot> slots;
        std::vector<SpokePad> pads[kPadBanks];
        void placePad (int lane, int spoke, const SpokePad& p);

        const SpokeSlot* find (int lane, int spoke) const;
        void set (int lane, int spoke, const juce::String& path);
        void clear (int lane, int spoke);
        void setGain (int lane, int spoke, float db);
        void setChop (int lane, int spoke, const juce::String& path, double startSec, double endSec, const juce::String& label);
        void setLength (int lane, int spoke, float spokesLen, bool stretch);
        bool move (int fromLane, int fromSpoke, int toLane, int toSpoke, bool copy);   // case occupee : les deux sons s'echangent
        void dropOutside();                           // retire les sons hors de la grille (apres -anneaux / -rayons)
        int  used() const { return (int) slots.size(); }

        juce::ValueTree toTree() const;
        static SpokeProject fromTree (const juce::ValueTree& v);
        static float targetLufs (int master);         // 0 si off
    };

    struct SpokeResult
    {
        juce::AudioBuffer<float> audio;               // une piste stereo a kSpokeRate
        TrackPtr track;
        juce::String report, error;
        float lufs = -100.0f, truePeakDb = -100.0f;
    };

    // Decode les sons, construit la piste, masterise si demande. Thread de fond.
    void buildSpokes (const SpokeProject& p, juce::AudioFormatManager& fm, SpokeResult& out,
                      const std::function<bool()>& shouldExit);

    // .wav pour un DVS : ABS = chaque anneau repete `repeats` tours ; REL = la bande telle quelle
    bool exportSpokesWav (const SpokeProject& p, const SpokeResult& r, const juce::File& wav, int repeats = 16);

    float measureLufs (const juce::AudioBuffer<float>& b, double sr);

    // separation grossiere en trois parts (basses < 150 Hz, voix = centre 250 Hz - 4 kHz, instruments = le reste) ;
    // les trois parts additionnees redonnent exactement le son d'origine. C'est une approximation, pas une vraie separation.
    struct StemSplitter
    {
        void prepare (double sr);
        void reset();
        void process (float& l, float& r, int muteMask) noexcept;   // 1 voix, 2 instruments, 4 basses
    private:
        // filtres Linkwitz-Riley : les bandes additionnees redonnent le meme niveau partout
        juce::dsp::LinkwitzRileyFilter<float> x150, x250, x4k;
    };
    void applyStems (juce::AudioBuffer<float>& b, double sr, int muteMask);

    // decoupe automatique : debuts des sons (attaques) trouves dans la courbe de crete (une valeur par `hopSec`)
    std::vector<double> autoCutOnsets (const std::vector<float>& peaks, double hopSec);
    float truePeakDb (const juce::AudioBuffer<float>& b);

    // nom court d'un son pour la carte
    juce::String spokeLabel (const juce::String& path);
    juce::String slotLabel (const SpokeSlot& s);

    // fichier de vinyle SPOKES (.spokes) : enregistrer / rouvrir plus tard
    bool saveSpokesFile (const SpokeProject& p, const juce::File& f);
    bool loadSpokesFile (SpokeProject& p, const juce::File& f);
}

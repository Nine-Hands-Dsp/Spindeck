#pragma once
// Spindeck (NINE HANDS | DSP) - logiciel DJ 2 platines dans un VST3 instrument, pilote par l'ION Discover DJ.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <mutex>
#include <map>
#include "Track.h"
#include "Spokes.h"

namespace spin
{
    // ---------------------------------------------------------------- commandes interface -> audio
    enum CmdType
    {
        cmdPlay, cmdCueDown, cmdCueUp, cmdSync, cmdRevDown, cmdRevUp,
        cmdPitchDown, cmdPitchUp, cmdPitchRelease, cmdPitchReset,
        cmdSeekNorm, cmdTouchDown, cmdTouchUp, cmdTicks, cmdNudge, cmdScratchMode, cmdEject,
        cmdLaneStep, cmdLaneSet,                                  // SPOKES : anneau / tour suivant ou precedent, tour n
        cmdLaneDrop                                               // SPOKES : bras pose sur l'anneau / le tour n, au meme angle
    };
    struct Cmd { int deck = 0; int type = 0; double value = 0; };

    // parametres (index fixes, ids sans espace)
    enum ParamIndex
    {
        pVolA, pVolB, pHiA, pHiB, pMidA, pMidB, pLowA, pLowB, pFiltA, pFiltB,
        pPitchA, pPitchB, pRangeA, pRangeB, pXf, pMaster, pXfCurve, numParams
    };
    extern const char* const kParamIds[numParams];
    extern const char* const kParamNames[numParams];
    inline int deckParam (int base, int deck) { return base + deck; }   // pVolA + 1 = pVolB, etc.

    // ce que l'interface lit de l'audio (atomiques uniquement)
    struct DeckView
    {
        std::atomic<double> pos { 0 }, cue { 0 }, speed { 0 };
        std::atomic<float>  rate { 1 }, level { 0 };
        std::atomic<bool>   playing { false }, scratching { false }, reverse { false }, cueHeld { false };
        std::atomic<int>    appliedGen { 0 };
        std::atomic<int>    lane { 0 };                         // SPOKES : anneau (ABS) ou tour (REL) sous la tete
    };

    // une entree de la bibliotheque
    struct LibEntry
    {
        juce::File file;
        juce::String artist, title, format, folder;
        float bpm = 0;
    };
}

class SpinProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    SpinProcessor();
    ~SpinProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    std::atomic<float>* raw[spin::numParams] {};   // avant apvts : lu par le texte de la vitesse
    juce::AudioProcessorValueTreeState apvts;

    // ---------------------------------------------------------------- interface (thread de messages)
    void post (int deck, int type, double value = 0);
    void loadFile (int deck, const juce::File& f);
    void loadSelected (int deck);
    juce::String deckStatus (int deck) const;                  // "Chargement…", erreur, ou vide
    bool isLoading (int deck) const { return loading[(size_t) deck]; }
    spin::TrackPtr track (int deck) const { return current[(size_t) deck]; }

    // SPOKES (outils de scratch facon SpokeBank) : un projet par platine, construit en fond puis charge comme une piste
    spin::SpokeProject spokes[2];
    std::atomic<int> spokesDeck { 0 };                         // platine editee dans le panneau SPOKES
    std::atomic<bool> spokesToggle { false };                  // panneau SPOKES ouvert
    // etiquette du vinyle (rond central) : textes, couleur, image importee ; gardee avec le projet
    struct LabelStyle
    {
        juce::String title { "SPINDECK" }, sub { "NINE HANDS | DSP" }, side, rpm { "33 1/3 RPM" };   // side vide = SIDE A / SIDE B
        juce::uint32 colour = 0;                                // 0 = couleur de la platine
        juce::String image;                                     // image importee (chemin), vide = papier
        bool hideText = false;
    };
    LabelStyle labels[2];
    std::atomic<int> labelVersion { 0 };
    // etiquette du centre <-> vinyle SPOKES : le vinyle garde son nom, sa couleur de centre et son image
    void applyVinylLabel (int d)
    {
        d = juce::jlimit (0, 1, d);
        const auto& p = spokes[d];
        if (p.name.isEmpty() && p.labelColour == 0 && p.labelImage.isEmpty()) return;     // ancien vinyle : l'etiquette ne change pas
        if (p.name.isNotEmpty()) labels[d].title = p.name;
        labels[d].colour = p.labelColour;
        labels[d].image = p.labelImage;
        ++labelVersion;
    }
    void syncLabelToVinyl (int d)
    {
        d = juce::jlimit (0, 1, d);
        if (! isSpokeTrack (d)) return;
        spokes[d].name = labels[d].title; spokes[d].labelColour = labels[d].colour; spokes[d].labelImage = labels[d].image;
    }
    juce::String vinylFile[2];                                 // vinyle .spokes charge depuis une banque (case allumee)                       // change a chaque modification (les platines redessinent)
    juce::File chopSource;                                     // fichier complet ouvert dans le decoupeur (garde avec le projet)
    std::atomic<int> previewStems { 0 };                       // pre-ecoute du decoupeur : 1 voix, 2 instruments, 4 basses coupes
    void buildSpokes (int deck, bool keepPlaying = false);    // keepPlaying : reglage sur le disque, la platine continue
    bool isSpokeTrack (int deck) const { return current[(size_t) deck] != nullptr && current[(size_t) deck]->spokeMode > 0; }
    std::shared_ptr<spin::SpokeResult> spokeResult (int deck) const { return lastSpoke[(size_t) deck]; }
    juce::String spokeReport (int deck) const { return lastSpoke[(size_t) deck] ? lastSpoke[(size_t) deck]->report : juce::String(); }
    juce::AudioFormatManager& audioFormats() { return formats; }
    spin::DeckView view[2];
    std::atomic<float> masterLevelL { 0 }, masterLevelR { 0 };
    std::atomic<bool> scratchMode { false };
    void refreshLeds() { ledRefresh = true; }
    std::atomic<int>  midiActivity { 0 };                      // incremente a chaque message recu

    // bibliotheque
    void setLibraryFolder (const juce::File& dir);
    juce::File getLibraryFolder() const { return libraryFolder; }
    void rescanLibrary();
    bool isScanning() const { return scanning.load(); }
    std::vector<spin::LibEntry> library;                       // message thread
    std::vector<int> visible;                                  // indices filtres
    juce::String filter;
    void setFilter (const juce::String& f);
    int selected = -1;                                         // index dans visible
    int libraryVersion = 0;                                    // change a chaque modification
    std::atomic<bool> libraryToggle { false };                 // bouton bibliotheque de la platine

    // pre-ecoute de la bibliotheque (lecture en continu depuis le disque, sans analyse)
    void startPreview (const juce::File& f);
    void stopPreview();
    void togglePreviewSelected();
    void seekPreview (double norm);
    void previewRegion (const juce::File& f, double startSec, double endSec);   // ecoute d'un chop (SPOKES)
    bool isPreviewing() const { return previewActive; }
    juce::File previewFile() const { return previewPath; }
    std::atomic<double> previewPosSec { 0 }, previewLenSec { 0 };
    std::atomic<bool>   previewPlaying { false };
    std::atomic<float>  previewVolume { 0.7f };
    std::atomic<int>    previewOutput { 0 };                   // 0 = melangee au master, 1 = sorties 3-4 (bus Preview)
    std::atomic<float>  previewLevel { 0 };

    // reglages
    std::atomic<int>  controller { 0 };                        // 0 = ION Discover DJ, 1 = aucun (MIDI Learn seul)
    std::atomic<bool> invertXf { true };                       // l'ION Discover DJ envoie son crossfader a l'envers
    std::atomic<int>  jogSens { 1 };                           // sensibilite du jog de la platine : 25 / 50 / 75 / 100 %
    std::atomic<int>  theme { 0 };                             // design de l'interface
    std::atomic<int>  learnTarget { -1 };                      // parametre en attente de MIDI Learn
    std::atomic<int>  ccMap[128];                              // CC appris -> parametre (-1)

    // MIDI Learn par defaut (fichier de reglages commun) : rappele a chaque nouvelle ouverture du plugin
    juce::String mappingToString() const;
    void mappingFromString (const juce::String&);
    int  mappingCount() const;
    void saveDefaultMapping();
    void loadDefaultMapping();
    void clearDefaultMapping();
    int  defaultMappingCount() const;
    std::atomic<int> uiScaleIdx { -1 };      // taille choisie au menu de cette instance (-1 = taille par defaut), pas enregistree avec le projet
    bool uiFullScreen = false;                                 // plein ecran memorise avec le projet

    static juce::String settingsName() { return "Spindeck"; }

private:
    void timerCallback() override;
    void handleMidi (const juce::MidiMessage& m);
    void setParamFromAudio (int idx, float v01);
    float paramValue (int idx) const;                          // valeur 0..1 (en attente comprise)
    void applyCmd (const spin::Cmd& c);
    void renderDecks (float* outL, float* outR, int start, int n);
    void doSync (int deck);
    void jumpTo (int deck, double pos, bool stop);
    void sendLeds (juce::MidiBuffer& out);
    void publishLoaded();
    void rebuildVisible();
    void loadLibraryCache();
    void saveLibraryCache();

    // ---------------------------------------------------------------- parametres
    juce::RangedAudioParameter* params[spin::numParams] {};
    // valeurs ecrites par le thread audio, transmises a l'hote par le timer (jamais d'appel hote en audio)
    std::atomic<float> pendingValue[spin::numParams];
    std::atomic<juce::uint32> pendingSeq[spin::numParams];     // incremente a chaque ecriture audio
    std::atomic<juce::uint32> appliedSeq[spin::numParams];     // derniere ecriture transmise a l'hote

    // ---------------------------------------------------------------- file de commandes
    juce::AbstractFifo fifo { 512 };
    std::array<spin::Cmd, 512> cmds;
    std::mutex postLock;                                       // plusieurs ecrivains cote messages seulement

    // ---------------------------------------------------------------- etat des platines (thread audio)
    struct Deck
    {
        spin::Track* t = nullptr;
        double pos = 0, speed = 0, cue = 0;
        bool playing = false, cueHeld = false, playDuringCue = false, reverse = false;
        bool touched = false, scratch = false, mouseScratch = false;
        int search = 0;                                        // jog a l'arret : deplacement audible (echantillons restants)
        double target = 0, vel = 0;                            // ressort du scratch (images, images/echantillon)
        double nudge = 0;
        int pitchDir = 0, pitchHold = 0;
        int lane = 0;                                          // SPOKES ABS : anneau joue (sillon ferme)
        double fadeShift = 0;                                  // saut relatif (changement d'anneau sans perdre la phase)
        int fade = 0; double fadeTarget = -1; bool fadeStop = false;   // saut sans clic
        float gainEnv = 1.0f;
        float motionEnv = 0.0f;                                // silence quand le disque est immobile
        float dcX[2] {}, dcY[2] {};                            // coupe-continu
        juce::dsp::LinkwitzRileyFilter<float> xLow, xHigh;    // 250 Hz / 2,5 kHz
        juce::dsp::StateVariableTPTFilter<float> filt;
        int filtMode = 0;
        juce::SmoothedValue<float> gVol, gHi, gMid, gLow, gXf, filtCut;
        float peak = 0;
    } deck[2];

    std::atomic<spin::Track*> pendingTrack[2] { { nullptr }, { nullptr } };
    std::atomic<int> requestedGen[2] { { 0 }, { 0 } };
    double hostRate = 44100.0;
    juce::SmoothedValue<float> gMaster;
    float limGain = 1.0f;
    int ledState[16] {};
    std::atomic<bool> ledRefresh { true };
    int pitchRepeatDelay = 0, pitchRepeatEvery = 0;

    // ---------------------------------------------------------------- chargement (thread de fond)
    juce::AudioFormatManager formats;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("Spindeck loader") };
    std::mutex loadLock;
    spin::TrackPtr loadedResult[2];
    juce::String loadedError[2];
    int loadedGen[2] {}, loadGen[2] {};
    bool loadedReady[2] {};
    bool loading[2] {};
    juce::String status[2];
    spin::TrackPtr current[2];
    std::shared_ptr<spin::SpokeResult> lastSpoke[2], spokeBuilt[2];
    std::vector<spin::TrackPtr> held[2];                        // pistes encore utilisables par l'audio
    double restoreCue[2] { -1, -1 };
    int trackIdCounter = 0;
    std::atomic<int> loadRequest[2] { { 0 }, { 0 } };          // boutons LOAD de la platine
    std::atomic<int> browseDelta { 0 };                        // encodeur BROWSE

    // bibliotheque
    juce::File libraryFolder;
    std::atomic<bool> scanning { false };
    std::mutex scanLock;
    std::vector<spin::LibEntry> scanResult;
    bool scanReady = false;
    std::map<juce::String, float> bpmCache;
    bool bpmCacheDirty = false;
    int cacheSaveCountdown = 0;

    // pre-ecoute : lecteur cree sur le thread de messages, transmis au thread audio par pointeur atomique
    struct Preview
    {
        std::unique_ptr<juce::AudioFormatReader> reader;     // BufferingAudioReader (lit en avance sur previewThread)
        double sampleRate = 44100.0;
        juce::int64 length = 0;
        int id = 0;
    };
    juce::TimeSliceThread previewThread { "Spindeck preview" };
    std::vector<std::unique_ptr<Preview>> previewHeld;           // lecteurs encore utilisables par l'audio
    std::atomic<Preview*> pendingPreview { nullptr };
    std::atomic<int> previewAppliedId { 0 };
    std::atomic<bool> previewStopReq { false };
    std::atomic<double> previewStopAtSec { -1.0 };
    spin::StemSplitter pvStems;
    std::atomic<double> previewSeekReq { -1.0 };
    Preview* pv = nullptr;                                      // thread audio
    double pvPos = 0;
    bool pvPlaying = false;
    float pvGain = 0, pvFade = 0;
    juce::AudioBuffer<float> pvScratch;
    int previewIdCounter = 0, previewFollowSel = -2;
    bool previewActive = false;
    juce::File previewPath;
    void renderPreview (juce::AudioBuffer<float>& buffer, int n);

    friend class LoadJob;
    friend class SpokeJob;
    friend class ScanJob;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpinProcessor)
};

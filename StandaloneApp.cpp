// Spindeck (NINE HANDS | DSP) - application autonome (Spindeck.exe / Spindeck.app)
// Remplace l'application standalone par defaut de JUCE (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1) pour :
//  - ouvrir automatiquement toutes les entrees MIDI (la platine ION Discover DJ marche des le lancement,
//    meme branchee apres coup) ;
//  - choisir la sortie MIDI de l'ION Discover DJ au premier lancement (LED de la platine) ;
//  - garder les reglages audio / MIDI dans le dossier NINE HANDS | DSP\Spindeck ;
//  - une fenetre a barre de titre native ; les reglages audio / MIDI sont dans MENU > Audio / MIDI settings.
#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "NineHandsFolder.h"

namespace
{
    // premier lancement : sortie MIDI vers la platine si elle est branchee et qu'aucune sortie n'est choisie
    void pickControllerMidiOutput (juce::AudioDeviceManager& dm)
    {
        if (dm.getDefaultMidiOutputIdentifier().isNotEmpty())
            return;

        for (auto& d : juce::MidiOutput::getAvailableDevices())
        {
            const auto n = d.name.toLowerCase();
            if (n.contains ("discover") || n.contains ("ion"))
            {
                dm.setDefaultMidiOutputDevice (d.identifier);
                return;
            }
        }
    }
}

class SpindeckStandaloneApp final : public juce::JUCEApplication,
                                    private juce::Timer
{
public:
    SpindeckStandaloneApp()
    {
        juce::PropertiesFile::Options o;
        o.applicationName     = "Spindeck-Standalone";
        o.filenameSuffix      = ".settings";
        o.folderName          = nhd::folderName() + juce::File::getSeparatorString() + "Spindeck";
        o.osxLibrarySubFolder = "Application Support";
        props.setStorageParameters (o);
    }

    const juce::String getApplicationName() override       { return "Spindeck"; }
    const juce::String getApplicationVersion() override    { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override             { return false; }   // une seule platine a la fois
    void anotherInstanceStarted (const juce::String&) override
    {
        if (window != nullptr) window->toFront (true);
    }

    void initialise (const juce::String&) override
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            quit();
            return;
        }

        auto holder = std::make_unique<juce::StandalonePluginHolder> (props.getUserSettings(), false,
                                                                      juce::String(), nullptr,
                                                                      juce::Array<juce::StandalonePluginHolder::PluginInOuts>(),
                                                                      true);   // ouvre toutes les entrees MIDI, y compris branchees plus tard

        window = std::make_unique<juce::StandaloneFilterWindow> (getApplicationName(), juce::Colour (0xff0d0f13), std::move (holder));
        window->setUsingNativeTitleBar (true);
        window->setVisible (true);

        startTimer (1500);   // la platine peut etre branchee apres le lancement
    }

    void shutdown() override
    {
        stopTimer();
        window = nullptr;
    }

    void systemRequestedQuit() override
    {
        if (auto* h = juce::StandalonePluginHolder::getInstance())
            h->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            juce::Timer::callAfterDelay (100, []
            {
                if (auto app = juce::JUCEApplicationBase::getInstance())
                    app->systemRequestedQuit();
            });
        }
        else
        {
            quit();
        }
    }

private:
    void timerCallback() override
    {
        if (auto* h = juce::StandalonePluginHolder::getInstance())
        {
            const auto before = h->deviceManager.getDefaultMidiOutputIdentifier();
            pickControllerMidiOutput (h->deviceManager);
            if (before.isEmpty() && h->deviceManager.getDefaultMidiOutputIdentifier().isNotEmpty())
                h->saveAudioDeviceState();
        }
    }

    juce::ApplicationProperties props;
    std::unique_ptr<juce::StandaloneFilterWindow> window;
};

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new SpindeckStandaloneApp(); }

#endif

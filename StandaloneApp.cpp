// Spindeck (NINE HANDS | DSP) - application autonome (Spindeck.exe / Spindeck.app)
// Remplace l'application standalone par defaut de JUCE (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1) pour :
//  - ouvrir automatiquement toutes les entrees MIDI (la platine ION Discover DJ marche des le lancement,
//    meme branchee apres coup) ;
//  - choisir la sortie MIDI de l'ION Discover DJ au premier lancement (LED de la platine) ;
//  - garder les reglages audio / MIDI dans le dossier NINE HANDS | DSP\Spindeck ;
//  - une fenetre a barre de titre native ; les reglages audio / MIDI sont dans MENU > Audio / MIDI settings ;
//  - mise a jour : au lancement (et par MENU > Check for updates), la derniere version publiee sur GitHub est
//    comparee a celle-ci ; si elle est plus recente, Spindeck propose de la telecharger, se ferme, remplace
//    l'application et redemarre tout seul.
#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone && JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "NineHandsFolder.h"
#include <thread>
#if JUCE_WINDOWS
 #include <windows.h>
 #include <shellapi.h>
#else
 #include <unistd.h>
#endif

// appele par le menu de l'editeur (MENU > Check for updates...) ; vide dans le VST3
extern std::function<void (bool)> spinCheckForUpdates;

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

//==============================================================================
// mise a jour depuis les Releases GitHub (Nine-Hands-Dsp/Spindeck)
namespace upd
{
    const char* const kApi = "https://api.github.com/repos/Nine-Hands-Dsp/Spindeck/releases/latest";
   #if JUCE_WINDOWS
    const char* const kAsset = "Spindeck-Standalone-Windows.zip";
   #else
    const char* const kAsset = "Spindeck-Standalone-macOS.zip";
   #endif

    // "1.2.10" > "1.2.9"
    inline bool newer (const juce::String& a, const juce::String& b)
    {
        auto pa = juce::StringArray::fromTokens (a.trimCharactersAtStart ("vV"), ".", ""), pb = juce::StringArray::fromTokens (b.trimCharactersAtStart ("vV"), ".", "");
        for (int i = 0; i < juce::jmax (pa.size(), pb.size()); ++i)
        {
            const int x = pa[i].getIntValue(), y = pb[i].getIntValue();
            if (x != y) return x > y;
        }
        return false;
    }

    // l'application en cours : Spindeck.exe, ou le dossier Spindeck.app sur macOS
    inline juce::File currentApp()
    {
        auto f = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
       #if JUCE_MAC
        while (f.exists() && ! f.hasFileExtension ("app")) f = f.getParentDirectory();
       #endif
        return f;
    }

    // telecharge, decompresse, puis un petit script attend la fermeture de Spindeck, remplace l'application et la relance
    inline bool installAndRestart (const juce::URL& zipUrl, juce::String& error)
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SpindeckUpdate");
        tmp.deleteRecursively();
        tmp.createDirectory();
        auto zip = tmp.getChildFile (kAsset);
        {
            auto in = zipUrl.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                    .withConnectionTimeoutMs (15000).withNumRedirectsToFollow (8));
            if (in == nullptr) { error = "download failed"; return false; }
            juce::FileOutputStream out (zip);
            if (! out.openedOk()) { error = "cannot write " + zip.getFullPathName(); return false; }
            out.writeFromInputStream (*in, -1);
        }
        auto unz = tmp.getChildFile ("new");
        juce::ZipFile zf (zip);
        if (zf.getNumEntries() == 0 || ! zf.uncompressTo (unz).wasOk()) { error = "bad archive"; return false; }

        const auto app = currentApp();
       #if JUCE_WINDOWS
        auto found = unz.findChildFiles (juce::File::findFiles, true, "Spindeck.exe");
        if (found.isEmpty()) { error = "Spindeck.exe not in the archive"; return false; }
        auto bat = tmp.getChildFile ("update.bat");
        const auto pid = juce::String ((int) GetCurrentProcessId());
        bat.replaceWithText ("@echo off\r\n"
                             ":wait\r\n"
                             "tasklist /FI \"PID eq " + pid + "\" | find \"" + pid + "\" >nul && (timeout /t 1 /nobreak >nul & goto wait)\r\n"
                             "copy /Y \"" + found[0].getFullPathName() + "\" \"" + app.getFullPathName() + "\" >nul\r\n"
                             "start \"\" \"" + app.getFullPathName() + "\"\r\n");
        // dossier protege (Program Files) : le script demande les droits administrateur
        const bool needAdmin = ! app.getParentDirectory().hasWriteAccess();
        const auto r = (INT_PTR) ShellExecuteW (nullptr, needAdmin ? L"runas" : L"open", L"cmd.exe",
                                                ("/c \"" + bat.getFullPathName() + "\"").toWideCharPointer(), nullptr, SW_HIDE);
        if (r <= 32) { error = "could not start the updater"; return false; }
        return true;
       #else
        auto found = unz.findChildFiles (juce::File::findDirectories, true, "Spindeck.app");
        if (found.isEmpty()) { error = "Spindeck.app not in the archive"; return false; }
        auto sh = tmp.getChildFile ("update.sh");
        const auto pid = juce::String ((int) getpid());
        sh.replaceWithText ("#!/bin/sh\n"
                            "while kill -0 " + pid + " 2>/dev/null; do sleep 0.5; done\n"
                            "rm -rf \"" + app.getFullPathName() + "\"\n"
                            "ditto \"" + found[0].getFullPathName() + "\" \"" + app.getFullPathName() + "\"\n"
                            "xattr -cr \"" + app.getFullPathName() + "\"\n"
                            "open \"" + app.getFullPathName() + "\"\n");
        sh.setExecutePermission (true);
        juce::ChildProcess cp;
        if (! cp.start (juce::StringArray { "/bin/sh", "-c", "nohup \"" + sh.getFullPathName() + "\" >/dev/null 2>&1 &" })) { error = "could not start the updater"; return false; }
        return true;
       #endif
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
        window->setTitleBarButtonsRequired (juce::DocumentWindow::allButtons, false);   // Reduire / Agrandir / Fermer comme toute fenetre Windows
        window->setUsingNativeTitleBar (true);
        window->setResizable (true, false);
        window->setVisible (true);

        startTimer (1500);   // la platine peut etre branchee apres le lancement

        spinCheckForUpdates = [this] (bool manual) { checkForUpdates (manual); };
        juce::Timer::callAfterDelay (4000, [this] { checkForUpdates (false); });   // verification discrete au lancement
    }

    void shutdown() override
    {
        spinCheckForUpdates = nullptr;
        if (updater.joinable()) updater.detach();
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
    std::thread updater;
    std::atomic<bool> checking { false };

    // interroge GitHub en fond ; le dialogue s'ouvre sur le fil de l'interface
    void checkForUpdates (bool manual)
    {
        if (checking.exchange (true)) return;
        if (updater.joinable()) updater.join();
        updater = std::thread ([this, manual]
        {
            juce::String tag, assetUrl;
            if (auto in = juce::URL (upd::kApi).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                                       .withConnectionTimeoutMs (8000)
                                                                       .withExtraHeaders ("Accept: application/vnd.github+json\r\nUser-Agent: Spindeck")))
            {
                const auto json = juce::JSON::parse (in->readEntireStreamAsString());
                tag = json["tag_name"].toString();
                if (auto* assets = json["assets"].getArray())
                    for (auto& a : *assets)
                        if (a["name"].toString() == upd::kAsset) assetUrl = a["browser_download_url"].toString();
            }
            juce::MessageManager::callAsync ([this, manual, tag, assetUrl]
            {
                checking = false;
                const juce::String cur = JucePlugin_VersionString;
                if (tag.isEmpty())
                {
                    if (manual) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Spindeck", "Could not reach GitHub to check for updates.");
                    return;
                }
                if (! upd::newer (tag, cur) || assetUrl.isEmpty())
                {
                    if (manual) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Spindeck", "Spindeck " + cur + " is up to date.");
                    return;
                }
                juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Spindeck update",
                    "Spindeck " + tag.trimCharactersAtStart ("vV") + " is available (you have " + cur + ").\n\n"
                    "Download it now? Spindeck will close, update itself and start again.",
                    "Update now", "Later", nullptr,
                    juce::ModalCallbackFunction::create ([this, assetUrl] (int ok)
                    {
                        if (ok == 0) return;
                        if (auto* h = juce::StandalonePluginHolder::getInstance()) h->savePluginState();
                        std::thread ([this, assetUrl]                     // telechargement en fond, l'interface reste vivante
                        {
                            juce::String err;
                            const bool ok2 = upd::installAndRestart (juce::URL (assetUrl), err);
                            juce::MessageManager::callAsync ([this, ok2, err]
                            {
                                if (ok2) quit();
                                else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Spindeck", "Update failed: " + err);
                            });
                        }).detach();
                    }));
            });
        });
    }
};

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new SpindeckStandaloneApp(); }

#endif

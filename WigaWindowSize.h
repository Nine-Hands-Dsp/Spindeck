#pragma once
#include <juce_core/juce_core.h>
#include "NineHandsFolder.h"
#include "NineHandsSettings.h"

// NINE HANDS | DSP : reglages du plugin communs a toutes ses fenetres (taille par defaut, Glow, dossier des presets) :
//   Windows : %APPDATA%\Nine Hands DSP\<Plugin>\settings.xml
//   macOS   : ~/Library/Nine Hands DSP/<Plugin>/settings.xml  (userApplicationDataDirectory)
// La taille des fenetres est geree par NineHandsSize.h.
namespace WigaWindowSize
{
    inline juce::File file (const juce::String& plugin)
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile (nhd::folderName()).getChildFile (plugin).getChildFile ("settings.xml");
    }
}

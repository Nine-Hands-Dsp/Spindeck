#pragma once
#include <juce_core/juce_core.h>
#include "NineHandsFolder.h"
#include "NineHandsSettings.h"

// NINE HANDS | DSP : taille par defaut des fenetres du plugin, commune a toutes ses instances
// (choisie par clic droit > Plugin size > Default size).
// Reglage enregistre dans le dossier de l'utilisateur :
//   Windows : %APPDATA%\Nine Hands DSP\<Plugin>\settings.xml
//   macOS   : ~/Library/Nine Hands DSP/<Plugin>/settings.xml  (userApplicationDataDirectory)
// Indice 0 = taille par defaut d'origine (« 60 % »), puis les tailles suivantes du menu.
namespace WigaWindowSize
{
    inline juce::File file (const juce::String& plugin)
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile (nhd::folderName()).getChildFile (plugin).getChildFile ("settings.xml");
    }

    // indice de la taille par defaut (0 si rien n'a ete choisi)
    inline int defaultIndex (const juce::String& plugin, int numSizes)
    {
        return juce::jlimit (0, juce::jmax (0, numSizes - 1), NineHandsSettings::getInt (file (plugin), "defaultSize", 0));
    }

    inline void setDefaultIndex (const juce::String& plugin, int idx)
    {
        NineHandsSettings::setInt (file (plugin), "defaultSize", juce::jmax (0, idx));
    }
}

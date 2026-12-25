#pragma once
#include <juce_core/juce_core.h>
#include "NineHandsFolder.h"
#include "NineHandsSettings.h"

// NINE HANDS | DSP (fichier commun a toutes les pedales, nov. 2026) : reglage « Glow intensity » du clic droit.
// Dose le halo des lumieres (LED, anneau, footswitch eclaire) sur la facade : 25, 50, 75 ou 100 % (defaut) ;
// la lumiere elle-meme reste toujours a fond. Commun a toutes les fenetres du plugin, enregistre a cote de la
// taille par defaut : attribut glowPercent de settings.xml (voir WigaWindowSize.h).
namespace NineHandsGlow
{
    constexpr int numSteps = 4;
    constexpr int steps[numSteps]  = { 25, 50, 75, 100 };
    constexpr int values[numSteps] = { 25, 50, 75, 100 };    // ancien nom, garde pour les pedales qui l'utilisent

    inline int sanitize (int pc)
    {
        int best = 100;
        for (int v : values) if (std::abs (v - pc) < std::abs (best - pc)) best = v;
        return best;
    }

    inline juce::File file (const juce::String& plugin)
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile (nhd::folderName()).getChildFile (plugin).getChildFile ("settings.xml");
    }

    inline int percent (const juce::String& plugin)              { return sanitize (NineHandsSettings::getInt (file (plugin), "glowPercent", 100)); }
    inline void setPercent (const juce::String& plugin, int pc)  { NineHandsSettings::setInt (file (plugin), "glowPercent", sanitize (pc)); }
}

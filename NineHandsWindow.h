#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "WigaWindowSize.h"
#include "NineHandsGlow.h"
#include "NineHandsMenu.h"
#include "NineHandsSize.h"
#include "NineHandsWindowTools.h"

//==============================================================================
// NINE HANDS | DSP : tronc commun des menus clic droit et de la fenetre (fichier commun, nov. 2026).
// Taille des fenetres : voir NineHandsSize.h (taille par defaut du plugin ou de tous les VST, taille propre a une fenetre
// enregistree avec le projet, jamais sous 60 %, jusqu'a 150 % a la souris, proportions fixes).
// Menus : identifiants reserves 7000-7199, et 100000 et plus pour les presets du dossier (aucune pedale ne les utilise).
//==============================================================================
namespace NineHandsWindow
{
    using namespace juce;

    using NineHandsSize::HostLock;
    using NineHandsSize::OwnSize;
    using NineHandsSize::SizeKeeper;

    constexpr int idGlow = 7061, idLatch = 7081, idMomentary = 7082, idProgInfo = 7090;      // 7001-7033 : tailles (NineHandsSize.h)

    // sous-menu « Glow intensity »
    inline PopupMenu glowMenu (int glowPc)
    {
        PopupMenu g;
        for (int i = 0; i < NineHandsGlow::numSteps; ++i)
        {
            const int v = NineHandsGlow::steps[i];
            NineHandsMenu::addItem (g, idGlow + i, String (v) + " %" + (v == 100 ? "  (Default)" : ""), NineHandsMenu::icoGlow, true, glowPc == v);
        }
        return g;
    }

    // renvoie le pourcentage choisi (et l'enregistre pour toutes les fenetres du plugin), 0 sinon
    inline int handleGlow (int r, const String& plugin)
    {
        if (r < idGlow || r >= idGlow + NineHandsGlow::numSteps) return 0;
        const int pc = NineHandsGlow::steps[r - idGlow];
        NineHandsGlow::setPercent (plugin, pc);
        return pc;
    }

    // fin commune du sous-menu MIDI : latching / momentary des footswitchs MIDI, puis rappel Program Change
    inline void addMidiFootswitchMode (PopupMenu& midi, bool latching)
    {
        midi.addItem (idLatch, "MIDI Footswitch Latching (127 = On / 0 = Off)", true, latching);
        midi.addItem (idMomentary, "MIDI Footswitch Momentary (Toggle Each Press)", true, ! latching);
    }
    inline void addProgramChangeInfo (PopupMenu& midi)
    {
        midi.addItem (idProgInfo, "Program Change = Factory Presets", false);
    }
}

#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

// Champ de texte NINE HANDS | DSP : son clic droit (Cut, Copy, Paste, Delete, Select All...) s'ouvre avec le meme
// menu que les autres clics droits du plugin, a la meme taille de fenetre et de police. Le menu d'origine de JUCE
// suivait le zoom de l'interface (il paraissait enorme) et n'avait pas le design des menus du plugin.
struct NineHandsTextField : public juce::TextEditor
{
    using juce::TextEditor::TextEditor;

    // LookAndFeel des menus du plugin (vide : celle du champ)
    std::function<juce::LookAndFeel*()> menuLook;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! (e.mods.isPopupMenu() && isPopupMenuEnabled())) { juce::TextEditor::mouseDown (e); return; }
        if (! hasKeyboardFocus (false)) grabKeyboardFocus();
        juce::PopupMenu m;
        addPopupMenuItems (m, &e);
        auto* l = menuLook ? menuLook() : nullptr;
        m.setLookAndFeel (l != nullptr ? l : &getLookAndFeel());
        juce::Component::SafePointer<NineHandsTextField> sp (this);
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                         [sp] (int r) { if (sp != nullptr && r != 0) sp->performPopupMenuAction (r); });
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! (e.mods.isPopupMenu() && isPopupMenuEnabled())) juce::TextEditor::mouseUp (e);
    }
};

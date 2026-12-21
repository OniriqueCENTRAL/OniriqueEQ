#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include <vector>

namespace onirique
{
/*  ANNULER / RÉTABLIR : l'historique des réglages de l'EQ (bandes, sortie, mode, presets chargés…).

    L'interface regarde les réglages quelques fois par seconde (poll) : dès qu'ils ont changé et ne bougent plus (souris
    relâchée), l'état d'avant entre dans l'historique. Un geste entier (un glisser, un preset, un réglage groupé de
    plusieurs bandes) fait donc un seul pas. 100 pas au plus. L'écoute d'une bande (casque) n'en fait pas partie.
    Gardé par le processeur : fermer et rouvrir la fenêtre ne le perd pas.
*/
class EditHistory
{
public:
    explicit EditHistory (juce::AudioProcessorValueTreeState& s)
    {
        for (auto* p : s.processor.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                if (const auto id = r->getParameterID(); ! (id.startsWith ("peq") && id != ids::peqPower) && id != ids::bypass)      // les réglages d'avant le remaster suivent les nouveaux
                    params.push_back (r);
        committed = last = snapshot();
    }

    /** Fil des messages, quelques fois par seconde. */
    void poll()
    {
        const auto now = snapshot();
        if (now == committed) { last = now; stable = 0; return; }
        if (now != last) { last = now; stable = 0; return; }
        if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;   // encore en train de régler
        if (++stable < 2) return;
        commit (now);
    }

    bool canUndo() const { return ! undo.empty() || snapshot() != committed; }
    bool canRedo() const { return ! redo.empty(); }

    void undoStep()
    {
        if (const auto now = snapshot(); now != committed) commit (now);   // un réglage pas encore rangé : il compte
        if (undo.empty()) return;
        redo.push_back (committed);
        committed = undo.back();
        undo.pop_back();
        apply (committed);
    }

    void redoStep()
    {
        if (const auto now = snapshot(); now != committed) { commit (now); return; }   // un nouveau réglage efface la suite
        if (redo.empty()) return;
        undo.push_back (committed);
        committed = redo.back();
        redo.pop_back();
        apply (committed);
    }

private:
    using State = std::vector<float>;

    State snapshot() const
    {
        State s;
        s.reserve (params.size());
        for (auto* p : params) s.push_back (p->getValue());
        return s;
    }

    void commit (const State& now)
    {
        undo.push_back (committed);
        if (undo.size() > 100) undo.erase (undo.begin());
        redo.clear();
        committed = last = now;
        stable = 0;
    }

    void apply (const State& s)
    {
        for (size_t i = 0; i < params.size() && i < s.size(); ++i)
            if (std::abs (params[i]->getValue() - s[i]) > 1.0e-6f)
            {
                params[i]->beginChangeGesture();
                params[i]->setValueNotifyingHost (s[i]);
                params[i]->endChangeGesture();
            }
        last = s;
        stable = 0;
    }

    std::vector<juce::RangedAudioParameter*> params;
    std::vector<State> undo, redo;
    State committed, last;
    int stable = 0;
};
} // namespace onirique

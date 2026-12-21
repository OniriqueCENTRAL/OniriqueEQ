# ONIRIQUE EQ

EQ 24 bandes sur un seul graphe. Chaque bande peut être fixe, dynamique, spectrale, suivre la note chantée, saturer, et ne
toucher que les transitoires ou le corps du son, en stéréo, Mid, Side, gauche ou droite.

- Formes : Bell, Low / High Shelf, Low / High Cut, Notch, Band Pass, Tilt Shelf, Flat Tilt, All Pass ; 6 à 96 dB/oct et mur.
- Dynamique : Range, seuil automatique ou fixe, Attack, Release, sidechain interne ou externe, zone d'écoute libre.
- Spectral : seules les résonances qui dépassent sont baissées (2048 échantillons de retard).
- Split : transitoires / corps, réglage par type de son (2048 échantillons de retard).
- Suivi de note : harmoniques 1 à 16, décalage, gamme, zone, réponse Precise ou Live.
- Saturation : Warm, Tape, Soft, Crush, avant ou après la bande, Drive, 2x, Compansion ; HQ suréchantillonné.
- Traitement : Zero Latency, Natural Phase, Linear Phase (cinq qualités).

Les projets faits avant le remaster se rouvrent avec le même son : les anciens réglages (« v1 », Source/Parameters.h) restent
tous là et pilotent les bandes 1 à 8 (Source/Legacy.h). Ne jamais retirer ni renuméroter ces paramètres.

## Générer le .vst3 (Windows)
Prérequis : Visual Studio Build Tools 2022 (charge C++), CMake, Git.

    build_windows.bat

Résultat : build\OniriqueEQ_artefacts\Release\VST3\ONIRIQUE EQ.vst3

## Mac
    ./build_mac.sh

Sans Mac : chaque envoi sur main lance `.github/workflows/build.yml`, qui compile Mac (universel, VST3 + AU) et Windows,
puis publie la version dans ONIRIQUE CENTRAL (site et application). Le message du commit devient la note de version.

## Fichiers
- Source/Settings.h     : les réglages (une bande, les réglages communs) et leurs identifiants
- Source/Legacy.h       : d'avant le remaster à maintenant
- Source/Engine/        : le moteur (Shapes, Band, Layers pour le spectral et le split, Pitch, Saturation, Linear, Engine)
- Source/DSP/           : le moteur d'avant, dont les bandes d'origine servent encore aux anciens projets
- Source/ui/            : View (graphe et gestes), Panels (en-tête, fiche), Menus, Glass (verre, licence), Credits (page du logo)
- Source/StockPresets.h : presets d'usine
- License/              : licence ONIRIQUE (vérification)

## Essais
- EngineBench : chaque mode du moteur, mesuré
- EqHost      : golden / verify (anciens projets), vie (sauvegarde, changements en lecture, formats, vraie voix), load
- EqShots     : captures de la fenêtre, gestes au hasard (fuzzN), images par seconde (fps)

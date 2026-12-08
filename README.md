# PLEXIS ODS — amplificateur à lampes (schéma #124, 1984)

Plugin VST3 (Windows), JUCE 8 + CMake, modélisation « white-box » de la tête d'ampli.
Tête seule : pas de baffle ni d'IR.

## État (v0.5.0 — moteur v0.4.0 + Cleaner + Noise Gate)

| Module | État |
|---|---|
| Build CMake + CI GitHub Actions (Windows MSVC, VST3 seulement) | fait |
| Entrées Normal / FET (JFET, 12 V) | fait |
| V1A, tonestack (Rock/Jazz, Bright, Deep, PAB), Volume, V1B | fait |
| Overdrive V2A/V2B, snubbers 270 pF, relais OD | fait |
| Oversampling polyphase demi-bande 2x/4x/8x | fait |
| APVTS complet (y compris paramètres de l'étage de puissance) | fait |
| Étage de puissance : V3 (paire à queue commune, PI Balance), 4x 6L6GC (bias, écrans 470R, 50/100 W), transfo de sortie, contre-réaction + Presence, sag du B+ | fait (`PowerAmp.h`) |
| Interface : façade noire, chicken-heads blancs, mini-switchs chromés, voyants, tiroir INTERNALS (Signal Cleaner & Gate, trimpots, oversampling) | fait (`PluginEditor`, `UI/OdsLookAndFeel.h`) |

## Arborescence

```
PLEXIS-ODS/
├─ CMakeLists.txt
├─ .github/workflows/build.yml
├─ tools/derive_tonestack.py        # dérivation symbolique (sympy) du tonestack
├─ docs/                            # captures de l'interface
├─ Source/
│  ├─ PluginProcessor.h/.cpp        # APVTS + graphe audio
│  ├─ PluginEditor.h/.cpp           # façade
│  ├─ UI/OdsLookAndFeel.h           # chicken-heads, switchs, voyants (vectoriel)
│  ├─ Parameters.h
│  └─ dsp/                          # 100 % indépendant de JUCE
│     ├─ DspCommon.h                # utilitaires, IIR bilinéaire, condensateurs trapézoïdaux
│     ├─ TriodeStage.h              # Koren + courant de grille, solveur nodal implicite
│     ├─ JfetStage.h                # entrée FET
│     ├─ Tonestack.h (+ .inc généré)# tonestack ODS + réseau Volume/Bright/Deep
│     ├─ Oversampler.h
│     ├─ PreampSection.h            # chaîne V1A → tonestack → V1B → OD
│     ├─ SignalTools.h              # Noise Gate + Cleaner (Rumbling / Harsh)
│     ├─ PowerAmp.h                 # V3 + 6L6GC + transfo + NFB + sag
│     └─ AmpEngine.h
├─ tools/EditorSnapshot.cpp         # rend l'interface en PNG (option ODS_BUILD_SNAPSHOT)
└─ Tests/DspTests.cpp               # signaux synthétiques, code retour pour la CI
```

## Modélisation (ce qui vient du schéma)

- **Triodes 7025** : modèle de Koren (μ=100, kp=600, kvb=300, kg1=1060, ex=1.4) + courant de grille. La tension de plaque mesurée (190 V / 200 V) fixe B+ par résolution du point de repos ; Rk = 1,5 k, Rp = 100 k.
- Chaque étage est résolu **nodalement à chaque échantillon** (Newton 1D, condensateurs en compagnon trapézoïdal) : grille (Rs, Cbp, Miller, fuite), plaque (Cpl, snubber 270 pF + 1 k, liaison Cc, charge Rl), cathode (Rk // Ck).
- **Tonestack** : topologie Bassman/TMB lue sur le schéma (C1 330 pF, C2 0,1 µF, C3 0,05 µF, pente 100 k, Treble/Bass 250 k, Middle 100 k, plancher 1,8 k). Fonction de transfert dérivée par analyse nodale symbolique et vérifiée contre une résolution MNA numérique (erreur 5e-14).
- **PAB** : les références de masse Bass/Middle passent à 22 MΩ (les 22M du schéma). Aucun boost artificiel : la perte d'insertion disparaît et V1A voit une charge de ~1,08 MΩ au lieu de ~125 k.
- **Volume** 1MA (taper A), **Bright** 300 pF sur la partie haute, **Deep** = réseau 270k + (0,01 µF // 1M) + 10k vers la masse.
- **V1B** : 220k // 500 pF en entrée, retour plaque→grille 4×10 M (effet Miller résistif).
- **OD** : 220k → trimmer 100k → 68k → V2A → 100k/Level 100kA → 180k → V2B → 150k/Ratio 100kB, snubbers 270 pF (condensateur pur, sans résistance) aux deux plaques.

## Étage de puissance (modélisation)

- **V3** : 7025 en paire à queue commune, plaques 220k à ≈ 285 V, queue 24k tirée vers un rail négatif calculé (Vk ≈ 1,8 V au repos). **PI Balance** : ±25 % de déséquilibre des charges de plaque → harmoniques paires.
- **Attaque des 6L6** : 0,1 µF + 1,5k, fuite 220k vers le bias, impédance de sortie du PI incluse ; la conduction de grille décale la polarisation (blocage), d'où la saturation « molle ».
- **6L6GC** : pentode de Koren (μ 8,7, kg1 1460, kg2 4500, kp 48, kvb 12) ; 2 tubes par côté en 100 W, 1 en 50 W ; écrans via 470R. Le **bias** (25–45 mA) fixe la tension de grille par résolution du point de repos.
- **Transfo (Twin 125A129A, 4 Ω)** : Zpp 2 kΩ, inductance magnétisante (coupure basse ≈ 30 Hz), résistance de primaire 25 Ω, fuite en passe-bas 2 pôles à 14 kHz.
- **Sag** : alimentation B+ = source Rsrc (100 Ω nominal, ×0,25 à ×2 avec le paramètre Sag) + réservoir 47 µF ; le B+ est recalé à 440 V au repos quelle que soit la configuration.
- **Contre-réaction** : secondaire → grille B de V3 (β = 0,012) ; **Presence** réduit la part haute fréquence du retour.

## v0.5.0 : retour au moteur v0.4.0, Cleaner et Noise Gate

- **Moteur : v0.4.0 restauré tel quel** (solveur Newton 20 plaque / 12 grille et garde-fous d'origine, snubber 270 pF pur). La v0.4.1 avait tronqué ces itérations : le son avait changé (fuzz, perte de headroom). Elle est abandonnée.
- **Unique changement de moteur** : suppression de la « chauffe » du transfo (`PowerAmp::warmUp()` simulait 0,12 s de silence, soit 21 000 échantillons à 4x, à chaque bascule 50/100 W, changement d'oversampling ou reset : pics de 90 à 190 % du budget CPU). Les états initiaux sont déjà le point de repos. Comparaison avec la v0.4.0 sur 3,4 M d'échantillons (Normal et FET, OD on/off, 3 niveaux, 2x/4x/8x, bascules en cours de jeu) : 77 échantillons diffèrent, d'au plus 2,3e-10 (−195 dB par rapport à la crête), soit un arrondi du dernier bit du float. Ce n'est pas identique au bit près, mais c'est inaudible.
- **Signal Cleaner** (`Source/dsp/SignalTools.h`) : *Rumbling* passe-haut 12 dB/oct (20 Hz = Off à 250 Hz) avant le préampli ; *Harsh* passe-bas 12 dB/oct (4 kHz à 20 kHz = Off) en fin de chaîne. Butterworth, aux fréquences de base (pas sur-échantillonnés).
- **Noise Gate** en tête de chaîne : seuil −90 dB (Off) à 0 dB, Range 0 à −60 dB. Détecteur de crête (attaque 0,1 ms, relâche 25 ms), hystérésis 4 dB, maintien 25 ms, ouverture à 90 % en 0,6 ms, fermeture douce (~120 ms) sans pompage.
- **Valeurs par défaut transparentes** : Gate Off, Rumbling 20 Hz, Harsh 20 kHz. À ces valeurs, les trois modules renvoient l'échantillon tel quel (aucun calcul, vérifié par test).
- **Interface** : le tiroir INTERNALS affiche à gauche la section *SIGNAL CLEANER & GATE* (Rumbling, Harsh, Threshold, Range) et à droite les trimpots internes.
- À venir (non fait) : optimisation du solveur de Newton. Les essais de la v0.4.1 (plafonds d'itérations réduits, tolérances relâchées) modifiaient le son ; toute future optimisation devra passer un test de différence contre la v0.4.0 sur les deux entrées et à tous les niveaux.

## Révision v0.4.0 (relecture externe, vérifiée contre le schéma et le code)

| Point proposé | Verdict |
|---|---|
| Snubber « 270p X5F 1k » : condensateur pur | **Appliqué.** Le schéma dessine un seul condensateur ; « 1k » est la tension nominale (1 kV). `Rsn = 0`. |
| Sensibilité d'entrée (« 8 V ») | **Non retenu.** Les 8 V sont l'entrée de l'étage de puissance, pas celle de l'ampli. Mesure : guitare 0,3 V crête, Volume 5 → ~32 V crête en sortie de préampli (Volume 7 → ~68 V), soit 4 à 8 fois la pleine puissance. Augmenter le gain aggraverait la distorsion en clean. |
| Suppression des facteurs 0,5 et 0,4 | **Non retenu.** Ce sont les diviseurs réels du schéma : Level (100k série + pot 100k) et Ratio (150k + pot 100k). |
| Formule du trimmer OD | **Non retenu.** Le schéma montre 220k → pot 100k complet à la masse, curseur → 68k ; le code l'applique déjà. |
| Trimmer OD à 0,25 | **Non vérifié** (aucune source trouvée) ; défaut inchangé. |
| Cc de V1A = 50 nF | **Non retenu.** Le schéma n'a aucun condensateur de liaison à la plaque de V1A (elle attaque directement C1/C2/C3) ; 22 µF est un simple blocage DC du modèle. |
| Tapers | Level (100kA), Ratio (100kB), Volume et Master (A) sont déjà conformes. Treble en A : un seul forum le mentionne ; Bass inconnu. **Inchangé**, à décider à l'oreille. |
| Rock/Jazz « 100k + 5 nF » | **Non retenu** : absent du schéma et des sources consultées (les valeurs varient selon les amplis). |

## Hypothèses à valider (non lisibles ou non fournies par le schéma)

1. Paramètres du **NTE452** (Idss = 6 mA, Vp = −3 V) et charge de drain 10 k : estimés.
2. **Rock/Jazz** : modèle comportemental (pente R4 + 100 k, C1 × 0,15). Le câblage exact du commutateur n'est pas résolu sur le schéma ; à régler à l'oreille contre un ampli réel.
3. **Rl** de V1B (1 MΩ OD coupé) : charge Master/déphaseur supposée.
4. Pleine échelle numérique = 2 V crête à l'entrée de l'ampli (`AmpEngine::kFullScaleVolts`), réglable avec Input Trim (±12 dB).
5. Tapers : Volume et Level en A, le reste linéaire.
6. Coefficients de grille type Dempwolf (Gg = 6,06e-4, Cg = 11,5, ξ = 1,2) : à affiner ; courant de grille des 6L6 : estimation.
7. Étage de puissance : rail négatif de la queue de V3, β de la contre-réaction (0,012), coupure et profondeur de Presence, inductance magnétisante (2,5 H par demi-primaire), Rsrc et réservoir du B+ sont des estimations ; le saturation du noyau du transfo n'est pas modélisée.
8. Le sag n'affecte que l'étage de puissance (pas le B+ des préamplis).

## Mesures (tests synthétiques)

- Points de repos : B+ ≈ 281 V (V1), 296 V (V2) ; Vk ≈ 1,4 V.
- Gain V1A ≈ 48 (33,6 dB) ; chaîne propre 20 mV @ 1 kHz, Volume 5 : ≈ +41 dB.
- PAB : environ +9 dB sur le niveau total ; FET : environ +13 dB ; OD : environ +15 dB.
- Repliement (tanh ×6, 9,7 kHz, 44,1 kHz) : −10,8 dB sans sur-échantillonnage → −97 dB à 4x.
- Puissance : B+ 440 V, Vbias −47,5 V pour 33,5 mA/tube ; pleine puissance (≈ 350 V crête au primaire) atteinte vers 8 V d'entrée ; 50 W : −4,5 dB en tension ; sag de ≈ 100 V en attaque soutenue avec Sag 100 %, retour à 440 V en moins de 250 ms ; Presence : +5 dB d'aigus entre 0 et 10.
- Coût CPU (48 kHz, OD actif, chaîne complète, un cœur) : 2x ≈ 21 %, 4x ≈ 43 %, 8x ≈ 86 %. Latence : 30 / 34 / 36 échantillons. Si le CPU est limité, utiliser 2x.

## Interface

![facade](docs/ui-closed.png)

Le bouton **INTERNALS** déploie la section *Signal Cleaner & Gate* (à gauche) et les trimpots internes (Input Trim, FET Trim, OD Trimmer, PI Balance, Bias, Sag, Output) et le choix d'oversampling. Double-clic sur un bouton : valeur par défaut.

## Compiler

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target OdsDspTests && ./build/OdsDspTests
cmake --build build --target PlexisODS_VST3
```
Sur GitHub : un push suffit ; l artifact zippé (Windows VST3) apparaissent dans l'onglet Actions.

Régénérer le tonestack : `python3 tools/derive_tonestack.py --check` (sympy, numpy).

*« Dumble » est une marque de son propriétaire ; ce projet est indépendant et n'est pas affilié.*

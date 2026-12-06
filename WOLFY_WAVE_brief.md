# WOLFY WAVE — Brief technique de démarrage (v1.0)
PLEXIS Labs · Philippe (répond en français, concis). Ce document démarre le fil de discussion dédié à la construction du plugin Wolfy Wave.

## 0. Règles de travail
- Parler français, rester concis. Approche itérative : petites étapes livrables et testées.
- Tester le code (données synthétiques) avant de livrer. Distinguer « bug de code » et « comportement attendu mais surprenant ».
- Corrections ciblées plutôt que réécritures complètes.
- Principe de design **progressif** : chaque synthé de la lignée n'ajoute que ce qui lui est strictement nécessaire. Rien « pour plus tard » n'apparaît dans l'interface (mais le code peut prévoir des placemarks).

## 1. Point de départ : fork de Monty v1.0.0
Wolfy Wave hérite du châssis et du moteur de Monty (à fournir en zip au début du fil). Rappel de Monty :
- C++ DSP dans `Source/dsp` (namespace `plexis`, sans JUCE), JUCE 8.0.4 + CMake, VST3, workflow GitHub Actions Windows.
- Suréchantillonnage 2× (décimateur FIR demi-bande), oscillateurs PolyBLEP, filtres Ladder ZDF (LP24) + SVF (LP12/BP), ADSR RC, LFO 1 + LFO 2 dédié PWM, X-MOD, SYNC/RING (maître = OSC 1), AUTO DAMP, distorsion puis chorus I/II, limiteur.
- Jointure prévue : `OscSource.h` (aujourd'hui un seul type : `OscSourceKind::Analog`).
- GUI : `Source/gui/Controls.h`, `PlexisLookAndFeel.h`, `PluginEditor` (fenêtre logique 1800×878).
- Nouveau projet : `Wolfy Wave` (cible de tests DSP à renommer, p. ex. `WolfyDspTests`), PLUGIN_CODE à proposer (4 car., différent de `MontS`).

## 2. Périmètre v1.0
**Dedans :** 4 sources, chacune VA (moteur Monty) ou WAVETABLE ; import .wav ; mode PPG ; 2 filtres ; 3 enveloppes (AMP fixe, ENV 2, ENV 3) ; 2 LFO ; matrice de modulation par module ; effets DIST + CHORUS ; clavier/molettes/voix comme Monty.
**Dehors (ni interface ni DSP) :** FM, sample, additif, physical modeling ; sélecteur de topologie ; **feedback (retiré du mixeur pour toute la lignée pour l'instant)** ; 3e/4e filtre, LFO 3+, ENV 4 ; delay/reverb ; patchwork.
**Placemarks dans le code seulement :** voir §7.

## 3. Maquette de référence (prise « définitive », canevas Design, planche « WOLFY WAVE — maquette définitive v1.0 »)
Fenêtre 1800×878. Palette (hommage PPG : bleu nuit + cyan) :
panneau `#101c33` · liseré `#25406b` · bandeau de titre de panneau `#091224` · barre du haut `#050912` · accent `#19d9ff` · texte d'accent `#7fe8ff` · texte `#eaf6ff` · texte atténué `#8fa6c4` · fond LCD `#040810` · texte LCD `#a8eeff` · grille/lignes `#1b2d4d` · LED allumée `#ff3d2e` · LED éteinte `#2a1b2e` · potards crème, joues de bois. Textes ≥ 12 px (valeurs 13 px) : la lisibilité est une exigence prioritaire.

Panneaux (x, y, w, h) : CONTROLLERS (20,76,215,618, inclut VOICES) · OSCILLATORS (247,76,770,392) · FILTER (1029,76,376,392) · MIXER (1417,76,363,392) · ENVELOPES (247,480,540,214) · LFO (799,480,540,214) · EFFECTS (1351,480,250,214) · OUTPUT (1613,480,167,214) · panneau de jeu (20,706,215,152) + clavier (247,706,1533,152).

**Interface en mini-écrans à onglets :**
- OSCILLATORS : onglets de source `1 · VA | 2 · WT | 3 · WT | 4 · VA` (édite une source à la fois). Rangée 1 : type de source (liste : VA, WAVETABLE), ◀ table ▶ (« DIGITAL 2 », 02/30), ⬆ IMPORT WAV, bascule SMOOTH | PPG. Rangée WARP MODE : BEND + / BEND − / SYNC / PWM. Afficheur cascade 3D (64 trames × 2048), barre de position FRAME n / 64. Potards : RANGE, FREQUENCY, POSITION, WARP AMT, PHASE, SMOOTH. Bas : SYNC, RING, X-MOD (OSC 1 → 2), lecture « MOD SOURCES » du paramètre. Pour une source VA, le volet adopte les contrôles VA de Monty (forme d'onde, PWM, etc.).
- FILTER : onglets FILTER 1 / FILTER 2 ; type (LADDER 24 / SVF 12) ; SERIAL | PARALLEL ; courbe de réponse ; CUTOFF, EMPHASIS, AMOUNT OF CONTOUR ; KBD 1 / KBD 2 ; badge MOD sous le paramètre modulé.
- MIXER : 5 tranches à faders verticaux (OSC 1–4 avec étiquette VA/WT, NOISE) + LED ON ; NOISE COLOR (blanc ↔ rose) ; OVERLOAD. **Pas de FEEDBACK.**
- ENVELOPES : onglets AMP | ENV 2 | ENV 3 ; courbe ; ATT, DEC, SUS, REL, VEL ; 4 emplacements de modulation (visibles 1–4 sur 8, défilement).
- LFO : onglets LFO 1 | LFO 2 ; forme d'onde ; WAVE, SYNC, RATE, DELAY ; 4 emplacements de modulation (1–4 sur 8).
- EFFECTS : onglets DIST | CHORUS ; courbe de transfert ; DIST, TONE, LEVEL ; ON.
- Les LED de routage de Monty (POS MOD, MAN/ENV/LFO…) disparaissent : le routage vit dans les modules.

## 4. Architecture moteur (exigences)
1. **Interface de source** avec cycle de vie : `prepare`, `noteOn(vél, hauteur)`, `noteOff`, `render(bloc)`, `getParamDescriptors()` ; état propre à chaque voix. (Les futures sources à excitation — corde, cloche — en ont besoin.)
2. **Registre de types** de source (enum extensible : Analog, Wavetable, + réservés FM/Sample/Additive/Physical) avec descripteurs de paramètres (nom, plage, unité, affichage) → l'interface se génère à partir des descripteurs.
3. **Paramètres génériques par source** : type + emplacements P1–P8 dont le nom/étendue dépendent du type + bloc de données (table wavetable). Cibles de modulation = (source n, paramètre k). État de preset **versionné** dès la v1.
4. **Matrice de modulation unique** : sources LFO 1/2, ENV 2/3 (+ molette, vélocité, suivi de clavier) → destinations déclarées dans des tables dépendant des types actifs. 4 emplacements visibles par module (stockage prévu pour 8). Quantité bipolaire ±100 %.
5. **Rendu par blocs** dans un ordre de dépendance entre sources (prépare la FM entre sources). Un **canal de modulation audio** par voix est réservé (retard d'un échantillon), non exposé.
6. Chargement des tables hors du fil audio ; tables sauvegardées dans l'état du plugin ; budget CPU par voix mesuré ; suréchantillonnage 2× conservé.

## 5. Wavetable — spécification DSP
- Table = 64 trames × 2048 échantillons ; **mipmaps limités en bande** ; interpolation entre trames (SMOOTH) ; mode **PPG** = rendu par paliers/basse résolution (8 bits, pas d'interpolation entre trames) pour l'esprit PPG Wave.
- WARP : BEND +, BEND −, SYNC, PWM, avec WARP AMT ; PHASE ; SMOOTH.
- **SYNC sur wavetable = point le plus risqué** (correction de discontinuité à prévoir, tests dédiés d'aliasing).
- ~30 tables d'usine **générées par code** (Digital 1…) ; **import .wav** : fichiers multiples de 2048 échantillons (règles de découpage/rééchantillonnage à définir et à documenter).
- SYNC/RING/X-MOD existants de Monty continuent de fonctionner avec les sources WT (ou sont explicitement limités, à documenter).

## 6. Filtres, enveloppes, LFO
- 2 filtres (Ladder 24 ZDF, SVF 12), routage série/parallèle, suivi clavier par filtre ; ENV 2 est l'enveloppe de filtre par défaut (emplacement préréglé vers F1 CUTOFF).
- LFO 2 devient un LFO général (il n'est plus dédié PWM) ; PWM passe par la matrice.
- AMP : enveloppe fixe vers le volume, sans emplacements.

## 7. Placemarks (code uniquement, rien dans l'interface)
- Types de source réservés FM / Sample / Additive / Physical dans le registre.
- Routage entre sources (parallèle, paires, série) : interface de routage dans le moteur, une seule valeur « tout en parallèle » active.
- Canal de rétroaction avec retard d'un échantillon (futur FEEDBACK d'opérateur FM, topologies).
- Compteurs de filtres/LFO/enveloppes comme constantes (2/2/3 en v1, 4/4/4 plus tard).

## 8. Livrables et jalons
Jalons suggérés (chacun livré et testé) : M1 fork + renommage + compile ; M2 interface de source + registre + état versionné ; M3 source WT (mipmaps, interpolation, tests) ; M4 warp/PPG/import wav ; M5 matrice de modulation + 2 filtres/LFO/ENV ; M6 interface complète (mini-écrans, mixeur à faders, palette cyan) ; M7 finition : capture d'écran, README (FR), zip, workflow GitHub, document technique.

## 9. Feuille de route de la lignée (contexte)
1 Wolfy Wave (VA+WT, bleu nuit/cyan) → 2 Ross EMU (sample/zones, carbone/cuivre) → 3 Chowny FM (FM 4 op, 4 filtres, noir/vert phosphore) → 4 Peter Fairbright (additif, 4 ENV/4 LFO, titane/turquoise) → 5 Julius Surreality (physical modeling, patchwork, MPE, obsidienne/or). Le fil de design (Monty/Wolfy Wave) est l'endroit officiel pour continuer la réflexion sur Ross EMU.

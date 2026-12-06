# Wolfy Wave — PLEXIS Labs (v0.2.0, jalon M2)

Synthétiseur polyphonique **VA + wavetable à 4 sources** (cible v1.0) ; hérité du moteur de Monty, synthé virtuel analogique à **4 oscillateurs** (VST3 Windows + Standalone), JUCE 8.0.4 + CMake.
Dérivé de Monty v1.0.0 (lui-même dérivé de BOB v1.0.0) : moteur DSP en en-têtes C++ purs (`Source/dsp`, espace de noms `plexis`), testable sans JUCE.

**Statut : M2 (interface de source, registre, paramètres génériques, état versionné).** Le son est identique à Monty (vérifié bit à bit) ; la wavetable arrive aux jalons M3–M4.
Maquette cible : `docs/wolfy_wave_maquette_v1.0.png`.

## Construction
- GitHub Actions : `.github/workflows/build-windows.yml` (tests DSP, puis VST3 et Standalone en parallèle ; artefacts `WolfyWave-VST3-Windows-x64` et `WolfyWave-Standalone-Windows-x64`).
- Local : `cmake -B build -A x64 && cmake --build build --config Release` (`-DJUCE_DIR=...` pour une copie locale de JUCE).
- Tests DSP : `g++ -O2 -std=c++17 -Wall -ISource tests/dsp_tests.cpp -o dsp_tests && ./dsp_tests`

## Fonctions
- **CONTROLLERS** : Tune, Glide, Mod Mix, OSC MOD, OSC 4 CTRL ; LFO 1 (7 formes, Rate synchronisable au tempo, Delay) ; TRANSPOSE ±2 octaves ; BEND (±0 à ±24 demi-tons).
- **OSCILLATOR BANK** : 4 oscillateurs, chacun avec Range, Waveform (6 formes), Shape, Level, ON et un interrupteur PWM. Frequency sur OSC 2-4. SYNC/RING sur OSC 2 et OSC 3 (maître = OSC 1). OSC 4 : LO et KBD. Bande **PWM · SHAPE MOD** (source MAN / ENV / LFO 1 / LFO 2, INTENSITY, vitesse du LFO 2) et **X-MOD** (OSC 1 → OSC 2, FM linéaire).
- **MIXER** : NOISE (blanc ↔ rose), FEEDBACK (sortie → filtre), voyant OVERLOAD.
- **MODIFIERS** : Ladder 24 / Ladder 12 / passe-bande ; Cutoff, Emphasis, Amount of Contour ; KBD 1/2, Filter Mod ; Filter et Loudness Contour (A, D, S, R, VEL).
- **VOICES** : MONO / POLY, LEGATO (MONO seulement), 1–12 voix, unisson 1–7, Detune, Spread, Drift, VEL→AMP, AUTO DAMP.
- **EFFECTS** : DISTORTION (Dist, Tone, Level, ON) puis CHORUS I / II / I+II (Rate, Mix).
- **OUTPUT** : Volume, Limiter, A-440, vumètres L/R.
- **Panneau de jeu** : molettes Pitch et Mod, GLIDE, RELEASE, clavier do2–do7. 21 préréglages d'usine.
- Fenêtre redimensionnable (échelle mémorisée).

## Architecture des sources (M2)
- `dsp/ISource.h` : interface (`prepare`, `reset`, `noteOn`, `noteOff`, `render(bloc)`, `getParamDescriptors`) ; état propre à chaque voix et unisson ; entrées par échantillon (incrément de phase, paramètres, SYNC) ; canal de modulation audio réservé (non exposé).
- `dsp/SourceTypes.h` : registre des types (Analog, Wavetable ; Fm / Sample / Additive / Physical réservés), descripteurs P1–P8 (nom, plage, unité, affichage), `SourceSettings` (type + P1–P8 + bloc de données), compteurs 2/2/3 et routage « tout en parallèle » en placemark.
- `dsp/AnalogSource.h` : moteur VA de Monty derrière l'interface (P1 = forme, P2 = SHAPE). `dsp/OscSource.h` : emplacement de source d'une rangée (type réservé = silence).
- `Voice::render` : trois passes par blocs (contrôle, sources dans l'ordre de dépendance OSC 4 → 1 → 2 → 3, mélange/filtre/VCA). Sortie identique bit à bit à Monty sur 48 patchs, tailles de bloc hôte indépendantes.
- Plugin : paramètres `src1Type`..`src4Type` (VA / WAVETABLE ; WAVETABLE muet jusqu'à M3), état `stateVersion = 2` avec `migrateState`.

## Identité du plugin
PLUGIN_CODE `WlfW`, fabricant `Plxs`, bundle `com.plexislabs.wolfywave`, état APVTS `WolfyWaveState` avec `stateVersion = 2`. Les réglages sauvegardés de Monty ne sont pas compatibles (autre identité).

## Feuille de route (non implémentée, mais non bloquée)
`Source/dsp/OscSource.h` est la jonction de sources interchangeables (`OscSourceKind::Analog` pour l'instant) : wavetable, PCM puis FM s'y brancheront par oscillateur. Séquenceur / arpégiateur : phase 2.

## Interprétations à connaître
- SYNC / RING : le maître est toujours OSC 1.
- PWM : la forme effective = Shape + INTENSITY·(1−Shape)·source (ENV = enveloppe du filtre, LFO 1/2 ramenés à 0…1). Sur les formes non impulsionnelles, la modulation agit sur le Shape (repli / 2e dent de scie).
- MOD MIX et molette Mod comme dans BOB ; OSC 4 CTRL actif par défaut (OSC 4 devient la source de modulation).
- X-MOD : facteur de FM = 1 + X-MOD·2·OSC 1, borné à 0…3 ; la hauteur moyenne est inchangée.
- TRANSPOSE agit sur la hauteur suivant le clavier et sur le suivi de clavier du filtre, pas sur OSC 4 quand KBD est coupé.
- AUTO DAMP : une voix volée ou redéclenchée s'éteint en 4 ms à son ancienne hauteur avant la nouvelle note.
- DISTORTION : tanh dans le domaine ×2, avant le chorus. CHORUS : modes I / II / I+II, deux LFO en opposition (L/R) ; réglages de profondeur interprétés (voir `Effects.h`).
- Les valeurs par défaut reproduisent la maquette, dont OSC 3 SYNC allumé. Le préréglage « Mono Brass » est en POLY, comme sur la maquette.
- BEND est un afficheur LCD ; le menu clic droit de BOB sur la molette est supprimé.
- Correctif hérité de BOB : un dépassement du limiteur de sortie a été corrigé.

## Validation
`tests/dsp_tests.cpp` : plus de 120 contrôles sur signaux synthétiques (oscillateurs, filtres, enveloppes, hauteur, SYNC/RING, PWM, X-MOD comparé à la théorie de Bessel, transposition, MONO/legato, AUTO DAMP, distorsion, chorus, fuzz de 40 patchs, stabilité pire cas). CPU mesuré : ≈11 % d'un cœur (8 voix), ≈40-45 % pire cas.
Le plugin complet (VST3 + Standalone) compile sous Linux ; la capture ci-dessus vient de ce binaire sous Xvfb. Non testé dans un DAW réel.

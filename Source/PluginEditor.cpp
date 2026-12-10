// =============================================================================
//  PLEXIS Labs — Wolfy Wave
//  PluginEditor.cpp : disposition « prise 5 » (espace logique 1800 x 878).
//  Les coordonnées de la maquette sont décalées de -22 px en y (Y()) sauf l'en-tête
//  et les joues de bois, qui sont absolus.
//  CONTROLLERS | OSCILLATORS | MIXER | MODIFIERS + EFFECTS | VOICES | OUTPUT
// =============================================================================
#include "PluginEditor.h"
#include "Presets.h"
#include "gui/Controls.h"
#include "gui/OscPanel.h"

using namespace PlexisTheme;

struct WolfyWaveEditor::Content : public juce::Component, private juce::Timer
{
    using R = juce::Rectangle<float>;
    static constexpr int kOff = 22;
    static int Y (float v) { return juce::roundToInt (v) - kOff; }

    explicit Content (WolfyWaveProcessor& p)
        : proc (p), keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel (&lnf);
        auto& s = proc.apvts;
        namespace C = ParamChoices;
        using K = IconSelector::Kind;

        // ---- CONTROLLERS -------------------------------------------------------
        tune     = &make<Knob> (s, ParamID::tune, "TUNE");
        glide    = &make<Knob> (s, ParamID::glide, "GLIDE");
        modMix   = &make<Knob> (s, ParamID::modMix, "MOD MIX");
        oscMod   = &make<LedToggle> (s, ParamID::oscMod, "OSC MOD");
        osc4Ctrl = &make<LedToggle> (s, ParamID::osc4Ctrl, "OSC 4\nCTRL");
        lfoWave  = &make<IconSelector> (s, ParamID::lfoWave, K::LfoWave);
        lfoSync  = &make<LcdChoice> (s, ParamID::lfoSync);
        lfoRate  = &make<Knob> (s, ParamID::lfoRate, "RATE");
        lfoDelay = &make<Knob> (s, ParamID::lfoDelay, "DELAY");
        transpose = &make<LcdChoice> (s, ParamID::transpose);
        bend      = &make<LcdChoice> (s, ParamID::bendRange);

        // ---- OSCILLATOR BANK ---------------------------------------------------
        const char* rangeIds[] = { ParamID::osc1Range, ParamID::osc2Range, ParamID::osc3Range, ParamID::osc4Range };
        const char* waveIds[]  = { ParamID::osc1Wave, ParamID::osc2Wave, ParamID::osc3Wave, ParamID::osc4Wave };
        const char* shapeIds[] = { ParamID::osc1Shape, ParamID::osc2Shape, ParamID::osc3Shape, ParamID::osc4Shape };
        const char* levelIds[] = { ParamID::osc1Level, ParamID::osc2Level, ParamID::osc3Level, ParamID::osc4Level };
        const char* onIds[]    = { ParamID::osc1On, ParamID::osc2On, ParamID::osc3On, ParamID::osc4On };
        const char* pwmIds[]   = { ParamID::osc1Pwm, ParamID::osc2Pwm, ParamID::osc3Pwm, ParamID::osc4Pwm };
        const char* freqIds[]  = { nullptr, ParamID::osc2Freq, ParamID::osc3Freq, ParamID::osc4Freq };
        for (int o = 0; o < 4; ++o)
        {
            range[o] = &make<Knob> (s, rangeIds[o], "", Knob::Text::Value, 225.0f, 450.0f);   // 6 crans de 45°
            if (freqIds[o] != nullptr) freq[o] = &make<Knob> (s, freqIds[o], "", Knob::Text::Value);
            wave[o]  = &make<IconSelector> (s, waveIds[o], K::Wave);
            shape[o] = &make<Knob> (s, shapeIds[o], "", Knob::Text::Value);
            level[o] = &make<Knob> (s, levelIds[o], "", Knob::Text::None);
            on[o]    = &make<RockerSwitch> (s, onIds[o], "ON");
            pwm[o]   = &make<LedToggle> (s, pwmIds[o], "PWM");
        }
        // ---- OSCILLATORS : onglets, type, tables wavetable ----------------------------------
        const char* typeIds[] = { ParamID::src1Type, ParamID::src2Type, ParamID::src3Type, ParamID::src4Type };
        for (int o = 0; o < 4; ++o)
        {
            typeBox[o]   = &make<LcdChoice> (s, typeIds[o]);
            tableBox[o]  = &make<LcdChoice> (s, ParamID::srcTable[o]);
            wtPos[o]     = &make<Knob> (s, ParamID::srcPosition[o], "POSITION");
            wtPhase[o]   = &make<Knob> (s, ParamID::srcPhase[o], "PHASE");
            wtSmooth[o]  = &make<Knob> (s, ParamID::srcSmooth[o], "SMOOTH");
            warpMode[o]  = &make<LcdChoice> (s, ParamID::srcWarpMode[o]);
            warpAmt[o]   = &make<Knob> (s, ParamID::srcWarpAmt[o], "WARP AMT");
            wtChar[o]    = &make<RadioGrid> (s, ParamID::srcCharacter[o], juce::StringArray { "SMOOTH", "PPG" },
                                             std::vector<juce::Point<int>> { { 0, 0 }, { 0, 22 } }, 92);
        }
        tabs.typeOf = [this] (int o) { return srcType (o); };
        tabs.onSelect = [this] (int o) { sel = o; proc.apvts.state.setProperty ("uiSource", o, nullptr); updateSourceUi(); };
        sel = juce::jlimit (0, 3, (int) proc.apvts.state.getProperty ("uiSource", 0));
        addAndMakeVisible (tabs);
        view.getState = [this]
        {
            WavetableView::State st;
            st.table = proc.getDisplayTable (sel);
            st.position = proc.apvts.getRawParameterValue (ParamID::srcPosition[sel])->load();
            st.ppg = proc.apvts.getRawParameterValue (ParamID::srcCharacter[sel])->load() > 0.5f;
            return st;
        };
        view.onPosition = [this] (float v, int phase)
        {
            auto* prm = proc.apvts.getParameter (ParamID::srcPosition[sel]);
            if (phase == 0) { prm->beginChangeGesture(); prm->setValueNotifyingHost (v); }
            else if (phase == 1) prm->setValueNotifyingHost (v);
            else prm->endChangeGesture();
        };
        addAndMakeVisible (view);
        tPrev.onClick = [this] { stepTable (-1); };
        tNext.onClick = [this] { stepTable (+1); };
        importBtn.onClick = [this] { startImport(); };
        addAndMakeVisible (tPrev); addAndMakeVisible (tNext); addAndMakeVisible (importBtn);
        importBtn.setTooltip ("Importer un fichier .wav comme table USER de la source (voir README)");

        sync2 = &make<LedToggle> (s, ParamID::sync2, "SYNC");  ring2 = &make<LedToggle> (s, ParamID::ring2, "RING");
        sync3 = &make<LedToggle> (s, ParamID::sync3, "SYNC");  ring3 = &make<LedToggle> (s, ParamID::ring3, "RING");
        lo4   = &make<LedToggle> (s, ParamID::osc4Lo, "LO");   kbd4  = &make<LedToggle> (s, ParamID::osc4Kbd, "KBD");
        pwmSource = &make<RadioGrid> (s, ParamID::pwmSource, C::pwmSource,
                                      std::vector<juce::Point<int>> { { 0, 0 }, { 0, 22 }, { 76, 0 }, { 76, 22 } }, 70);
        pwmInt  = &make<Knob> (s, ParamID::pwmIntensity, "INTENSITY");
        lfo2    = &make<Knob> (s, ParamID::lfo2Rate, "LFO 2 RATE");
        xmod    = &make<Knob> (s, ParamID::xmod, u8 ("OSC 1 \xe2\x86\x92 2"));

        // ---- MIXER -------------------------------------------------------------
        noiseKnob = &make<Knob> (s, ParamID::noiseLevel, "", Knob::Text::None);
        noiseOn   = &make<RockerSwitch> (s, ParamID::noiseOn, "ON");
        noiseColor = &make<NoiseColorStrip> (s, ParamID::noiseColor);
        fbKnob    = &make<Knob> (s, ParamID::fbLevel, "", Knob::Text::None);
        fbOn      = &make<RockerSwitch> (s, ParamID::fbOn, "ON");

        // ---- MODIFIERS ---------------------------------------------------------
        filterType = &make<IconSelector> (s, ParamID::filterType, K::FilterType);
        cutoff   = &make<Knob> (s, ParamID::cutoff, "CUTOFF");
        emphasis = &make<Knob> (s, ParamID::emphasis, "EMPHASIS");
        contour  = &make<Knob> (s, ParamID::contourAmt, "AMOUNT OF\nCONTOUR");
        kbd1 = &make<LedToggle> (s, ParamID::kbd1, "KBD 1");
        kbd2 = &make<LedToggle> (s, ParamID::kbd2, "KBD 2");
        filterMod = &make<LedToggle> (s, ParamID::filterMod, "FILTER\nMOD");
        const char* fIds[] = { ParamID::fltA, ParamID::fltD, ParamID::fltS, ParamID::fltR, ParamID::fltVel };
        const char* lIds[] = { ParamID::ldA, ParamID::ldD, ParamID::ldS, ParamID::ldR, ParamID::ldVel };
        const char* names[] = { "ATTACK", "DECAY", "SUSTAIN", "RELEASE", "VEL" };
        for (int i = 0; i < 5; ++i)
        {
            fltKnob[i] = &make<Knob> (s, fIds[i], names[i]);
            ldKnob[i]  = &make<Knob> (s, lIds[i], names[i]);
        }

        // ---- VOICES ------------------------------------------------------------
        voiceMode = &make<RadioGrid> (s, ParamID::voiceMode, C::voiceMode, std::vector<juce::Point<int>> { { 0, 0 }, { 0, 21 } }, 90);
        legato    = &make<LedToggle> (s, ParamID::legato, "LEGATO");
        polyphony = &make<LcdChoice> (s, ParamID::polyphony, true);
        unison    = &make<LcdChoice> (s, ParamID::unison, true);
        detune    = &make<Knob> (s, ParamID::uniDetune, "DETUNE");
        spread    = &make<Knob> (s, ParamID::spread, "SPREAD");
        drift     = &make<Knob> (s, ParamID::drift, "DRIFT");
        velAmp    = &make<Knob> (s, ParamID::velAmp, u8 ("VEL\xe2\x86\x92" "AMP"));
        autoDamp  = &make<LedToggle> (s, ParamID::autoDamp, "AUTO DAMP");

        // ---- EFFECTS -----------------------------------------------------------
        distAmt   = &make<Knob> (s, ParamID::distAmt, "DIST");
        distTone  = &make<Knob> (s, ParamID::distTone, "TONE");
        distLevel = &make<Knob> (s, ParamID::distLevel, "LEVEL");
        distOn    = &make<RockerSwitch> (s, ParamID::distOn, "ON");
        chorus1   = &make<ChorusPad> (s, ParamID::chorus1, "I");
        chorus2   = &make<ChorusPad> (s, ParamID::chorus2, "II");
        chRate    = &make<Knob> (s, ParamID::chorusRate, "RATE");
        chMix     = &make<Knob> (s, ParamID::chorusMix, "MIX");

        // ---- OUTPUT ------------------------------------------------------------
        volume  = &make<Knob> (s, ParamID::volume, "VOLUME");
        limiter = &make<LedToggle> (s, ParamID::limiter, "LIMITER");
        a440    = &make<LedToggle> (s, ParamID::a440, "A-440");
        addAndMakeVisible (meterL); addAndMakeVisible (meterR);

        // ---- panneau de jeu ----------------------------------------------------
        glideOn   = &make<RockerSwitch> (s, ParamID::glideOn);
        releaseOn = &make<RockerSwitch> (s, ParamID::releaseOn);
        pitchWheel = &make<Wheel> (true, [this] (float v) { proc.setUiPitchBend ((v - 0.5f) * 2.0f); }, 0.5f);
        modWheel   = &make<Wheel> (false, [this] (float v) { proc.setUiModWheel (v); }, 0.0f);
        pitchWheel->setTooltip ("Pitch (rappel au centre) - amplitude : BEND");
        modWheel->setTooltip ("Mod : profondeur du bus de modulation (OSC MOD / FILTER MOD)");

        // ---- présets -----------------------------------------------------------
        presetBox.getProperties().set ("bigFont", true);
        addAndMakeVisible (presetBox);
        refreshPresetBox();
        presetBox.onChange = [this]
        {
            const int idx = presetBox.getSelectedItemIndex();
            if (idx >= 0 && idx != proc.getCurrentProgram()) { proc.setCurrentProgram (idx); lastProgram = idx; }
        };
        prevBtn.onClick = [this] { const int n = proc.getNumPrograms(); presetBox.setSelectedItemIndex ((proc.getCurrentProgram() + n - 1) % n); };
        nextBtn.onClick = [this] { const int n = proc.getNumPrograms(); presetBox.setSelectedItemIndex ((proc.getCurrentProgram() + 1) % n); };
        addAndMakeVisible (prevBtn); addAndMakeVisible (nextBtn);

        // ---- clavier : do2 (36) à do7 (96) -------------------------------------------
        keyboard.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffece8e0));
        keyboard.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff1e1f22));
        keyboard.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff6d6a64));
        keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, accent.withAlpha (0.75f));
        keyboard.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, accent.withAlpha (0.25f));
        keyboard.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha (0.5f));
        keyboard.setColour (juce::MidiKeyboardComponent::textLabelColourId, juce::Colour (0xff6d6a64));
        keyboard.setAvailableRange (36, 96);
        keyboard.setLowestVisibleKey (36);
        keyboard.setOctaveForMiddleC (4);
        keyboard.setScrollButtonsVisible (false);
        keyboard.setBlackNoteLengthProportion (0.62f);
        keyboard.setBlackNoteWidthProportion (0.66f);
        keyboard.setKeyWidth (1533.0f / 36.0f);
        keyboard.setWantsKeyboardFocus (false);
        addAndMakeVisible (keyboard);

        layout();
        updateSourceUi();
        view.refresh();
        updateEnabled();
        startTimerHz (24);
    }

    ~Content() override { setLookAndFeel (nullptr); }

    template <typename T, typename... Args>
    T& make (Args&&... args)
    {
        auto c = std::make_unique<T> (std::forward<Args> (args)...);
        T& ref = *c; addAndMakeVisible (ref); owned.push_back (std::move (c)); return ref;
    }

    void refreshPresetBox()
    {
        presetBox.clear (juce::dontSendNotification);
        for (int i = 0; i < proc.getNumPrograms(); ++i) presetBox.addItem (proc.getProgramName (i), i + 1);
        presetBox.setSelectedItemIndex (proc.getCurrentProgram(), juce::dontSendNotification);
        lastProgram = proc.getCurrentProgram();
    }

    int srcType (int o) const
    {
        const char* ids[] = { ParamID::src1Type, ParamID::src2Type, ParamID::src3Type, ParamID::src4Type };
        return (int) std::lround (proc.apvts.getRawParameterValue (ids[o])->load());
    }
    int tableIndex() const { return (int) std::lround (proc.apvts.getRawParameterValue (ParamID::srcTable[sel])->load()); }

    void stepTable (int d)
    {
        auto* prm = proc.apvts.getParameter (ParamID::srcTable[sel]);
        const int n = (int) plexis::kNumFactoryTables + 1;      // 30 tables + USER
        const int idx = (tableIndex() + d + n) % n;
        prm->beginChangeGesture(); prm->setValueNotifyingHost (prm->convertTo0to1 ((float) idx)); prm->endChangeGesture();
        repaint (258, Y (200), 570, 24);
    }

    void startImport()
    {
        chooser = std::make_unique<juce::FileChooser> ("Importer une table (.wav)", juce::File(), "*.wav;*.WAV");
        const int src = sel;
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, src] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            juce::String msg;
            const bool ok = proc.importWavetable (src, f, msg);
            view.setStatus (ok ? msg : "ERREUR : " + msg, ! ok);
        });
    }

    // Visibilité des contrôles selon la source éditée et son type
    void updateSourceUi()
    {
        for (int o = 0; o < 4; ++o)
        {
            const bool s = (o == sel), wt = srcType (o) == 1;
            typeBox[o]->setVisible (s);
            tableBox[o]->setVisible (s && wt);
            warpMode[o]->setVisible (s && wt); warpAmt[o]->setVisible (s && wt);
            wtPos[o]->setVisible (s && wt); wtPhase[o]->setVisible (s && wt); wtSmooth[o]->setVisible (s && wt); wtChar[o]->setVisible (s && wt);
            wave[o]->setVisible (s && ! wt); shape[o]->setVisible (s && ! wt); pwm[o]->setVisible (s && ! wt);
            range[o]->setVisible (s); level[o]->setVisible (s); on[o]->setVisible (s);
            if (freq[o]) freq[o]->setVisible (s);
            lastType[o] = srcType (o);
        }
        const bool wtSel = srcType (sel) == 1;
        view.setVisible (wtSel); tPrev.setVisible (wtSel); tNext.setVisible (wtSel); importBtn.setVisible (wtSel);
        sync2->setVisible (sel == 1); ring2->setVisible (sel == 1);
        sync3->setVisible (sel == 2); ring3->setVisible (sel == 2);
        lo4->setVisible (sel == 3);   kbd4->setVisible (sel == 3);
        tabs.setSelected (sel); tabs.repaint();
        repaint (247, 98 - kOff, 592, 486);
    }

    // LEGATO n'a de sens qu'en MONO
    void updateEnabled()
    {
        const bool mono = (int) std::lround (proc.apvts.getRawParameterValue (ParamID::voiceMode)->load()) == 0;
        if (mono != lastMono) { lastMono = mono; legato->setActive (mono); }
    }

    // ------------------------------------------------------------------------------
    void layout()
    {
        // CONTROLLERS
        tune->place (78, Y (167), 54);  glide->place (177, Y (167), 54);  modMix->place (78, Y (251), 54);
        oscMod->setBounds (135, Y (237), 90, 15);
        osc4Ctrl->setBounds (135, Y (259), 90, 30);
        lfoWave->setBounds (31, Y (353), 69, 41);
        lfoSync->setBounds (150, Y (353), 74, 23);
        lfoRate->place (78, Y (431), 44);  lfoDelay->place (176, Y (431), 44);
        transpose->setBounds (31, Y (504), 74, 23);
        bend->setBounds (150, Y (504), 74, 23);

        // OSCILLATORS
        tabs.setBounds (259, Y (134), 568, 26);
        tPrev.setBounds (380, Y (168), 28, 22);  tNext.setBounds (616, Y (168), 28, 22);
        importBtn.setBounds (712, Y (168), 115, 22);
        view.setBounds (259, Y (200), 340, 176);
        for (int o = 0; o < 4; ++o)
        {
            typeBox[o]->setBounds (259, Y (168), 112, 22);
            tableBox[o]->setBounds (412, Y (168), 200, 22);
            warpMode[o]->setBounds (618, Y (210), 209, 22);
            wtPos[o]->place (655, Y (270), 44, 80);  warpAmt[o]->place (725, Y (270), 44, 80);  wtPhase[o]->place (795, Y (270), 44, 80);
            wtSmooth[o]->place (655, Y (346), 44, 80);
            wtChar[o]->setBounds (712, Y (332), 100, 44);
            wave[o]->setBounds (259, Y (222), 66, 44);
            shape[o]->place (375, Y (252), 54, 90);
            pwm[o]->setBounds (259, Y (282), 70, 14);
            range[o]->place (345, Y (452), 44, 90);
            if (freq[o]) freq[o]->place (430, Y (452), 46, 100);
            level[o]->place (515, Y (452), 46, 90);
            on[o]->setBounds (560, Y (443), RockerSwitch::kW, RockerSwitch::kH + 18);
        }
        sync2->setBounds (650, Y (436), 70, 14);  ring2->setBounds (650, Y (458), 70, 14);
        sync3->setBounds (650, Y (436), 70, 14);  ring3->setBounds (650, Y (458), 70, 14);
        lo4->setBounds (650, Y (436), 70, 14);    kbd4->setBounds (650, Y (458), 70, 14);
        pwmSource->setBounds (259, Y (534), 146, 40);
        pwmInt->place (480, Y (541), 34, 90);
        lfo2->place (570, Y (541), 34, 90);
        xmod->place (700, Y (541), 34, 90);

        // MIXER
        noiseKnob->place (926, Y (200), 56, 70);
        noiseColor->setBounds (863, Y (247), NoiseColorStrip::kBarW, 38);
        noiseOn->setBounds (906, Y (292), RockerSwitch::kW, RockerSwitch::kH + 18);
        fbKnob->place (926, Y (418), 56, 70);
        fbOn->setBounds (906, Y (460), RockerSwitch::kW, RockerSwitch::kH + 18);

        // MODIFIERS
        filterType->setBounds (1025, Y (138), 60, 40);
        cutoff->place (1128, Y (169), 62);  emphasis->place (1208, Y (167), 56);  contour->place (1288, Y (167), 56);
        kbd1->setBounds (1335, Y (141), 80, 14);  kbd2->setBounds (1335, Y (161), 80, 14);  filterMod->setBounds (1335, Y (181), 80, 30);
        const float kx[] = { 1058, 1136, 1214, 1292, 1370 };
        for (int i = 0; i < 5; ++i) { fltKnob[i]->place (kx[i], Y (287), 44, 80); ldKnob[i]->place (kx[i], Y (386), 44, 80); }

        // VOICES
        voiceMode->setBounds (1445, Y (146), 100, 40);
        legato->setBounds (1459, Y (188), 100, 14);
        polyphony->setBounds (1562, Y (140), 59, 22);  unison->setBounds (1562, Y (188), 59, 22);
        detune->place (1489, Y (261), 44, 90);  spread->place (1577, Y (261), 44, 90);
        drift->place (1489, Y (339), 44, 90);   velAmp->place (1577, Y (339), 44, 90);
        autoDamp->setBounds (1445, Y (404), 120, 14);

        // EFFECTS
        distAmt->place (1070, Y (531), 40, 80);  distTone->place (1140, Y (531), 40, 80);  distLevel->place (1210, Y (531), 40, 80);
        distOn->setBounds (1252, Y (520), RockerSwitch::kW, RockerSwitch::kH + 18);
        chorus1->setBounds (1335, Y (512), 56, 34);  chorus2->setBounds (1400, Y (512), 56, 34);
        chRate->place (1500, Y (531), 40, 80);  chMix->place (1570, Y (531), 40, 80);

        // OUTPUT
        volume->place (1712, Y (172), 66, 110);
        limiter->setBounds (1665, Y (300), 100, 14);  a440->setBounds (1665, Y (325), 100, 14);
        meterL.setBounds (1690, Y (384), 14, 164);  meterR.setBounds (1720, Y (384), 14, 164);

        // panneau de jeu et clavier
        glideOn->setBounds (35, Y (716), RockerSwitch::kW, RockerSwitch::kH);
        releaseOn->setBounds (35, Y (764), RockerSwitch::kW, RockerSwitch::kH);
        pitchWheel->setBounds (110, Y (616), 28, 229);
        modWheel->setBounds (179, Y (616), 28, 229);
        keyboard.setBounds (246, Y (600), 1533, 278);

        // en-tête (absolu)
        prevBtn.setBounds (872, 17, 30, 30);
        presetBox.setBounds (908, 17, 240, 30);
        nextBtn.setBounds (1155, 17, 31, 30);
    }

    void resized() override {}

    // ------------------------------------------------------------------------------
    void timerCallback() override
    {
        const int v = juce::jlimit (0, 12, proc.getActiveVoiceCount());
        if (v != lastVoiceCount) { lastVoiceCount = v; repaint (1540, 8, 260, 50); }

        const float pk = proc.consumeMixerPeak();
        const bool wasOn = overloadHold > 0;
        if (pk > 1.5f) overloadHold = 5; else if (overloadHold > 0) --overloadHold;
        if ((overloadHold > 0) != wasOn) repaint (870, Y (495), 140, 24);

        float l = 0.0f, r = 0.0f;
        proc.consumeOutputPeaks (l, r);
        auto toLevel = [] (float pkv) { return pkv < 1.0e-4f ? 0.0f : juce::jlimit (0.0f, 1.0f, (20.0f * std::log10 (pkv) + 48.0f) / 48.0f); };
        shownL = juce::jmax (toLevel (l), shownL * 0.82f);
        shownR = juce::jmax (toLevel (r), shownR * 0.82f);
        meterL.setLevel (shownL); meterR.setLevel (shownR);

        if (proc.getCurrentProgram() != lastProgram) refreshPresetBox();
        pitchWheel->setValueFromHost (0.5f + 0.5f * proc.getShownPitchBend());
        modWheel->setValueFromHost (proc.getShownModWheel());
        updateEnabled();
        for (int o = 0; o < 4; ++o) if (srcType (o) != lastType[o]) { updateSourceUi(); tabs.repaint(); break; }
        view.refresh(); view.tickStatus();
        if (srcType (sel) == 1) { const int ti = tableIndex(); if (ti != lastTableIdx) { lastTableIdx = ti; repaint (640, Y (168), 70, 22); } }
        else if (wave[sel]->getIndex() != lastWave) { lastWave = wave[sel]->getIndex(); repaint (450, Y (204), 380, 176); }
        if (filterType->getIndex() != lastFilter) { lastFilter = filterType->getIndex(); repaint (1025, Y (181), 70, 20); }
    }

    // ------------------------------------------------------------------------------
    //  Dessin
    // ------------------------------------------------------------------------------
    static void text (juce::Graphics& g, const juce::String& t, float x, float y, float w, float h, float size,
                      juce::Colour c, juce::Justification j, bool bold = true, float tracking = 0.0f)
    {
        g.setColour (c); g.setFont (font (size, bold, tracking));
        g.drawText (t, juce::Rectangle<float> (x, y, w, h), j, false);
    }
    // texte centré en (cx, cy) – coordonnées de la maquette
    static void ctext (juce::Graphics& g, const juce::String& t, float cx, float cy, float w, float size, juce::Colour c, bool bold = true, float tracking = 0.0f)
    {
        text (g, t, cx - w * 0.5f, cy - 9.0f, w, 18.0f, size, c, juce::Justification::centred, bold, tracking);
    }

    void drawPanel (juce::Graphics& g, R r, const juce::String& title)
    {
        g.setColour (panelShadow.withAlpha (0.45f)); g.fillRoundedRectangle (r.translated (0, 3), 6.0f);
        g.setColour (panel); g.fillRoundedRectangle (r, 6.0f);
        g.setColour (panelEdge); g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
        if (title.isEmpty()) return;
        auto bar = r.withHeight (28.0f).reduced (1.0f);
        g.setColour (headerStrip); g.fillRoundedRectangle (bar, 5.0f); g.fillRect (bar.withTop (bar.getBottom() - 6.0f));
        text (g, title, r.getX() + 12, r.getY(), r.getWidth() - 20, 28, 14.5f, accentText, juce::Justification::centredLeft, true, 0.06f);
    }

    void drawWood (juce::Graphics& g, R r)
    {
        g.setGradientFill (juce::ColourGradient (woodLight, r.getX(), 0, woodMid, r.getRight(), 0, false));
        g.fillRect (r);
        juce::Random rnd (7);
        for (float y = r.getY(); y < r.getBottom(); y += 4.0f)
        {
            g.setColour (woodDark.withAlpha (0.10f + 0.20f * rnd.nextFloat()));
            g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
        }
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.drawRect (r, 1.0f);
    }

    void paint (juce::Graphics& g) override
    {
        const float W = (float) getWidth(), H = (float) getHeight();
        g.setGradientFill (juce::ColourGradient (bgTop, 0, 0, bgBottom, 0, H, false));
        g.fillAll();

        // ---- en-tête (absolu) --------------------------------------------------------
        g.setColour (topBar); g.fillRect (0.0f, 0.0f, W, 62.0f);
        g.setColour (accent); g.fillRect (0.0f, 61.0f, W, 2.0f);
        text (g, "PLEXIS LABS", 24, 10, 200, 14, 11.5f, accent, juce::Justification::centredLeft, true, 0.12f);
        text (g, "WOLFY WAVE", 23, 20, 330, 40, 38.0f, juce::Colour (0xfff2f5ff), juce::Justification::centredLeft, true, 0.04f);
        text (g, "4-SOURCE POLYPHONIC WAVETABLE SYNTHESIZER", 372, 29, 480, 20, 13.0f, textDim, juce::Justification::centredLeft, false, 0.08f);
        text (g, "PRESET", 760, 17, 84, 30, 13.0f, textDim, juce::Justification::centredRight, false);
        text (g, "VOICES", 1557, 12, 80, 16, 12.0f, textDim, juce::Justification::centredLeft, true);
        for (int i = 0; i < 12; ++i)
            PlexisLookAndFeel::drawLed (g, { 1557.0f + (float) i * 19.3f, 35.0f, 14.0f, 9.0f }, i < lastVoiceCount, false);

        // ---- joues de bois (absolues) ------------------------------------------------
        drawWood (g, { 0, 63, 12, 815 });
        drawWood (g, { 1788, 63, 12, 815 });

        // ---- tout le reste est décalé de -22 -------------------------------------------
        g.saveState();
        g.addTransform (juce::AffineTransform::translation (0.0f, -(float) kOff));

        drawPanel (g, { 20, 98, 215, 486 }, "CONTROLLERS");
        drawPanel (g, { 247, 98, 592, 486 }, "OSCILLATORS");
        drawPanel (g, { 851, 98, 150, 486 }, "MIXER");
        drawPanel (g, { 1013, 98, 408, 346 }, "MODIFIERS");
        drawPanel (g, { 1433, 98, 200, 346 }, "VOICES");
        drawPanel (g, { 1013, 456, 620, 128 }, "EFFECTS");
        drawPanel (g, { 1645, 98, 134, 486 }, "OUTPUT");
        drawPanel (g, { 20, 600, 215, 280 }, {});

        // ---- CONTROLLERS -----------------------------------------------------------------
        g.setColour (panelEdge); g.fillRect (34.0f, 311.0f, 187.0f, 1.0f); g.fillRect (34.0f, 488.0f, 187.0f, 1.0f);
        text (g, "LFO 1", 31, 323, 80, 20, 13.0f, accentText, juce::Justification::centredLeft, true, 0.1f);
        ctext (g, "SYNC", 187, 381, 74, 12.0f, PlexisTheme::text);
        ctext (g, "TRANSPOSE", 68, 531, 90, 11.0f, PlexisTheme::text, true, 0.04f);
        ctext (g, "BEND", 187, 531, 74, 11.0f, PlexisTheme::text, true, 0.04f);

        // ---- OSCILLATORS --------------------------------------------------------------------------
        {
            const bool wt = srcType (sel) == 1;
            if (wt)
            {
                const int ti = tableIndex();
                const juce::String cnt = ti < plexis::kNumFactoryTables ? juce::String (ti + 1).paddedLeft ('0', 2) + " / " + juce::String (plexis::kNumFactoryTables) : juce::String ("USER");
                ctext (g, cnt, 678, 179, 60, 12.0f, accentText, true, 0.04f);
                text (g, "WARP MODE", 618, 192, 100, 14, 10.5f, textDim, juce::Justification::centredLeft, true, 0.04f);
                text (g, "CHARACTER", 712, 314, 100, 14, 10.5f, textDim, juce::Justification::centredLeft, true, 0.04f);
            }
            else
            {
                ctext (g, "WAVEFORM", 292, 207, 100, 11.0f, textDim, true, 0.04f);
                ctext (g, "SHAPE", 375, 207, 100, 11.0f, textDim, true, 0.04f);
                const R box (450.0f, Y (204) + (float) kOff, 377.0f, 172.0f);
                g.setColour (lcdBg); g.fillRoundedRectangle (box, 5.0f);
                g.setColour (panelEdge); g.drawRoundedRectangle (box.reduced (0.5f), 5.0f, 1.0f);
                g.setColour (juce::Colour (0xff1b2d4d));
                for (int i = 1; i < 4; ++i) g.fillRect (box.getX() + 8, box.getY() + box.getHeight() * (float) i / 4.0f, box.getWidth() - 16, 1.0f);
                auto path = makeSvgPath (waveSvg (wave[sel]->getIndex()), box.reduced (40.0f, 34.0f));
                g.setColour (accent.withAlpha (0.25f)); g.strokePath (path, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (accentText); g.strokePath (path, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour (panelEdge.withAlpha (0.8f)); g.fillRect (258.0f, 402.0f, 570.0f, 1.0f);
            text (g, "OSC " + juce::String (sel + 1), 259, 407, 80, 18, 13.0f, PlexisTheme::text, juce::Justification::centredLeft);
            ctext (g, "RANGE", 345, 421, 100, 11.0f, textDim, true, 0.04f);
            ctext (g, "LEVEL", 515, 421, 100, 11.0f, textDim, true, 0.04f);
            ctext (g, "ON", 580, 421, 60, 11.0f, textDim, true, 0.04f);
            if (sel > 0) ctext (g, "FREQUENCY", 430, 421, 100, 11.0f, textDim, true, 0.04f);
            else { ctext (g, "TUNING", 430, 441, 80, 10.5f, textDim, false); ctext (g, "REFERENCE", 430, 454, 80, 10.5f, textDim, false); }
            if (sel == 1 || sel == 2) ctext (g, "OSC 1 MASTER", 685, 421, 100, 11.0f, textDim, true, 0.04f);
        }
        g.setColour (panelEdge.withAlpha (0.8f)); g.fillRect (258.0f, 500.0f, 570.0f, 1.0f);
        text (g, u8 ("PWM \xc2\xb7 SHAPE MOD"), 259, 508, 200, 18, 11.5f, accentText, juce::Justification::centredLeft, true, 0.06f);
        g.setColour (panelEdge); g.fillRect (625.0f, 508.0f, 1.0f, 66.0f);
        text (g, "X-MOD", 645, 508, 120, 18, 11.5f, accentText, juce::Justification::centredLeft, true, 0.06f);

        // ---- MIXER -----------------------------------------------------------------------------
        ctext (g, "NOISE", 926, 142, 120, 15.0f, PlexisTheme::text);
        g.setColour (panelEdge); g.fillRect (865.0f, 328.0f, 122.0f, 1.0f);
        ctext (g, "FEEDBACK", 926, 340, 130, 15.0f, PlexisTheme::text);
        ctext (g, u8 ("sortie \xe2\x86\x92 filtre"), 926, 359, 130, 12.0f, textDim, false);
        {
            const R led (880.0f, 503.0f, 9.0f, 9.0f);
            g.setColour (overloadHold > 0 ? ledOn.withAlpha (0.3f) : juce::Colours::transparentBlack); g.fillEllipse (led.expanded (3.0f));
            g.setColour (overloadHold > 0 ? ledOn : ledOff); g.fillEllipse (led);
            g.setColour (juce::Colours::black); g.drawEllipse (led, 1.0f);
            text (g, "OVERLOAD", 896, 500, 70, 15, 10.5f, textDim.brighter (0.2f), juce::Justification::centredLeft);
        }

        // ---- MODIFIERS ----------------------------------------------------------------------------
        {
            const char* fn[] = { "LADDER 24", "LADDER 12", "BAND-PASS" };
            ctext (g, fn[juce::jlimit (0, 2, filterType->getIndex())], 1055, 181, 80, 12.0f, PlexisTheme::text);
        }
        g.setColour (panelEdge); g.fillRect (1025.0f, 237.0f, 384.0f, 1.0f); g.fillRect (1025.0f, 336.0f, 384.0f, 1.0f);
        text (g, "FILTER CONTOUR", 1025, 241, 250, 22, 13.0f, accentText, juce::Justification::centredLeft, true, 0.1f);
        text (g, "LOUDNESS CONTOUR", 1025, 340, 250, 22, 13.0f, accentText, juce::Justification::centredLeft, true, 0.1f);

        // ---- VOICES ---------------------------------------------------------------------------------
        ctext (g, u8 ("VOICES 1\xe2\x80\x93" "12"), 1591, 165, 90, 11.0f, PlexisTheme::text);
        ctext (g, "UNISON", 1591, 213, 90, 11.0f, PlexisTheme::text);

        // ---- EFFECTS ---------------------------------------------------------------------------------
        text (g, "DISTORTION", 1030, 490, 160, 18, 11.5f, accentText, juce::Justification::centredLeft, true, 0.06f);
        g.setColour (panelEdge); g.fillRect (1318.0f, 488.0f, 1.0f, 86.0f);
        text (g, "CHORUS", 1335, 490, 120, 18, 11.5f, accentText, juce::Justification::centredLeft, true, 0.06f);

        // ---- OUTPUT --------------------------------------------------------------------------------------
        ctext (g, "L", 1697, 553, 20, 11.0f, textDim);
        ctext (g, "R", 1727, 553, 20, 11.0f, textDim);

        // ---- panneau de jeu --------------------------------------------------------------------------------
        text (g, "GLIDE", 35, 696, 100, 16, 12.0f, PlexisTheme::text, juce::Justification::centredLeft);
        text (g, "RELEASE", 35, 744, 100, 16, 12.0f, PlexisTheme::text, juce::Justification::centredLeft);
        ctext (g, "PITCH", 124, 851, 60, 12.0f, PlexisTheme::text);
        ctext (g, "MOD", 193, 851, 60, 12.0f, PlexisTheme::text);

        g.restoreState();
    }

    // ------------------------------------------------------------------------------------------------
    WolfyWaveProcessor& proc;
    PlexisLookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };
    std::vector<std::unique_ptr<juce::Component>> owned;

    Knob *tune{}, *glide{}, *modMix{}, *lfoRate{}, *lfoDelay{}, *cutoff{}, *emphasis{}, *contour{},
         *detune{}, *spread{}, *drift{}, *velAmp{}, *volume{}, *pwmInt{}, *lfo2{}, *xmod{},
         *noiseKnob{}, *fbKnob{}, *distAmt{}, *distTone{}, *distLevel{}, *chRate{}, *chMix{};
    Knob *range[4] {}, *freq[4] {}, *shape[4] {}, *level[4] {}, *fltKnob[5] {}, *ldKnob[5] {};
    IconSelector *wave[4] {}, *lfoWave{}, *filterType{};
    RockerSwitch *on[4] {}, *noiseOn{}, *fbOn{}, *distOn{}, *glideOn{}, *releaseOn{};
    LedToggle *pwm[4] {}, *oscMod{}, *osc4Ctrl{}, *sync2{}, *ring2{}, *sync3{}, *ring3{}, *lo4{}, *kbd4{},
              *kbd1{}, *kbd2{}, *filterMod{}, *legato{}, *autoDamp{}, *a440{}, *limiter{};
    LcdChoice *lfoSync{}, *transpose{}, *bend{}, *polyphony{}, *unison{};
    RadioGrid *pwmSource{}, *voiceMode{};
    ChorusPad *chorus1{}, *chorus2{};
    NoiseColorStrip* noiseColor{};
    Wheel *pitchWheel{}, *modWheel{};
    LevelMeter meterL, meterR;
    SourceTabs tabs; WavetableView view; ActionButton importBtn { "IMPORT WAV" };
    ChevronButton tPrev { true }, tNext { false };
    LcdChoice *typeBox[4] {}, *tableBox[4] {};
    Knob *wtPos[4] {}, *wtPhase[4] {}, *wtSmooth[4] {}, *warpAmt[4] {};
    LcdChoice* warpMode[4] {};
    RadioGrid* wtChar[4] {};
    std::unique_ptr<juce::FileChooser> chooser;
    int sel = 0, lastType[4] { -1, -1, -1, -1 }, lastTableIdx = -1, lastWave = -1;
    float shownL = 0.0f, shownR = 0.0f;

    juce::ComboBox presetBox;
    ChevronButton prevBtn { true }, nextBtn { false };
    juce::MidiKeyboardComponent keyboard;
    int lastVoiceCount = 0, lastProgram = -1, overloadHold = 0, lastFilter = -1;
    bool lastMono = true;
};

// =====================================================================================
WolfyWaveEditor::WolfyWaveEditor (WolfyWaveProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    content = std::make_unique<Content> (p);
    addAndMakeVisible (*content);

    const float scale = juce::jlimit (0.5f, 1.5f, (float) (double) p.apvts.state.getProperty ("uiScale", 0.8));
    setResizable (true, true);
    setResizeLimits (900, 450, 2700, 1350);
    getConstrainer()->setFixedAspectRatio ((double) kLogicalW / (double) kLogicalH);
    setSize (juce::roundToInt ((float) kLogicalW * scale), juce::roundToInt ((float) kLogicalH * scale));
}

WolfyWaveEditor::~WolfyWaveEditor() = default;

void WolfyWaveEditor::paint (juce::Graphics& g) { g.fillAll (PlexisTheme::bgBottom); }

void WolfyWaveEditor::resized()
{
    const float sc = (float) getWidth() / (float) kLogicalW;
    content->setTransform (juce::AffineTransform::scale (sc));
    content->setBounds (0, 0, kLogicalW, kLogicalH);
    proc.apvts.state.setProperty ("uiScale", (double) sc, nullptr);
}

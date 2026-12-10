// Test headless du processeur Wolfy Wave : tables, import .wav, état (hors hôte). Cible CMake : WolfyHeadlessTest (-DWOLFY_BUILD_HEADLESS_TEST=ON)
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "PluginProcessor.h"
#include <cstdio>
#include <thread>
#include <chrono>
static int failures = 0;
#define CHECK(c, ...) do { bool ok_ = (c); std::printf ("[%s] ", ok_ ? " OK " : "FAIL"); std::printf (__VA_ARGS__); std::printf ("\n"); if (! ok_) ++failures; } while (0)

static void setP (WolfyWaveProcessor& p, const char* id, float plain) { auto* prm = p.apvts.getParameter (id); prm->setValueNotifyingHost (prm->convertTo0to1 (plain)); }

struct Out { std::vector<float> L; double rms = 0, peak = 0; };
static Out render (WolfyWaveProcessor& p, int note, int blocks)
{
    Out o; juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.9f), 0);
    for (int b = 0; b < blocks; ++b)
    {
        buf.clear(); p.processBlock (buf, midi); midi.clear();
        for (int i = 0; i < 512; ++i) { o.L.push_back (buf.getSample (0, i)); }
    }
    for (float v : o.L) { o.rms += v * v; o.peak = std::max (o.peak, (double) std::abs (v)); }
    o.rms = std::sqrt (o.rms / (double) o.L.size()); return o;
}
static void off (WolfyWaveProcessor& p) { juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::allNotesOff (1), 0); p.processBlock (buf, m); for (int i = 0; i < 40; ++i) { buf.clear(); juce::MidiBuffer e; p.processBlock (buf, e); } }
static bool waitFor (std::function<bool()> f) { for (int i = 0; i < 200; ++i) { if (f()) return true; std::this_thread::sleep_for (std::chrono::milliseconds (20)); } return false; }
static double diff (const Out& a, const Out& b) { double d = 0; for (size_t i = 0; i < std::min (a.L.size(), b.L.size()); ++i) d = std::max (d, (double) std::abs (a.L[i] - b.L[i])); return d; }

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::File tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("wolfy_headless"); tmp.createDirectory();

    WolfyWaveProcessor a; a.setPlayConfigDetails (0, 2, 48000, 512); a.prepareToPlay (48000, 512);
    CHECK (a.apvts.state.getType().toString() == "WolfyWaveState", "processeur construit (%d parametres)", (int) a.getParameters().size());

    setP (a, "src1Type", 0); Out va = render (a, 57, 20); off (a);
    CHECK (va.rms > 0.01, "VA par defaut : rms %.3f", va.rms);

    // WT : table par defaut (2) deja prete apres prepareToPlay
    setP (a, "src1Type", 1); setP (a, "src1Position", 0.5f);
    Out wt1 = render (a, 57, 20); off (a);
    CHECK (wt1.rms > 0.01 && diff (va, wt1) > 0.05, "source WT, table par defaut : rms %.3f, differente du VA", wt1.rms);

    // changement de table : charge hors fil audio par le fil de chargement
    setP (a, "src1Table", 7);
    Out wt7; bool changed = waitFor ([&] { wt7 = render (a, 57, 10); off (a); return diff (wt1, wt7) > 0.05; });
    CHECK (changed && wt7.rms > 0.01, "changement de table (0 -> 7) pris en compte par le fil de chargement (rms %.3f)", wt7.rms);

    // import .wav : 8 trames de 2048, trame k = harmonique k+1
    {
        std::vector<float> eight; for (int k = 0; k < 8; ++k) for (int i = 0; i < 2048; ++i) eight.push_back (0.8f * (float) std::sin (6.283185307 * (k + 1) * i / 2048.0));
        juce::File f = tmp.getChildFile ("huit_trames.wav"); f.deleteFile();
        juce::WavAudioFormat fmt; std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (new juce::FileOutputStream (f), 44100.0, 1, 16, {}, 0));
        juce::AudioBuffer<float> wb (1, (int) eight.size()); wb.copyFrom (0, 0, eight.data(), (int) eight.size()); w->writeFromAudioSampleBuffer (wb, 0, wb.getNumSamples()); w.reset();
        juce::String msg; const bool ok = a.importWavetable (0, f, msg);
        CHECK (ok && a.getUserTableName (0) == "huit_trames", "import .wav : %s", msg.toRawUTF8());
        CHECK (std::lround (a.apvts.getRawParameterValue ("src1Table")->load()) == 30, "import : le parametre de table passe a USER");
        setP (a, "src1Position", 0.0f);
        Out u = render (a, 57, 20); off (a);
        CHECK (u.rms > 0.01, "table importee jouee (rms %.3f)", u.rms);

        juce::String bad; juce::File junk = tmp.getChildFile ("junk.wav"); junk.replaceWithText ("pas un wav du tout, vraiment pas un wav, rien du tout, 0123456789012345678901234567890123456789");
        CHECK (! a.importWavetable (1, junk, bad) && bad.isNotEmpty(), "import d'un fichier invalide refuse : %s", bad.toRawUTF8());

        // etat : sauvegarde / restauration dans une autre instance
        juce::MemoryBlock state; a.getStateInformation (state);
        CHECK (state.getSize() > 400000, "etat sauvegarde avec la table importee (%zu octets)", state.getSize());
        WolfyWaveProcessor b; b.setPlayConfigDetails (0, 2, 48000, 512); b.setStateInformation (state.getData(), (int) state.getSize()); b.prepareToPlay (48000, 512);
        CHECK (b.getUserTableName (0) == "huit_trames", "etat restaure : table importee retrouvee");
        Out ub = render (b, 57, 20); off (b);
        CHECK (std::abs (ub.rms / u.rms - 1.0) < 0.05 && ub.peak > 0.0, "etat restaure : meme niveau que l'original (rms %.4f contre %.4f ; les effets gardent un etat propre a chaque instance)", ub.rms, u.rms);

        // ancien etat (version 2, sans parametres wavetable ni table importee) : charge sans erreur, valeurs par defaut
        auto vt = a.apvts.copyState(); vt.setProperty ("stateVersion", 2, nullptr);
        for (auto* id : { "src1Table", "src1Position", "src1Phase", "src1Smooth", "src1Character" })
            for (int i = vt.getNumChildren() - 1; i >= 0; --i) if (vt.getChild (i).getProperty ("id").toString() == id) vt.removeChild (i, nullptr);
        auto xml = vt.createXml(); juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary (*xml, old);
        WolfyWaveProcessor c; c.setPlayConfigDetails (0, 2, 48000, 512); c.setStateInformation (old.getData(), (int) old.getSize()); c.prepareToPlay (48000, 512);
        CHECK (std::lround (c.apvts.getRawParameterValue ("src1Table")->load()) == 1 && c.getUserTableName (0).isEmpty(), "ancien etat (version 2) : valeurs par defaut, aucune table importee");
        Out oc = render (c, 57, 5); CHECK (oc.rms > 0.0, "ancien etat : le moteur sonne (rms %.3f)", oc.rms);
    }

    // type WT avec table USER absente : silence sans plantage
    {
        WolfyWaveProcessor d; d.setPlayConfigDetails (0, 2, 48000, 512); d.prepareToPlay (48000, 512);
        setP (d, "osc2On", 0); setP (d, "osc3On", 0); setP (d, "osc4On", 0);
        setP (d, "src1Type", 1); setP (d, "src1Table", 30);
        Out o; waitFor ([&] { o = render (d, 57, 6); off (d); return true; });
        std::this_thread::sleep_for (std::chrono::milliseconds (150)); o = render (d, 57, 8);
        CHECK (o.peak == 0.0, "table USER vide : silence (crete %.4f)", o.peak);
    }

    // WARP : les parametres srcNWarpMode / srcNWarpAmt atteignent le moteur (tous les modes, sortie saine)
    {
        WolfyWaveProcessor w; w.setPlayConfigDetails (0, 2, 48000, 512); w.prepareToPlay (48000, 512);
        setP (w, "osc2On", 0); setP (w, "osc3On", 0); setP (w, "osc4On", 0);
        setP (w, "src1Type", 1); setP (w, "src1Table", 2); setP (w, "src1Position", 0.5f);
        // Le moteur a de l'alea propre a chaque note (derive analogique, phases d'unisson) : le niveau varie d'un rendu
        // identique a l'autre (mesure : x0,5 a x1,6). On compare donc des moyennes de rms sur 10 notes.
        auto meanRms = [&] (int n) { double a = 0; for (int k = 0; k < n; ++k) { a += render (w, 57, 12).rms; off (w); } return a / n; };
        Out base; waitFor ([&] { base = render (w, 57, 12); off (w); return base.rms > 0.005; });
        std::this_thread::sleep_for (std::chrono::milliseconds (300));
        const double mOff = meanRms (10);
        setP (w, "src1WarpMode", 3); setP (w, "src1WarpAmt", 0.0f);
        const double mNeutral = meanRms (10);
        CHECK (std::abs (mNeutral / mOff - 1.0) < 0.3, "WARP AMT = 0 : meme niveau moyen que sans WARP via le processeur (%.4f contre %.4f ; la neutralite exacte est verifiee au niveau source)", mNeutral, mOff);
        bool all = true, differs = true;
        for (int m = 1; m <= 6; ++m)
        {
            setP (w, "src1WarpMode", (float) m); setP (w, "src1WarpAmt", 0.8f);
            Out o = render (w, 57, 12); off (w);
            all = all && o.rms > 0.005 && o.peak < 1.5; differs = differs && diff (base, o) > 0.02;
        }
        CHECK (all && differs, "WARP : 6 modes joues via le processeur, sains et audibles");
    }

    std::printf (failures ? "\n%d ECHEC(S)\n" : "\nTOUS LES TESTS HEADLESS PASSENT\n", failures);
    return failures ? 1 : 0;
}

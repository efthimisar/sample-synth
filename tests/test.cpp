// Runs the processor without a host: sound, folder, project, swapping under held keys, window picture. Usage: ss_test <out folder>
#include "../Source/Plugin.h"
#include "../Source/Editor.h"
#include <iostream>
using namespace juce;
static int bad = 0;
static void check (bool ok, const String& what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n"; if (! ok) ++bad; }
static void settle (SampleSynth& p) { for (int i = 0; i < 400; ++i) { p.pump(); Thread::sleep (5); if (! p.isBusy()) { p.pump(); if (! p.isBusy()) return; } } }
static AudioBuffer<float> play (SampleSynth& p, double secs, std::function<void (int64, MidiBuffer&)> ev, std::function<void (int64)> between = {}, int bs = 256)
{
    AudioBuffer<float> all (2, (int) (secs * 48000)), b (2, bs); all.clear();
    for (int at = 0; at + bs <= all.getNumSamples(); at += bs)
    {
        MidiBuffer m; if (ev) ev (at, m); if (between) between (at);
        p.processBlock (b, m);
        for (int c = 0; c < 2; ++c) all.copyFrom (c, at, b, c, 0, bs);
    }
    return all;
}
static void at (MidiBuffer& m, int64 pos, double t, MidiMessage msg) { const auto s = (int64) (t * 48000); if (s >= pos && s < pos + 256) m.addEvent (msg, (int) (s - pos)); }
static void save (const File& f, const AudioBuffer<float>& b) { f.deleteFile(); WavAudioFormat w; std::unique_ptr<AudioFormatWriter> o (w.createWriterFor (new FileOutputStream (f), 48000, 2, 16, {}, 0)); o->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
static float jump (const AudioBuffer<float>& b, int from, int to) { float j = 0; for (int i = from + 1; i < to; ++i) j = jmax (j, std::abs (b.getSample (0, i) - b.getSample (0, i - 1))); return j; }

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    const File out (argc > 1 ? argv[1] : "/tmp/ss_out"); out.createDirectory();
    const auto dir = out.getChildFile ("folder"); dir.deleteRecursively(); dir.getChildFile ("sub").createDirectory();
    {   // three files: mono 44.1 k, stereo 96 k, broken
        AudioBuffer<float> t (2, 96000); for (int i = 0; i < 96000; ++i) for (int c = 0; c < 2; ++c) t.setSample (c, i, 0.4f * std::sin (i * 2.0 * MathConstants<double>::pi * 440.0 / 96000.0));
        WavAudioFormat w;
        { std::unique_ptr<AudioFormatWriter> o (w.createWriterFor (new FileOutputStream (dir.getChildFile ("a tone 96k.wav")), 96000, 2, 24, {}, 0)); o->writeFromAudioSampleBuffer (t, 0, 96000); }
        { std::unique_ptr<AudioFormatWriter> o (w.createWriterFor (new FileOutputStream (dir.getChildFile ("sub/Ήχος μου.wav")), 44100, 1, 16, {}, 0)); o->writeFromAudioSampleBuffer (t, 0, 44100); }
        dir.getChildFile ("z broken.wav").replaceWithText ("not audio");
    }
    MemoryBlock state;
    {
        SampleSynth p; p.setRateAndBufferSizeDetails (48000, 256); p.prepareToPlay (48000, 256);
        const int ch[4][4] { { 60, 63, 67, 72 }, { 56, 60, 63, 68 }, { 55, 58, 63, 67 }, { 58, 62, 65, 70 } };
        auto t0 = Time::getHighResolutionTicks();
        auto a = play (p, 16, [&] (int64 pos, MidiBuffer& m) { for (int c = 0; c < 4; ++c) for (int n : ch[c]) { at (m, pos, 0.1 + c * 3.6, MidiMessage::noteOn (1, n, 0.8f)); at (m, pos, 0.1 + c * 3.6 + 3.5, MidiMessage::noteOff (1, n)); } });
        std::cout << "cpu of one core: " << 100.0 * Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0) / 16.0 << " %, peak " << a.getMagnitude (0, a.getNumSamples()) << "\n";
        save (out.getChildFile ("chords.wav"), a);
        check (a.getMagnitude (0, 4000) == 0.0f, "silent before the first key");
        check (a.getMagnitude (0, a.getNumSamples()) > 0.1f && a.getMagnitude (0, a.getNumSamples()) < 1.0f, "chords sound and do not clip");
        check (a.getMagnitude ((int) (15.2 * 48000), 9600) == 0.0f, "silent after release");
        { std::unique_ptr<AudioProcessorEditor> ed (p.createEditor()); ed->setSize (1980, 960); PNGImageFormat png; auto f = out.getChildFile ("window_init.png"); f.deleteFile(); FileOutputStream os (f); png.writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os); }
        p.setFolder (dir); settle (p);
        check (p.numSources() == 7, "folder read: " + String (p.numSources()) + " sounds");
        for (int s = 1; s < 4; ++s) *p.level[s] = 0.0f;
        *p.level[0] = 10.0f;
        play (p, 0.3, {});
        for (int i = 0; i < 4; ++i) p.stepSound (0, 1);
        settle (p);
        check (p.slotName (0) == "a tone 96k", "step to file: " + p.slotName (0) + " / " + p.sound[0]->getCurrentValueAsText());
        auto b = play (p, 0.8, [] (int64 pos, MidiBuffer& m) { at (m, pos, 0.05, MidiMessage::noteOn (1, 60, 1.0f)); });
        int z = 0; for (int i = 12000; i < 36000; ++i) if (b.getSample (0, i) >= 0 && b.getSample (0, i - 1) < 0) ++z;
        check (std::abs (z - 220) <= 1, "original pitch on key 60: " + String (z * 2) + " Hz");
        check (jump (b, 0, 36000) < 0.05f, "no click at the attack");
        // swap under the held key
        p.stepSound (0, 1); settle (p);
        check (p.slotName (0) == String (CharPointer_UTF8 ("Ήχος μου")), "Greek name, subfolder, mono 44.1 k: " + p.slotName (0));
        auto c = play (p, 0.5, [] (int64 pos, MidiBuffer& m) { at (m, pos, 0.45, MidiMessage::noteOff (1, 60)); });
        check (c.getMagnitude (9600, 9600) > 0.1f, "held key plays the new sound at once");
        check (jump (c, 0, 20000) < 0.05f, "no click while swapping, largest step " + String (jump (c, 0, 20000)));
        p.stepSound (0, 1); settle (p);
        check (p.slotMissing (0), "broken file is reported, not played");
        p.sound[0]->setValueNotifyingHost (1.0f); settle (p);
        check (roundToInt (p.sound[0]->convertFrom0to1 (p.sound[0]->getValue())) == 6, "turning past the last file stops at the last");
        p.stepSound (0, -1); p.stepSound (3, 1); settle (p); *p.level[2] = 3.3f;
        p.getStateInformation (state);
        std::unique_ptr<AudioProcessorEditor> ed (p.createEditor());
        ed->setSize (1320, 640); settle (p); Thread::sleep (20); MessageManager::getInstance()->runDispatchLoopUntil (150);
        PNGImageFormat png; auto f = out.getChildFile ("window.png"); f.deleteFile(); FileOutputStream os (f); png.writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os);
    }
    {
        dir.getChildFile ("0 new first.wav").replaceWithText ("x");     // the list moves by one
        SampleSynth p; p.setRateAndBufferSizeDetails (48000, 256); p.prepareToPlay (48000, 256);
        p.setStateInformation (state.getData(), (int) state.getSize());
        auto b = play (p, 0.3, [] (int64 pos, MidiBuffer& m) { at (m, pos, 0.0, MidiMessage::noteOn (1, 60, 1.0f)); });
        check (b.getMagnitude (0, 14000) > 0.05f, "project sounds at once, before the folder is read");
        settle (p);
        check (p.slotName (0) == String (CharPointer_UTF8 ("Ήχος μου")) && p.slotName (3) == "a tone 96k" && std::abs (p.level[2]->get() - 3.3f) < 0.001f, "project comes back: " + p.slotName (0) + ", " + p.slotName (3) + ", " + String (p.level[2]->get()));
        check (roundToInt (p.sound[0]->convertFrom0to1 (p.sound[0]->getValue())) == 6, "position follows the sound when the folder changes");
        dir.getChildFile ("sub").deleteRecursively();
        SampleSynth q; q.prepareToPlay (48000, 256); q.setStateInformation (state.getData(), (int) state.getSize()); settle (q);
        check (q.slotMissing (0) && q.slotName (0) == String (CharPointer_UTF8 ("Ήχος μου")), "deleted file: name stays, marked missing");
        MemoryBlock again; q.getStateInformation (again); check (again == state, "saving again does not lose the missing file");
    }
    // stress: random knobs, notes and block sizes
    {
        SampleSynth p; p.prepareToPlay (44100, 512); settle (p); Random r (3); float peak = 0; bool finite = true;
        for (int i = 0; i < 6000; ++i)
        {
            MidiBuffer m; const int n = 1 + r.nextInt (512);
            if (r.nextInt (3) == 0) m.addEvent (r.nextInt (3) ? MidiMessage::noteOn (1, r.nextInt (128), r.nextFloat()) : MidiMessage::noteOff (1, r.nextInt (128)), r.nextInt (n));
            if (r.nextInt (40) == 0) m.addEvent (MidiMessage::controllerEvent (1, 64, r.nextInt (128)), 0);
            if (r.nextInt (20) == 0) p.stepSound (r.nextInt (4), r.nextBool() ? 1 : -1);
            if (r.nextInt (10) == 0) *p.level[r.nextInt (4)] = r.nextFloat() * 10.0f;
            if (i % 8 == 0) p.pump();
            AudioBuffer<float> b (2, n); p.processBlock (b, m);
            for (int k = 0; k < n; ++k) finite = finite && std::isfinite (b.getSample (0, k));
            peak = jmax (peak, b.getMagnitude (0, n));
        }
        check (finite && peak <= 1.0f, "stress: finite, peak " + String (peak));
    }
    std::cout << (bad ? "FAILED " + String (bad) : String ("all passed")) << "\n";
    return bad;
}

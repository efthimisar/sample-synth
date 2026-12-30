#include "Plugin.h"
#include "Editor.h"
#include <BinaryData.h>
using namespace juce;

const char* const ss::builtInNames[ss::numBuiltIn] { "Glass", "Voices", "Kalimba", "Rain" };

namespace
{
struct SoundParam : AudioParameterInt   // position in the list of sounds
{
    SoundParam (SampleSynth& o, int s) : AudioParameterInt (ParameterID ("sound" + String (s + 1), 1), "Sound " + String (s + 1), 0, ss::maxFiles - 1, s), owner (o), slot (s) {}
    bool isDiscrete() const override { return true; }
    String getText (float v, int) const override { return owner.soundText (slot, roundToInt (convertFrom0to1 (v))); }
    SampleSynth& owner; int slot;
};
}

SampleSynth::SampleSynth()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)), Thread ("Sample Synth loader")
{
    formats.registerBasicFormats();
    for (int i = 0; i < ss::numSlots; ++i) addParameter (sound[i] = new SoundParam (*this, i));
    for (int i = 0; i < ss::numSlots; ++i)
        addParameter (level[i] = new AudioParameterFloat (ParameterID ("level" + String (i + 1), 1), "Level " + String (i + 1), NormalisableRange<float> (0.0f, 10.0f), 8.0f,
                                                          AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " "; })));   // the space keeps Flow from adding a second decimal
    for (int b = 0; b < ss::numBuiltIn; ++b) list.push_back ({ b, {} });
    if (auto s = openSettings()) folder = File (s->getValue ("folder", File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Sample Synth").getFullPathName()));
    for (int i = 0; i < ss::numSlots; ++i) { applied[i] = i; setSample (i, list[(size_t) i], load (list[(size_t) i])); }
    scanWanted = true; scanning = true;
    startThread();
    startTimerHz (30);
}
SampleSynth::~SampleSynth() { stopTimer(); stopThread (10000); }

std::unique_ptr<PropertiesFile> SampleSynth::openSettings() const
{
    PropertiesFile::Options o;
    o.applicationName = "Sample Synth"; o.filenameSuffix = "settings"; o.folderName = "Prisma Audio"; o.osxLibrarySubFolder = "Application Support";
    return std::make_unique<PropertiesFile> (o);
}

// ---------------------------------------------------------------- files
ss::Sample::Ptr SampleSynth::load (const ss::Source& s)
{
    std::unique_ptr<AudioFormatReader> r;
    if (s.builtIn >= 0)
    {
        static const char* const data[] { BinaryData::Glass_flac, BinaryData::Voices_flac, BinaryData::Kalimba_flac, BinaryData::Rain_flac };
        static const int size[] { BinaryData::Glass_flacSize, BinaryData::Voices_flacSize, BinaryData::Kalimba_flacSize, BinaryData::Rain_flacSize };
        r.reset (formats.createReaderFor (std::make_unique<MemoryInputStream> (data[s.builtIn], (size_t) size[s.builtIn], false)));
    }
    else r.reset (formats.createReaderFor (s.file));
    if (r == nullptr || r->lengthInSamples < 2 || r->sampleRate < 1000.0 || r->numChannels < 1) return {};
    ss::Sample::Ptr out = new ss::Sample();
    const int n = (int) jmin (r->lengthInSamples, (int64) (r->sampleRate * 120.0));   // the first two minutes
    out->rate = r->sampleRate; out->length = n;
    out->audio.setSize (2, n + 4); out->audio.clear();
    if (! r->read (&out->audio, 0, n, 0, true, true)) return {};
    if (r->numChannels == 1) out->audio.copyFrom (1, 0, out->audio, 0, 0, n);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i) if (! std::isfinite (out->audio.getSample (c, i))) out->audio.setSample (c, i, 0.0f);
    const int f = jmin (n / 2, (int) (r->sampleRate * 0.005));
    out->audio.applyGainRamp (n - f, f, 1.0f, 0.0f);         // a file cut in the middle of a wave must not click at its end
    float top = 1.0e-5f;
    for (int p = 0; p < ss::numPeaks; ++p)
    {
        const int a = (int) ((int64) n * p / ss::numPeaks), b = jmax (a + 1, (int) ((int64) n * (p + 1) / ss::numPeaks));
        out->peaks[(size_t) p] = std::pow (jmax (out->audio.getRMSLevel (0, a, jmin (b, n) - a), out->audio.getRMSLevel (1, a, jmin (b, n) - a)), 0.6f);
        top = jmax (top, out->peaks[(size_t) p]);
    }
    for (auto& p : out->peaks) p /= top;
    return out;
}
void SampleSynth::setSample (int slot, const ss::Source& src, ss::Sample::Ptr s)
{
    {
        const ScopedLock l (lock);
        source[slot] = src; missing[slot] = s == nullptr; shown[slot] = s;
        if (s != nullptr) pool.add (s);
    }
    { const SpinLock::ScopedLockType l (swapLock); next[slot] = s; hasNext[slot] = true; }
    ++uiVersion;
}
void SampleSynth::loadLater (int slot, const ss::Source& src)
{
    const ScopedLock l (lock);
    if (! request[slot].wanted) ++pending;
    request[slot] = { true, src };
    source[slot] = src; missing[slot] = false;
    notify();
}
int SampleSynth::indexOf (const ss::Source& s) const
{
    for (size_t i = 0; i < list.size(); ++i) if (list[i] == s) return (int) i;
    return -1;
}
void SampleSynth::run()
{
    while (! threadShouldExit())
    {
        File dir; bool scan = false;
        { const ScopedLock l (lock); scan = scanWanted; scanWanted = false; dir = folder; }
        if (scan)
        {
            std::vector<ss::Source> found;
            for (int b = 0; b < ss::numBuiltIn; ++b) found.push_back ({ b, {} });
            Array<File> files;
            if (dir.isDirectory())
                for (const auto& e : RangedDirectoryIterator (dir, true, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3", File::findFiles | File::ignoreHiddenFiles))
                {
                    if (threadShouldExit()) return;
                    files.add (e.getFile());
                }
            struct ByPath { static int compareElements (const File& a, const File& b) { return a.getFullPathName().compareNatural (b.getFullPathName()); } } order;
            files.sort (order);
            for (const auto& f : files) if ((int) found.size() < ss::maxFiles) found.push_back ({ -1, f });
            const ScopedLock l (lock);
            if (! scanWanted) { list = std::move (found); listReady = true; needSync = true; scanning = false; }
            ++uiVersion;
        }
        bool any = scan;
        for (int i = 0; i < ss::numSlots; ++i)
        {
            ss::Source src;
            { const ScopedLock l (lock); if (! request[i].wanted) continue; src = request[i].src; }
            any = true;
            auto s = load (src);
            const ScopedLock l (lock);
            if (request[i].src == src) { setSample (i, src, s); request[i].wanted = false; --pending; }   // otherwise a newer one is waiting
        }
        if (! any) wait (-1);
    }
}
void SampleSynth::timerCallback()
{
    {
        const ScopedLock l (lock);
        for (int i = pool.size(); --i >= 0;) if (pool.getObjectPointerUnchecked (i)->getReferenceCount() == 1) pool.remove (i);
    }
    int set[ss::numSlots]; std::fill (std::begin (set), std::end (set), -1);
    {
        const ScopedLock l (lock);
        if (! listReady) return;
        const int count = (int) list.size();
        for (int i = 0; i < ss::numSlots; ++i)
        {
            const int v = roundToInt (sound[i]->convertFrom0to1 (sound[i]->getValue()));
            if (needSync)       // new list or loaded project: the sound stays, its position follows
            {
                const int at = indexOf (source[i]);
                if (v == applied[i].load()) { if (at >= 0 && at != v) { applied[i] = at; set[i] = at; } continue; }
            }
            if (v == applied[i].load()) continue;
            const int want = jmin (v, count - 1);
            if (want != v) set[i] = want;
            const bool same = want == applied[i].load();
            applied[i] = want;
            if (! same) loadLater (i, list[(size_t) want]);
        }
        needSync = false;
    }
    for (int i = 0; i < ss::numSlots; ++i)
        if (set[i] >= 0) { sound[i]->setValueNotifyingHost (sound[i]->convertTo0to1 ((float) set[i])); ++uiVersion; }
}
void SampleSynth::stepSound (int slot, int delta)
{
    const int v = roundToInt (sound[slot]->convertFrom0to1 (sound[slot]->getValue()));
    const int to = jlimit (0, numSources() - 1, v + delta);
    if (to == v) return;
    sound[slot]->beginChangeGesture();
    sound[slot]->setValueNotifyingHost (sound[slot]->convertTo0to1 ((float) to));
    sound[slot]->endChangeGesture();
}
int SampleSynth::numSources() const { const ScopedLock l (lock); return (int) list.size(); }
String SampleSynth::slotName (int s) const { const ScopedLock l (lock); return source[s].name(); }
bool SampleSynth::slotMissing (int s) const { const ScopedLock l (lock); return missing[s]; }
std::array<float, ss::numPeaks> SampleSynth::slotPeaks (int s) const { const ScopedLock l (lock); return shown[s] != nullptr ? shown[s]->peaks : std::array<float, ss::numPeaks> {}; }
String SampleSynth::soundText (int slot, int index) const
{
    const ScopedLock l (lock);
    if (index == applied[slot].load() || list.empty()) return source[slot].name();
    return list[(size_t) jlimit (0, (int) list.size() - 1, index)].name();
}
File SampleSynth::getFolder() const { const ScopedLock l (lock); return folder; }
void SampleSynth::setFolder (const File& f)
{
    { const ScopedLock l (lock); folder = f; }
    if (auto s = openSettings()) { s->setValue ("folder", f.getFullPathName()); s->saveIfNeeded(); }
    rescan();
}
void SampleSynth::rescan() { { const ScopedLock l (lock); scanWanted = true; scanning = true; } notify(); }

// ---------------------------------------------------------------- project
void SampleSynth::getStateInformation (MemoryBlock& out)
{
    XmlElement x ("SAMPLESYNTH");
    x.setAttribute ("version", 1);
    for (int i = 0; i < ss::numSlots; ++i)
    {
        auto* e = x.createNewChildElement ("SLOT");
        const ScopedLock l (lock);
        if (source[i].builtIn >= 0) e->setAttribute ("builtin", ss::builtInNames[source[i].builtIn]);
        else e->setAttribute ("file", source[i].file.getFullPathName());
        e->setAttribute ("level", (double) level[i]->get());
    }
    copyXmlToBinary (x, out);
}
void SampleSynth::setStateInformation (const void* data, int size)
{
    const auto x = getXmlFromBinary (data, size);
    if (x == nullptr || ! x->hasTagName ("SAMPLESYNTH")) return;
    int i = 0;
    for (auto* e : x->getChildWithTagNameIterator ("SLOT"))
    {
        if (i >= ss::numSlots) break;
        ss::Source src;
        for (int b = 0; b < ss::numBuiltIn; ++b) if (e->getStringAttribute ("builtin") == ss::builtInNames[b]) src.builtIn = b;
        const auto path = e->getStringAttribute ("file");
        if (src.builtIn < 0 && File::isAbsolutePath (path)) src.file = File (path);
        else if (src.builtIn < 0) src.builtIn = i;
        auto s = load (src);      // here and now, so that a project that renders at once already has its sounds
        int at;
        {
            const ScopedLock l (lock);
            if (request[i].wanted) { request[i].wanted = false; request[i].src = {}; --pending; }
            setSample (i, src, s);
            at = indexOf (src);
            if (at < 0) at = roundToInt (sound[i]->convertFrom0to1 (sound[i]->getValue()));
            applied[i] = at;
            needSync = true;
        }
        sound[i]->setValueNotifyingHost (sound[i]->convertTo0to1 ((float) at));
        level[i]->setValueNotifyingHost (level[i]->convertTo0to1 ((float) e->getDoubleAttribute ("level", 8.0)));
        ++i;
    }
}

// ---------------------------------------------------------------- sound
void SampleSynth::prepareToPlay (double rate, int block)
{
    sr = rate;
    gainBuf.setSize (ss::numSlots, jmax (block, 64));
    for (auto& v : voices) { v.on = false; v.note = -1; for (int s = 0; s < ss::numSlots; ++s) { v.now[s] = {}; v.old[s] = {}; } }
    for (int s = 0; s < ss::numSlots; ++s)
    {
        gain[s].reset (rate, 0.02);
        const float k = level[s]->get() * 0.1f;
        gain[s].setCurrentAndTargetValue (k * k);
    }
    pedal = false;
}
void SampleSynth::release (Voice& v, double seconds)
{
    const float step = (float) (-1.0 / (seconds * sr));
    if (! v.releasing || step < v.step) v.step = step;
    v.releasing = true; v.down = v.held = false;
}
void SampleSynth::noteOn (int note, float velocity)
{
    for (auto& v : voices) if (v.on && v.note == note && ! v.releasing) release (v, 0.06);
    int sounding = 0; Voice* oldest = nullptr; Voice* free = nullptr;
    for (auto& v : voices)
    {
        if (! v.on) { if (free == nullptr) free = &v; continue; }
        if (! v.releasing) { ++sounding; if (oldest == nullptr || (int32) (v.age - oldest->age) < 0) oldest = &v; }
    }
    if (sounding >= maxKeys && oldest != nullptr) release (*oldest, 0.02);
    if (free == nullptr)
    {
        for (auto& v : voices) if (v.releasing && (free == nullptr || v.env < free->env)) free = &v;
        if (free == nullptr) return;
    }
    auto& v = *free;
    v.note = note; v.on = v.down = true; v.held = false; v.releasing = false; v.age = ++ageCounter;
    v.gain = 0.25f + 0.75f * velocity; v.env = 0.0f; v.step = (float) (1.0 / (0.002 * sr));
    for (int s = 0; s < ss::numSlots; ++s) { v.now[s] = { current[s], 0.0, 1.0f, 0.0f }; v.old[s] = {}; }
}
void SampleSynth::noteOff (int note)
{
    for (auto& v : voices)
        if (v.on && v.note == note && v.down) { v.down = false; if (pedal) v.held = true; else release (v, 0.35); }
}
void SampleSynth::handleMidi (const MidiMessage& m)
{
    if (m.isNoteOn()) noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff()) noteOff (m.getNoteNumber());
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff()) { pedal = false; for (auto& v : voices) if (v.on && v.held) release (v, 0.35); }
    else if (m.isAllNotesOff() || m.isAllSoundOff()) { pedal = false; for (auto& v : voices) if (v.on) release (v, m.isAllSoundOff() ? 0.005 : 0.35); }
}
void SampleSynth::mixPlay (Play& p, float* l, float* r, int count, double ratio, const float* g, const Voice& v, float env)
{
    if (p.sample == nullptr) return;
    const auto& s = *p.sample;
    const float* a = s.audio.getReadPointer (0); const float* b = s.audio.getReadPointer (1);
    const double inc = ratio * s.rate / sr;
    for (int i = 0; i < count; ++i)
    {
        const int k = (int) p.pos;
        if (k >= s.length || p.fade <= 0.0f) { p.sample = nullptr; return; }
        const float f = (float) (p.pos - k);
        auto read = [&] (const float* d)
        {
            const float x0 = k > 0 ? d[k - 1] : 0.0f, x1 = d[k], x2 = d[k + 1], x3 = d[k + 2];
            const float c1 = 0.5f * (x2 - x0), c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3, c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
            return ((c3 * f + c2) * f + c1) * f + x1;
        };
        env = jlimit (0.0f, 1.0f, env + v.step);
        const float w = 0.45f * g[i] * v.gain * env * (v.releasing ? env : 1.0f) * p.fade;
        l[i] += read (a) * w; r[i] += read (b) * w;
        p.pos += inc; p.fade = jmin (1.0f, p.fade + p.fadeStep);
    }
}
void SampleSynth::render (AudioBuffer<float>& out, int start, int count)
{
    auto* l = out.getWritePointer (0, start); auto* r = out.getWritePointer (1, start);
    for (auto& v : voices)
    {
        if (! v.on) continue;
        const double ratio = std::exp2 ((v.note - ss::rootNote) / 12.0);
        bool any = false;
        for (int s = 0; s < ss::numSlots; ++s)
        {
            mixPlay (v.now[s], l, r, count, ratio, gainBuf.getReadPointer (s, start), v, v.env);
            mixPlay (v.old[s], l, r, count, ratio, gainBuf.getReadPointer (s, start), v, v.env);
            any = any || v.now[s].sample != nullptr || v.old[s].sample != nullptr;
        }
        v.env = jlimit (0.0f, 1.0f, v.env + v.step * (float) count);
        if ((v.releasing && v.env <= 0.0f) || (! any && ! v.down && ! v.held)) { v.on = false; for (int s = 0; s < ss::numSlots; ++s) { v.now[s] = {}; v.old[s] = {}; } }
    }
}
void SampleSynth::processBlock (AudioBuffer<float>& buf, MidiBuffer& midi)
{
    ScopedNoDenormals nd;
    const int n = buf.getNumSamples();
    buf.clear();
    if (buf.getNumChannels() < 2 || n == 0) return;
    if (gainBuf.getNumSamples() < n) gainBuf.setSize (ss::numSlots, n, false, false, true);
    {
        const SpinLock::ScopedTryLockType l (swapLock);
        if (l.isLocked())
            for (int s = 0; s < ss::numSlots; ++s)
                if (hasNext[s])
                {
                    current[s] = next[s]; next[s] = nullptr; hasNext[s] = false;
                    for (auto& v : voices)      // keys that are held play the new sound at once
                        if (v.on)
                        {
                            v.old[s] = v.now[s]; v.old[s].fadeStep = (float) (-1.0 / (0.02 * sr));
                            v.now[s] = {};
                            if (! v.releasing) v.now[s] = { current[s], 0.0, 0.001f, (float) (1.0 / (0.003 * sr)) };
                        }
                }
    }
    for (int s = 0; s < ss::numSlots; ++s)
    {
        const float k = level[s]->get() * 0.1f;
        gain[s].setTargetValue (k * k);
        auto* g = gainBuf.getWritePointer (s);
        for (int i = 0; i < n; ++i) g[i] = gain[s].getNextValue();
    }
    int at = 0;
    for (const auto m : midi)
    {
        const int to = jlimit (at, n, m.samplePosition);
        if (to > at) render (buf, at, to - at);
        at = to;
        handleMidi (m.getMessage());
    }
    if (n > at) render (buf, at, n - at);
    for (int c = 0; c < 2; ++c)     // untouched up to 0.8, never above 1
    {
        auto* d = buf.getWritePointer (c);
        for (int i = 0; i < n; ++i)
        {
            const float a = std::abs (d[i]);
            if (a > 0.8f) d[i] = std::copysign (0.8f + 0.2f * std::tanh ((a - 0.8f) / 0.2f), d[i]);
        }
    }
}
AudioProcessorEditor* SampleSynth::createEditor() { return new SampleSynthEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SampleSynth(); }

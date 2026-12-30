#include "Editor.h"
#include <BinaryData.h>
using namespace juce;

namespace
{
const Colour back (0xff0a0b0f), panel (0xff111319), track (0xff262a34), ink (0xffe9ebf1), soft (0xffaeb4c2);
const Colour colours[ss::numSlots] { Colour (0xffd9774b), Colour (0xff4f9a8c), Colour (0xffd6a544), Colour (0xffaeb4c2) };
constexpr float colW = 300.0f, gap = 24.0f, waveY = 160.0f, waveH = 350.0f;
float colX (int k) { return 24.0f + (float) k * (colW + gap); }

Path wavePath (const std::array<float, ss::numPeaks>& p, float x, float y, float w, float h, float amount)
{
    Path s;
    const float m = y + h * 0.5f;
    auto px = [&] (int i) { return x + w * (float) i / (float) (ss::numPeaks - 1); };
    auto ph = [&] (int i) { return jmax (1.0f, h * 0.5f * p[(size_t) i] * amount); };
    s.startNewSubPath (px (0), m - ph (0));
    for (int i = 1; i < ss::numPeaks; ++i) s.lineTo (px (i), m - ph (i));
    for (int i = ss::numPeaks; --i >= 0;) s.lineTo (px (i), m + ph (i));
    s.closeSubPath();
    return s;
}
void arrow (Graphics& g, float x, float y, float dir, Colour c)
{
    Path a; a.startNewSubPath (x - dir * 4.4f, y - 8.8f); a.lineTo (x + dir * 4.4f, y); a.lineTo (x - dir * 4.4f, y + 8.8f);
    g.setColour (c); g.strokePath (a, PathStrokeType (3.3f, PathStrokeType::curved, PathStrokeType::rounded));
}
}

SampleSynthEditor::SampleSynthEditor (SampleSynth& p) : AudioProcessorEditor (p), synth (p)
{
    face = Typeface::createSystemTypefaceFor (BinaryData::CarlitoBold_ttf, BinaryData::CarlitoBold_ttfSize);
    setOpaque (true);
    setResizable (true, true);
    setResizeLimits (W / 2, H / 2, W * 2, H * 2);
    getConstrainer()->setFixedAspectRatio ((double) W / H);
    setSize (990, 480);
    synth.rescan();              // files added since last time
    timerCallback();
    startTimerHz (30);
}
void SampleSynthEditor::timerCallback()
{
    bool changed = false;
    if (const int v = synth.uiVersion.load(); v != version)
    {
        version = v; changed = true;
        for (int s = 0; s < ss::numSlots; ++s) peaks[s] = synth.slotPeaks (s);
    }
    for (int s = 0; s < ss::numSlots; ++s)
        if (const float l = synth.level[s]->get(); l != shownLevel[s]) { shownLevel[s] = l; changed = true; }
    if (changed) repaint();
}
void SampleSynthEditor::paint (Graphics& g)
{
    g.fillAll (back);
    g.addTransform (AffineTransform::scale ((float) getWidth() / (float) W, (float) getHeight() / (float) H));
    g.setColour (panel); g.fillRect (0, 0, W, H);
    auto text = [&] (const String& t, float x, float y, float w, float h, float size, Colour c, Justification j, float track_ = 0.0f)
    {
        g.setFont (Font (FontOptions (face).withPointHeight (size)).withExtraKerningFactor (track_));
        g.setColour (c); g.drawFittedText (t, Rectangle<float> (x, y, w, h).toNearestInt(), j, 1, 0.75f);
    };
    text ("SAMPLE SYNTH", 28, 24, 400, 34, 24, ink, Justification::centredLeft, 0.08f);
    {   // folder: symbol and the name of the folder in use
        const bool h = hover.part == folder;
        const auto dir = synth.getFolder();
        text (dir.getFileName(), 900, 24, 340, 34, 18, h ? ink : soft, Justification::centredRight);
        Path f; f.startNewSubPath (1258, 32); f.lineTo (1268, 32); f.lineTo (1272, 36); f.lineTo (1288, 36); f.lineTo (1288, 52); f.lineTo (1258, 52); f.closeSubPath();
        g.setColour (h ? ink : soft); g.strokePath (f, PathStrokeType (2.6f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    const int count = synth.numSources();
    for (int s = 0; s < ss::numSlots; ++s)
    {
        const float x = colX (s), v = shownLevel[s] * 0.1f;
        const auto c = colours[s];
        const int at = roundToInt (synth.sound[s]->convertFrom0to1 (synth.sound[s]->getValue()));
        g.setColour (c); g.fillRect (x, 78.0f, colW, 5.0f);
        const bool gone = synth.slotMissing (s);
        text (synth.slotName (s), x + 40, 100, colW - 80, 38, 28, gone ? soft.withAlpha (0.6f) : ink, Justification::centred);
        auto over = [&] (Part p) { return hover.part == p && hover.slot == s; };
        arrow (g, x + 16, 119, -1, over (prev) && at > 0 ? ink : c.withAlpha (at > 0 ? 1.0f : 0.25f));
        arrow (g, x + colW - 16, 119, 1, over (next) && at < count - 1 ? ink : c.withAlpha (at < count - 1 ? 1.0f : 0.25f));
        if (gone) text ("FILE NOT FOUND", x, waveY, colW, waveH, 18, soft, Justification::centred, 0.04f);
        else
        {
            g.setColour (c.withAlpha (0.14f)); g.fillPath (wavePath (peaks[s], x, waveY, colW, waveH, 1.0f));
            g.setColour (c); g.fillPath (wavePath (peaks[s], x, waveY, colW, waveH, v));
        }
        text ("LEVEL", x, 536, colW, 20, 16, soft, Justification::centred, 0.02f);
        text (String (shownLevel[s], 1), x, 556, colW, 32, 24, ink, Justification::centred);
        g.setColour (track); g.fillRoundedRectangle (x + 30, 596, colW - 60, 4, 2);
        g.setColour (c); g.fillRoundedRectangle (x + 30, 596, jmax (4.0f, (colW - 60) * v), 4, 2);
    }
}
Point<float> SampleSynthEditor::toDesign (const MouseEvent& e) const { return { e.position.x * (float) W / (float) getWidth(), e.position.y * (float) H / (float) getHeight() }; }
SampleSynthEditor::Hit SampleSynthEditor::hitAt (Point<float> p) const
{
    if (p.y < 74.0f) return { p.x > 900.0f ? folder : none, -1 };
    for (int s = 0; s < ss::numSlots; ++s)
    {
        const float x = p.x - colX (s);
        if (x < 0 || x > colW) continue;
        if (p.y < 150.0f) return { x < 50 ? prev : x > colW - 50 ? next : name, s };
        if (p.y < 520.0f) return { wave, s };
        return { bar, s };
    }
    return {};
}
void SampleSynthEditor::setLevel (int s, float v) { *synth.level[s] = jlimit (0.0f, 10.0f, v); }
void SampleSynthEditor::mouseMove (const MouseEvent& e)
{
    const auto h = hitAt (toDesign (e));
    if (h != hover) { hover = h; setMouseCursor (h.part == none || h.part == name ? MouseCursor::NormalCursor : MouseCursor::PointingHandCursor); repaint(); }
}
void SampleSynthEditor::mouseDown (const MouseEvent& e)
{
    drag = hitAt (toDesign (e));
    if (drag.part == prev || drag.part == next) synth.stepSound (drag.slot, drag.part == next ? 1 : -1);
    if (drag.part == folder)
    {
        chooser = std::make_unique<FileChooser> ("Folder with samples", synth.getFolder());
        Component::SafePointer<SampleSynthEditor> safe (this);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [safe] (const FileChooser& c)
        {
            if (safe != nullptr && c.getResult().isDirectory()) safe->synth.setFolder (c.getResult());
        });
    }
    if (drag.part == wave || drag.part == bar)
    {
        synth.level[drag.slot]->beginChangeGesture();
        dragStart = synth.level[drag.slot]->get();
        if (drag.part == bar) mouseDrag (e);
    }
}
void SampleSynthEditor::mouseDrag (const MouseEvent& e)
{
    const auto p = toDesign (e);
    if (drag.part == wave) setLevel (drag.slot, dragStart - 10.0f * (float) e.getDistanceFromDragStartY() * (float) H / (float) getHeight() / (waveH * 0.6f));
    if (drag.part == bar) setLevel (drag.slot, 10.0f * (p.x - colX (drag.slot) - 30.0f) / (colW - 60.0f));
}
void SampleSynthEditor::mouseUp (const MouseEvent&)
{
    if (drag.part == wave || drag.part == bar) synth.level[drag.slot]->endChangeGesture();
    drag = {};
}
void SampleSynthEditor::mouseDoubleClick (const MouseEvent& e)
{
    const auto h = hitAt (toDesign (e));
    if (h.part == wave || h.part == bar) setLevel (h.slot, 8.0f);
}
void SampleSynthEditor::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const auto h = hitAt (toDesign (e));
    if (h.part != name && h.part != prev && h.part != next) return;
    wheel -= w.deltaY * (w.isReversed ? -1.0f : 1.0f);
    if (std::abs (wheel) >= 0.12f) { synth.stepSound (h.slot, wheel > 0 ? 1 : -1); wheel = 0; }
}

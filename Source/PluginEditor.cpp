#include "PluginEditor.h"
#include <cstring>
#include <iterator>

using namespace micforge;
using namespace mfui;

namespace
{
const juce::String kDot = juce::String::fromUTF8 (" \xC2\xB7 ");
const juce::String kDash = juce::String::fromUTF8 (" \xE2\x80\x94 ");
constexpr const char* chainGroups[] = { "Gate", "Denoise", "EQ", "Compressor", "De-Esser", "Reverb", "Limiter", "Global" };
constexpr int numEffects = (int) std::size (chainGroups) - 1;

const char* enableParamForGroup (const juce::String& g)
{
    if (g == "Gate") return pid::gateEnabled;
    if (g == "Denoise") return pid::nrEnabled;
    if (g == "EQ") return pid::eqEnabled;
    if (g == "Compressor") return pid::compEnabled;
    if (g == "De-Esser") return pid::deessEnabled;
    if (g == "Reverb") return pid::reverbEnabled;
    if (g == "Limiter") return pid::limiterEnabled;
    return nullptr;
}

juce::String descriptionForGroup (const juce::String& g)
{
    if (g == "Gate")
        return "Reduce background noise between phrases. Adjust the opening and closing response to keep speech natural.";
    if (g == "Denoise")
        return "Spectral noise reduction driven by the noise profile captured during calibration. Raise Amount for a quieter background, lower it if speech sounds watery.";
    if (g == "EQ")
        return "High-pass filter and four peaking bands. Calibration proposes broad tone corrections from your voice spectrum; every value stays editable.";
    if (g == "Compressor")
        return "Evens out level differences so quiet words stay audible. Calibration sets threshold, ratio and makeup from the dynamics of your captured speech.";
    if (g == "De-Esser")
        return "Dynamic attenuation above the chosen frequency. Calibration sets the band, ratio and maximum reduction from the sibilance in your recording.";
    if (g == "Reverb")
        return "Adds a short, soft room sound. Start at 5% Dry/Wet and raise Size for a slightly longer decay.";
    if (g == "Limiter")
        return "Lookahead peak limiter at the end of the chain. Ceiling sets the final peak limit.";
    if (g == "Global")
        return "Input trim drives the chain before the gate. Output trim sets the level going into the reverb and final limiter.";
    return {};
}

float textW (const juce::Font& f, const juce::String& s)
{
    return juce::GlyphArrangement::getStringWidth (f, s);
}

juce::String formatMeterDb (float db)
{
    if (db <= -90.0f) return "-inf dB";
    return juce::String (db, 1) + " dB";
}

juce::String formatSeconds (double seconds)
{
    return juce::String (juce::jmax (0.0, seconds), 1);
}

uint64_t computeParameterSignature (MicForgeAudioProcessor& p)
{
    uint64_t h = 1469598103934665603ull;
    h ^= p.getReferenceRevision();
    h *= 1099511628211ull;
    for (auto* param : p.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
        {
            const uint64_t v = (uint64_t) std::llround ((double) ranged->getValue() * 1000000.0);
            h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
            h *= 1099511628211ull;
        }
    if (auto result = p.getLatestResult())
    {
        h ^= (uint64_t) (uintptr_t) result.get();
        h *= 1099511628211ull;
    }
    return h;
}

void drawGear (juce::Graphics& g, float cx, float cy, float r, juce::Colour c)
{
    g.setColour (c);
    g.drawEllipse (cx - r * 0.48f, cy - r * 0.48f, r * 0.96f, r * 0.96f, 1.3f);
    for (int i = 0; i < 8; ++i)
    {
        const float a = (float) i * juce::MathConstants<float>::twoPi / 8.0f;
        g.drawLine (cx + std::sin (a) * r * 0.70f, cy - std::cos (a) * r * 0.70f,
                    cx + std::sin (a) * r * 1.0f,  cy - std::cos (a) * r * 1.0f, 1.4f);
    }
}

void drawDashedLine (juce::Graphics& g, float x0, float x1, float y, float dash, float gap, float thickness, juce::Colour c)
{
    g.setColour (c);
    for (float x = x0; x < x1; x += dash + gap)
        g.drawLine (x, y, std::min (x + dash, x1), y, thickness);
}
} // namespace

//==============================================================================
KnobValueLabel::KnobValueLabel()
{
    setJustificationType (juce::Justification::centred);
    setFont (numFont (12.0f, true));
    setColour (juce::Label::textColourId, kText);
    setColour (juce::Label::backgroundColourId, kInset);
    setColour (juce::Label::outlineColourId, kInsetBorder);
}

void KnobValueLabel::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (kInset);
    g.fillRoundedRectangle (b, 6.0f);
    g.setColour (kInsetBorder);
    g.drawRoundedRectangle (b, 6.0f, 1.0f);
    if (! isBeingEdited())
    {
        g.setColour (findColour (juce::Label::textColourId));
        g.setFont (getFont());
        g.drawText (getText(), getLocalBounds(), juce::Justification::centred, false);
    }
}

//==============================================================================
ConsoleLookAndFeel::ConsoleLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, kInset);
    setColour (juce::ComboBox::outlineColourId, kInsetBorder);
    setColour (juce::ComboBox::textColourId, kText);
    setColour (juce::ComboBox::arrowColourId, kTextDim);
    setColour (juce::ComboBox::focusedOutlineColourId, kTealDeep);
    setColour (juce::PopupMenu::backgroundColourId, kCard);
    setColour (juce::PopupMenu::textColourId, kTextSoft);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kTealFill);
    setColour (juce::PopupMenu::highlightedTextColourId, kTeal);
    setColour (juce::TooltipWindow::backgroundColourId, kCard);
    setColour (juce::TooltipWindow::textColourId, kTextSoft);
    setColour (juce::TooltipWindow::outlineColourId, kCardBorder);
}

void ConsoleLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                           juce::Slider&)
{
    const float size = std::min (58.0f, (float) std::min (width, height));
    const auto square = juce::Rectangle<float> ((float) x + ((float) width - size) * 0.5f,
                                                (float) y + ((float) height - size) * 0.5f, size, size);
    const auto centre = square.getCentre();
    const float radius = size * 0.5f;
    const float thick = juce::jlimit (2.6f, 4.0f, radius * 0.13f);
    const float arcR = radius - thick * 0.5f - 0.6f;
    const float bodyR = std::max (4.0f, arcR - thick * 0.5f - 2.2f);

    // knob body
    g.setColour (juce::Colour (0xFF101820));
    g.fillEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2.0f, bodyR * 2.0f);
    g.setColour (juce::Colour (0xFF243341));
    g.drawEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2.0f, bodyR * 2.0f, 1.0f);

    // outer arc track
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (0xFF2A3845));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float angle = rotaryStartAngle + juce::jlimit (0.0f, 1.0f, sliderPos) * (rotaryEndAngle - rotaryStartAngle);
    if (angle > rotaryStartAngle + 0.02f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, rotaryStartAngle, angle, true);
        g.setColour (kTeal);
        g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // thumb dot at the end of the value arc
    const juce::Point<float> p (centre.x + std::sin (angle) * arcR, centre.y - std::cos (angle) * arcR);
    const float dotR = juce::jlimit (2.1f, 2.8f, thick * 0.68f);
    g.setColour (juce::Colour (0xFFEAF4F7));
    g.fillEllipse (p.x - dotR, p.y - dotR, dotR * 2.0f, dotR * 2.0f);
}

juce::Label* ConsoleLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* l = new KnobValueLabel();
    l->setColour (juce::Label::textColourId, kText);
    l->setColour (juce::Label::backgroundColourId, kInset);
    l->setColour (juce::Label::outlineColourId, kInsetBorder);
    l->setJustificationType (juce::Justification::centred);
    l->setFont (numFont (12.0f, true));
    l->setText (slider.getTextFromValue (slider.getValue()), juce::dontSendNotification);
    return l;
}

void ConsoleLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                           bool highlighted, bool down)
{
    juce::ignoreUnused (down);
    const float pw = 34.0f, ph = 18.0f;
    const auto area = button.getLocalBounds().toFloat();
    const auto pill = juce::Rectangle<float> (area.getX(), area.getCentreY() - ph * 0.5f, pw, ph);
    const bool on = button.getToggleState();

    g.setColour (on ? kTeal : (highlighted ? juce::Colour (0xFF374855) : juce::Colour (0xFF2A3844)));
    g.fillRoundedRectangle (pill, ph * 0.5f);

    const float kr = ph - 4.0f;
    const float kx = on ? pill.getRight() - kr - 2.0f : pill.getX() + 2.0f;
    g.setColour (on ? kDark : juce::Colour (0xFFB7C4CF));
    g.fillEllipse (kx, pill.getY() + 2.0f, kr, kr);

    g.setColour (kTextSoft);
    g.setFont (uiFont (12.0f, false));
    g.drawText (button.getButtonText(),
                juce::Rectangle<float> (pill.getRight() + 8.0f, area.getY(), area.getWidth() - pw - 8.0f, area.getHeight()),
                juce::Justification::centredLeft, false);
}

void ConsoleLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                       int, int, int, int, juce::ComboBox& box)
{
    const auto b = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    g.setColour (kInset);
    g.fillRoundedRectangle (b, 8.0f);
    g.setColour (box.isMouseOver() ? kTealDeep : kInsetBorder);
    g.drawRoundedRectangle (b, 8.0f, 1.0f);

    const auto arrow = juce::Rectangle<float> (b.getRight() - 22.0f, b.getCentreY() - 5.0f, 12.0f, 10.0f);
    juce::Path p;
    p.startNewSubPath (arrow.getX(), arrow.getY() + 2.5f);
    p.lineTo (arrow.getCentreX(), arrow.getY() + 7.0f);
    p.lineTo (arrow.getRight(), arrow.getY() + 2.5f);
    g.setColour (kTextSoft);
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font ConsoleLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return uiFont (13.0f, true);
}

juce::Font ConsoleLookAndFeel::getPopupMenuFont()
{
    return uiFont (13.0f, false);
}

//==============================================================================
ConsoleButton::ConsoleButton (const juce::String& text)
    : juce::TextButton (text)
{
    setWantsKeyboardFocus (false);
}

void ConsoleButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    const bool on = getToggleState();
    const bool enabled = isEnabled();
    auto base = on ? onFill : fill;
    if (highlighted && enabled && fill.getAlpha() > 0)
        base = base.brighter (0.07f);
    if (down && enabled)
        base = base.darker (0.10f);
    if (! enabled)
        base = base.withMultipliedAlpha (0.32f);

    if (base.getAlpha() > 0)
    {
        g.setColour (base);
        g.fillRoundedRectangle (b, radius);
    }
    if (border.getAlpha() > 0)
    {
        g.setColour (enabled ? border : border.withMultipliedAlpha (0.5f));
        g.drawRoundedRectangle (b, radius, 1.0f);
    }
    g.setColour (enabled ? (on ? onTextColour : textColour) : textColour.withMultipliedAlpha (0.35f));
    const auto font = uiFont (fontSize, bold, kerning);
    g.setFont (font);
    if (glyph == Glyph::none)
    {
        g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
        return;
    }

    const float textW = font.getStringWidthFloat (getButtonText());
    const float iconW = 10.0f;
    const float gap = 7.0f;
    const float total = iconW + gap + textW;
    const float x0 = ((float) getWidth() - total) * 0.5f;
    const float cy = (float) getHeight() * 0.5f;
    if (glyph == Glyph::record)
    {
        g.fillEllipse (x0, cy - 4.0f, 8.0f, 8.0f);
    }
    else if (glyph == Glyph::play)
    {
        juce::Path tri;
        tri.addTriangle (x0 + 0.5f, cy - 5.0f, x0 + 0.5f, cy + 5.0f, x0 + 9.0f, cy);
        g.fillPath (tri);
    }
    else if (glyph == Glyph::stop)
    {
        g.fillRoundedRectangle (x0 + 0.5f, cy - 4.0f, 8.0f, 8.0f, 1.5f);
    }
    g.drawText (getButtonText(), juce::Rectangle<float> (x0 + iconW + gap, 0.0f, textW + 2.0f, (float) getHeight()),
                juce::Justification::centredLeft, false);
}

//==============================================================================
void CardComponent::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (kCard);
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (b, 10.0f, 1.0f);
}

//==============================================================================
void WaveformView::setResult (std::shared_ptr<const CalibrationResult> r)
{
    result = std::move (r);
    repaint();
}

void WaveformView::setGuided (const GuidedPrompt& p)
{
    guided = p;
    repaint();
}

void WaveformView::setFailureText (const juce::String& text)
{
    failureText = text;
    repaint();
}

namespace
{
struct ReferenceGraph
{
    juce::Rectangle<float> bounds;
    std::array<juce::Rectangle<int>, 3> labels;
    std::array<std::array<float, reference::bands>, 3> curves;
    float low = -12, high = 12;

    float y (float value) const
    {
        return bounds.getBottom() - bounds.getHeight() * (value - low) / (high - low);
    }
};

ReferenceGraph makeReferenceGraph (const WaveformView& view, MicForgeAudioProcessor& proc,
                                   const ReferenceSettings& plot)
{
    ReferenceGraph graph;
    const auto inner = view.getLocalBounds().toFloat().reduced (8.0f, 10.0f);
    graph.bounds = inner.reduced (12, 16);
    graph.bounds.removeFromTop (14);
    auto legend = inner.toNearestInt().reduced (8, 0).removeFromTop (16);
    graph.labels[0] = legend.removeFromLeft (76);
    graph.labels[1] = legend.removeFromLeft (48);
    graph.labels[2] = legend.removeFromLeft (72);
    graph.curves = { plot.targetShape, plot.sourceShape,
                     predictReferenceEqShape (plot.sourceShape, proc.getDisplayedChainParams(), proc.getCurrentSampleRate()) };
    for (const auto& curve : graph.curves)
        for (float v : curve)
        {
            graph.low = std::min (graph.low, v - 2);
            graph.high = std::max (graph.high, v + 2);
        }
    return graph;
}
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    int next = -1;
    const auto plot = proc.getReferencePlot();
    if (referenceVisible && plot.hasPlot)
    {
        const auto graph = makeReferenceGraph (*this, proc, plot);
        for (int i = 0; i < 3; ++i)
            if (graph.labels[i].contains (e.getPosition())) next = i;
        if (next < 0 && graph.bounds.getWidth() > 0 && graph.bounds.contains (e.position))
        {
            const float position = juce::jlimit (0.0f, (float) (reference::bands - 1),
                (e.position.x - graph.bounds.getX()) / graph.bounds.getWidth() * (reference::bands - 1));
            const int a = (int) position, b = std::min (a + 1, reference::bands - 1);
            const float t = position - a;
            float distance = 14.0f;
            for (int i = 0; i < 3; ++i)
            {
                const float v = graph.curves[i][a] + t * (graph.curves[i][b] - graph.curves[i][a]);
                const float d = std::abs (e.position.y - graph.y (v));
                if (d < distance) { distance = d; next = i; }
            }
        }
    }
    if (next != hoveredCurve) { hoveredCurve = next; repaint(); }
}

void WaveformView::mouseExit (const juce::MouseEvent&)
{
    if (hoveredCurve != -1) { hoveredCurve = -1; repaint(); }
}

void WaveformView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    g.setColour (kInset);
    g.fillRoundedRectangle (bounds, 8.0f);

    const auto inner = bounds.reduced (8.0f, 10.0f);
    const float centreY = inner.getCentreY();
    const float ampH = inner.getHeight() * 0.44f;

    // grid clipped to the rounded frame
    {
        juce::Graphics::ScopedSaveState save (g);
        juce::Path clip;
        clip.addRoundedRectangle (bounds.reduced (1.0f), 8.0f);
        g.reduceClipRegion (clip);

        g.setColour (juce::Colour (0xFF15212A));
        for (int i = 1; i < 12; ++i)
        {
            const float x = bounds.getX() + bounds.getWidth() * (float) i / 12.0f;
            g.drawVerticalLine ((int) x, bounds.getY(), bounds.getBottom());
        }
        for (int i = 1; i < 6; ++i)
        {
            const float y = bounds.getY() + bounds.getHeight() * (float) i / 6.0f;
            g.drawHorizontalLine ((int) y, bounds.getX(), bounds.getRight());
        }
        g.setColour (juce::Colour (0xFF1E2E3A));
        g.drawHorizontalLine ((int) centreY, bounds.getX(), bounds.getRight());
    }

    g.setColour (kInsetBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, 1.0f);

    auto drawFlatLine = [&]
    {
        g.setColour (juce::Colour (0xFF33444F));
        for (float x = inner.getX(); x < inner.getRight(); x += 7.0f)
            g.fillRect (x, centreY - 0.75f, 3.0f, 1.5f);
    };

    if (guided.stage != GuidedPrompt::off)
    {
        if (guided.stage == GuidedPrompt::loudChoice)
        {
            // Prompt sits above the Retake / Capture / Skip buttons along the bottom edge.
            const auto textArea = inner.toNearestInt().withTrimmedBottom (42);
            g.setFont (uiFont (13.5f, true));
            g.setColour (kText);
            g.drawText ("Loud take (optional)", textArea.withHeight (22), juce::Justification::centredTop, false);
            g.setFont (uiFont (11.5f));
            g.setColour (kTextDim);
            g.drawFittedText ("Shout, cheer or laugh for 5 s at the same distance as the speech take. "
                              "Used only to fit the compressor and limiter.",
                              textArea.withTrimmedTop (22).withHeight (34), juce::Justification::centredTop, 2);
            if (failureText.isNotEmpty())
            {
                g.setFont (uiFont (11.5f, true));
                g.setColour (kAmber);
                g.drawFittedText (failureText, textArea.withTrimmedTop (53), juce::Justification::centredTop, 2);
            }
            return;
        }

        if (guided.stage == GuidedPrompt::analyzing)
        {
            const auto pill = juce::Rectangle<float> (bounds.getX() + 12.0f, bounds.getY() + 10.0f, 112.0f, 22.0f);
            g.setColour (kAmberBg);
            g.fillRoundedRectangle (pill, 5.0f);
            g.setColour (kAmberBorder);
            g.drawRoundedRectangle (pill, 5.0f, 1.0f);
            g.setColour (kAmber);
            g.fillEllipse (pill.getX() + 9.0f, pill.getCentreY() - 3.0f, 6.0f, 6.0f);
            g.setFont (capsFont (9.5f));
            g.drawText ("ANALYZING", (int) pill.getX() + 21, (int) pill.getY(), 88, (int) pill.getHeight(),
                        juce::Justification::centredLeft, false);
            g.setColour (kTextDim);
            g.setFont (uiFont (12.0f));
            g.drawText ("Measuring takes and rendering the session...", inner.toNearestInt(),
                        juce::Justification::centred, false);
            return;
        }

        // Guided capture: live waveform of the take in progress.
        const int buckets = std::max (40, (int) inner.getWidth() / 3);
        auto live = proc.getLiveWaveformMinMax (buckets);
        g.setColour (kTeal);
        for (int b = 0; b < buckets; ++b)
        {
            const float x = inner.getX() + ((float) b + 0.5f) * inner.getWidth() / (float) buckets;
            const float mn = live[(size_t) (b * 2)];
            const float mx = live[(size_t) (b * 2 + 1)];
            if (mx > mn + 1.0e-5f)
                g.drawLine (x, centreY - mx * ampH, x, centreY - mn * ampH, 1.8f);
        }
        drawFlatLine();

        const juce::String tag = juce::String ("RECORDING") + kDot
            + (guided.stage == GuidedPrompt::noise ? "NOISE"
               : guided.stage == GuidedPrompt::speech ? "SPEECH" : "LOUD");
        const auto pillFont = capsFont (9.5f);
        const float pillW = textW (pillFont, tag) + 34.0f;
        const auto pill = juce::Rectangle<float> (bounds.getX() + 12.0f, bounds.getY() + 10.0f, pillW, 22.0f);
        g.setColour (kAmberBg);
        g.fillRoundedRectangle (pill, 5.0f);
        g.setColour (kAmberBorder);
        g.drawRoundedRectangle (pill, 5.0f, 1.0f);
        g.setColour (kAmber);
        g.fillEllipse (pill.getX() + 9.0f, pill.getCentreY() - 3.0f, 6.0f, 6.0f);
        g.setFont (pillFont);
        g.drawText (tag, (int) pill.getX() + 21, (int) pill.getY(), (int) pillW, (int) pill.getHeight(),
                    juce::Justification::centredLeft, false);

        const float elapsed = juce::jlimit (0.0f, 1.0f, guided.progress) * (float) std::max (1, guided.seconds);
        g.setFont (numFont (11.5f, false));
        g.setColour (kTextSoft);
        g.drawText (juce::String (elapsed, 1) + " / " + juce::String (guided.seconds) + " s",
                    (int) (pill.getRight() + 10.0f), (int) pill.getY(), 120, (int) pill.getHeight(),
                    juce::Justification::centredLeft, false);

        // progress bar
        const auto bar = juce::Rectangle<float> (inner.getX(), bounds.getBottom() - 10.0f, inner.getWidth(), 3.0f);
        g.setColour (kTrack);
        g.fillRoundedRectangle (bar, 1.5f);
        g.setColour (kTeal);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, guided.progress)), 1.5f);

        if (guided.progress <= 0.0f)
        {
            g.setColour (kTextDim);
            g.setFont (uiFont (12.0f));
            g.drawText ("Waiting for audio input...", (int) inner.getX(), (int) centreY - 9, (int) inner.getWidth(), 18,
                        juce::Justification::centred, false);
        }
        return;
    }

    const auto& plot = proc.getReferencePlot();
    if (referenceVisible && plot.hasPlot)
    {
        const auto graph = makeReferenceGraph (*this, proc, plot);
        g.setFont (uiFont (11.0f));
        const std::array<juce::Colour, 3> colours { kAmber, kTextDim, kTeal };
        const std::array<const char*, 3> names { "Reference", "Input", "After EQ" };
        for (int i = 0; i < 3; ++i)
        {
            g.setColour (colours[i].withMultipliedAlpha (hoveredCurve < 0 || hoveredCurve == i ? 1.0f : .45f));
            g.drawText (names[i], graph.labels[i], juce::Justification::centredLeft, false);
        }
        auto drawCurve = [&] (int index)
        {
            juce::Path path;
            for (int i = 0; i < reference::bands; ++i)
            {
                float x = graph.bounds.getX() + graph.bounds.getWidth() * (float) i / (reference::bands - 1);
                float y = graph.y (graph.curves[index][i]);
                if (i == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
            }
            g.setColour (colours[index].withMultipliedAlpha (hoveredCurve < 0 || hoveredCurve == index ? 1.0f : .3f));
            g.strokePath (path, juce::PathStrokeType (hoveredCurve == index ? 3.2f : 1.8f));
        };
        for (int i : { 1, 0, 2 }) if (i != hoveredCurve) drawCurve (i);
        if (hoveredCurve >= 0) drawCurve (hoveredCurve);
        return;
    }

    if (failureText.isNotEmpty())
    {
        drawFlatLine();
        g.setColour (kAmber);
        g.setFont (uiFont (12.5f));
        g.drawFittedText (failureText, inner.toNearestInt().reduced (24, 12),
                          juce::Justification::centred, 2);
        return;
    }

    if (dynamicsVisible)
    {
        const auto params = proc.getDisplayedChainParams();
        const auto history = proc.getDynamicsHistory();
        const bool gateOn = ! compareBefore && params.gateEnabled;
        const bool compOn = ! compareBefore && params.compEnabled;
        const juce::Colour gateColour = kAmber, compColour (0xffb49aff);
        auto graph = inner.reduced (0, 3);
        graph.removeFromTop (22);
        graph.removeFromLeft (42);
        graph.removeFromRight (10);
        graph.removeFromBottom (12);
        if (graph.getHeight() < 15) return;
        auto y = [&] (float db) { return graph.getBottom() - graph.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 80) / 80); };
        g.setFont (uiFont (10.0f));
        for (int db : { 0, -20, -40, -60, -80 })
        {
            const float py = y ((float) db);
            g.setColour (kTrack);
            g.drawHorizontalLine ((int) py, graph.getX(), graph.getRight());
            g.setColour (kTextDim);
            g.drawText (juce::String (db), (int) inner.getX(), (int) py - 7, 36, 14,
                        juce::Justification::centredRight, false);
        }
        auto legend = inner.toNearestInt().reduced (3, 0).removeFromTop (19);
        auto label = [&] (const juce::String& text, int width, juce::Colour colour)
        {
            g.setColour (colour);
            g.drawText (text, legend.removeFromLeft (width), juce::Justification::centredLeft, false);
        };
        label ("Input peak", 102, kTeal);
        if (gateOn) label ("Gate " + juce::String (params.gateThresholdDb, 1) + " dB", 145, gateColour);
        if (compOn) label ("Comp " + juce::String (params.compThresholdDb, 1) + " dB", 150, compColour);
        if (compOn) label ("GR " + juce::String (proc.getCompGrDb(), 1) + " dB", 100, compColour);
        if (gateOn || compOn) label ("Dotted = threshold", 165, kTextDim);

        auto trace = [&] (int channel, juce::Colour colour)
        {
            juce::Path path;
            bool started = false;
            for (int i = 0; i < history.count; ++i)
            {
                const auto& f = history.frames[i];
                const float db = channel == 0 ? f.input : channel == 1 ? f.gate : f.compressor;
                if (! std::isfinite (db) || db <= -80) { started = false; continue; }
                const float x = graph.getRight() - graph.getWidth() * (history.count - 1 - i)
                                                    / (MicForgeAudioProcessor::dynamicsHistorySize - 1);
                if (! started) { path.startNewSubPath (x, y (db)); started = true; }
                else path.lineTo (x, y (db));
            }
            g.setColour (colour.withAlpha (.9f));
            g.strokePath (path, juce::PathStrokeType (1.7f));
        };
        trace (0, kTeal);
        if (gateOn) trace (1, gateColour);
        if (compOn) trace (2, compColour);
        if (gateOn) drawDashedLine (g, graph.getX(), graph.getRight(), y (params.gateThresholdDb), 3, 4, 1.5f, gateColour);
        if (compOn) drawDashedLine (g, graph.getX(), graph.getRight(), y (params.compThresholdDb), 3, 4, 1.5f, compColour);
        return;
    }

    if (result == nullptr || ! result->valid || result->waveMin.empty())
    {
        // Idle: show the live microphone so "is my input working?" is answerable at a glance.
        const int buckets = std::max (40, (int) inner.getWidth() / 3);
        const auto live = proc.getLiveInputWaveformMinMax (buckets);
        g.setColour (kTeal.withAlpha (0.9f));
        for (int b = 0; b < buckets; ++b)
        {
            const float x = inner.getX() + ((float) b + 0.5f) * inner.getWidth() / (float) buckets;
            const float mn = live[(size_t) (b * 2)];
            const float mx = live[(size_t) (b * 2 + 1)];
            if (mx > mn + 1.0e-5f)
                g.drawLine (x, centreY - mx * ampH, x, centreY - mn * ampH, 1.8f);
        }
        drawFlatLine();

        if (proc.isInputSilent())
        {
            g.setColour (kAmber);
            g.setFont (uiFont (12.0f, true));
            g.drawFittedText ("No input signal. Standalone app: click \"Unmute Input\" in the bar above the editor. "
                              "Otherwise check the microphone and the selected input device.",
                              inner.toNearestInt().reduced (24, 8), juce::Justification::centred, 2);
        }
        else
        {
            g.setColour (kTextDim);
            g.setFont (uiFont (12.0f));
            g.drawText ("Live input" + juce::String::fromUTF8 (" \xE2\x80\x94 ")
                            + "press Calibrate to walk through noise, speech and optional loud takes.",
                        inner.toNearestInt(), juce::Justification::centred, false);
        }
        return;
    }

    // captured waveform, rendered as striped bars from the 720-bucket envelope
    const int srcN = (int) result->waveMin.size();
    const int bars = juce::jlimit (40, 300, (int) (inner.getWidth() / 3.2f));
    const float step = inner.getWidth() / (float) bars;
    const float barW = std::max (1.4f, step * 0.64f);
    g.setColour (kTeal);
    for (int b = 0; b < bars; ++b)
    {
        const int s = (int) ((long long) b * srcN / bars);
        const int e = std::max (s + 1, (int) ((long long) (b + 1) * srcN / bars));
        float mn = 0.0f, mx = 0.0f;
        for (int i = s; i < e && i < srcN; ++i)
        {
            mn = std::min (mn, result->waveMin[(size_t) i]);
            mx = std::max (mx, result->waveMax[(size_t) i]);
        }
        const float x = inner.getX() + (float) b * step + (step - barW) * 0.5f;
        const float yTop = centreY - mx * ampH;
        const float yBot = centreY - mn * ampH;
        g.fillRect (x, yTop, barW, std::max (1.0f, yBot - yTop));
    }

}

//==============================================================================
AnalyzerCard::AnalyzerCard (MicForgeAudioProcessor& p)
    : proc (p), wave (p)
{
    addAndMakeVisible (wave);

    auto setupToggle = [this] (ConsoleButton& b, const juce::String& text, juce::Colour accent, bool before)
    {
        b.setButtonText (text);
        b.fill = juce::Colour (0);
        b.onFill = accent;
        b.border = juce::Colour (0);
        b.textColour = kTextSoft;
        b.onTextColour = kDark;
        b.radius = 6.0f;
        b.fontSize = 12.0f;
        b.bold = true;
        b.kerning = 0.01f;
        b.onClick = [this, before]
        {
            setCompare (before);
            if (auto* param = proc.getAPVTS().getParameter (pid::compareDry))
                param->setValueNotifyingHost (before ? 1.0f : 0.0f);
        };
        addAndMakeVisible (b);
    };
    setupToggle (beforeBtn, "Before", kAmber, true);
    setupToggle (afterBtn, "After", kTeal, false);
    setCompare (false);

    curveButton.setButtonText ("Curve");
    curveButton.setClickingTogglesState (true);
    curveButton.setTooltip ("Show reference, input and live predicted EQ response after matching.");
    curveButton.onClick = [this]
    {
        const bool show = curveButton.getToggleState();
        dynamicsButton.setToggleState (! show, juce::dontSendNotification);
        wave.showDynamics (! show);
        wave.showReference (show);
    };
    addAndMakeVisible (curveButton);

    dynamicsButton.setButtonText ("Dynamics");
    dynamicsButton.setToggleState (true, juce::dontSendNotification);
    dynamicsButton.setTooltip ("Live input peak, gate sidechain envelope and compressor input peak. Dotted lines mark active thresholds.");
    dynamicsButton.onClick = [this]
    {
        if (dynamicsButton.getToggleState())
        {
            curveButton.setToggleState (false, juce::dontSendNotification);
            wave.showReference (false);
        }
        wave.showDynamics (dynamicsButton.getToggleState());
    };
    addAndMakeVisible (dynamicsButton);

    profileButton.setButtonText ("Profile");
    profileButton.setTooltip ("Load, save, or clear a reference match");
    profileButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "Load profile...");
        menu.addItem (2, "Save profile...", proc.exportReferenceProfile().isNotEmpty());
        menu.addItem (3, "Clear Reference Match", proc.hasReferenceMatch());
        auto safe = juce::Component::SafePointer<AnalyzerCard> (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&profileButton),
            [safe] (int choice)
            {
                if (safe == nullptr || choice == 0) return;
                if (choice == 3)
                {
                    safe->proc.clearReferenceMatch();
                    if (safe->onClearReferenceMatch) safe->onClearReferenceMatch();
                }
                else safe->chooseProfile (choice == 2);
            });
    };
    addAndMakeVisible (profileButton);
    amountSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    amountSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 22);
    amountSlider.setTextValueSuffix ("%");
    amountSlider.setTooltip ("Reference match amount. Zero restores the calibrated chain.");
    amountAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.getAPVTS(), pid::referenceAmount, amountSlider);
    addAndMakeVisible (amountSlider);
    bypassMatch.setButtonText ("Bypass");
    bypassMatch.setTooltip ("Bypass the reference overlay and hear the calibrated chain");
    bypassAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.getAPVTS(), pid::referenceBypass, bypassMatch);
    addAndMakeVisible (bypassMatch);

    matchButton.setButtonText ("Level match");
    matchButton.setWantsKeyboardFocus (false);
    matchButton.setTooltip ("Match Before and After to the same loudness so level differences do not bias the A/B comparison.");
    matchAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.getAPVTS(), pid::compareMatch, matchButton);
    addAndMakeVisible (matchButton);

    matchInfo.setText ("i", juce::dontSendNotification);
    matchInfo.setJustificationType (juce::Justification::centred);
    matchInfo.setFont (juce::Font (13.0f, juce::Font::bold));
    matchInfo.setColour (juce::Label::textColourId, kTeal);
    matchInfo.setTooltip ("Matches Before and After to the same loudness, so volume does not bias your comparison. This only affects A/B playback; your live mic level stays unchanged.");
    addAndMakeVisible (matchInfo);

    static const int secs[] = { 5, 8, 10, 12, 15 };
    for (int i = 0; i < (int) std::size (secs); ++i)
        captureCombo.addItem (juce::String (secs[i]) + " s", i + 1);
    captureCombo.setJustificationType (juce::Justification::centred);
    captureCombo.setWantsKeyboardFocus (false);
    captureCombo.onChange = [this]
    {
        static const float values[] = { 5.0f, 8.0f, 10.0f, 12.0f, 15.0f };
        const int id = captureCombo.getSelectedId();
        if (id >= 1 && id <= 5)
            if (auto* param = proc.getAPVTS().getParameter (pid::calSeconds))
                param->setValueNotifyingHost (param->convertTo0to1 (values[id - 1]));
    };
    captureCombo.setTooltip ("Length of the normal speech take (5-15 s).");
    addAndMakeVisible (captureCombo);

    auto setupGuided = [this] (ConsoleButton& b, const juce::String& text, juce::Colour fill,
                               juce::Colour textCol, juce::Colour borderCol, int action)
    {
        b.setButtonText (text);
        b.fill = fill;
        b.onFill = fill;
        b.border = borderCol;
        b.textColour = textCol;
        b.onTextColour = textCol;
        b.radius = 8.0f;
        b.fontSize = 12.0f;
        b.bold = true;
        b.kerning = 0.01f;
        b.onClick = [this, action] { if (onGuidedAction != nullptr) onGuidedAction (action); };
        addAndMakeVisible (b);
        b.setVisible (false);
    };
    setupGuided (retakeNoiseButton, "Retake Noise", juce::Colour (0xFF18222B), kText, kCardBorder, GuidedAction::retakeNoise);
    setupGuided (retakeSpeechButton, "Retake Speech", juce::Colour (0xFF18222B), kText, kCardBorder, GuidedAction::retakeSpeech);
    setupGuided (loudButton, "Capture Loud", kTeal, kDark, juce::Colour (0), GuidedAction::captureLoud);
    setupGuided (skipLoudButton, "Skip Loud", kAmberBg, kAmber, kAmberBorder, GuidedAction::skipLoud);

    syncFromParameters();
}

void AnalyzerCard::chooseProfile (bool save)
{
    profileChooser = std::make_unique<juce::FileChooser> (
        save ? "Save reference profile" : "Load reference profile", juce::File(), "*.json");
    auto safe = juce::Component::SafePointer<AnalyzerCard> (this);
    const int chooserFlags = save ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting)
                           : (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles);
    profileChooser->launchAsync (chooserFlags, [safe, save] (const juce::FileChooser& chooser)
    {
        if (safe == nullptr) return;
        auto file = chooser.getResult();
        if (file == juce::File()) return;
        if (save)
        {
            if (! file.hasFileExtension ("json")) file = file.withFileExtension ("json");
            if (! file.replaceWithText (safe->proc.exportReferenceProfile()))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Profile", "Could not save profile.");
        }
        else
        {
            juce::String warning;
            const bool ok = safe->proc.importReferenceProfile (file.loadFileAsString(), warning);
            if (! ok || warning.isNotEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Reference profile", warning);
        }
    });
}

void AnalyzerCard::resized()
{
    beforeBtn.setBounds (112, 18, 68, 28);
    afterBtn.setBounds (182, 18, 46, 28);
    matchButton.setBounds (244, 18, 122, 28);
    matchInfo.setBounds (368, 18, 16, 28);
    curveButton.setBounds (392, 18, 70, 28);
    profileButton.setBounds (470, 18, 64, 28);
    amountSlider.setBounds (540, 18, std::max (80, getWidth()-540-96), 28);
    bypassMatch.setBounds (getWidth()-88, 18, 76, 28);
    dynamicsButton.setBounds (142, 59, 120, 22);

    const int statsH = 56;
    wave.setBounds (16, 84, getWidth() - 32, std::max (80, getHeight() - 84 - 16 - statsH - 8));

    // Guided loud-take choice buttons sit along the bottom of the waveform overlay.
    const auto wb = wave.getBounds();
    constexpr int gap = 8, count = 4, btnH = 30;
    const int bw = juce::jlimit (88, 130, (wb.getWidth() - 24 - gap * (count - 1)) / count);
    int bx = wb.getX() + (wb.getWidth() - (count * bw + gap * (count - 1))) / 2;
    const int by = wb.getBottom() - 12 - btnH;
    for (auto* b : { &retakeNoiseButton, &retakeSpeechButton, &loudButton, &skipLoudButton })
    {
        b->setBounds (bx, by, bw, btnH);
        bx += bw + gap;
    }

    const int statsTop = getHeight() - 16 - statsH;
    captureCombo.setBounds (getWidth() - 16 - 78, statsTop + 12, 78, 30);
}

void AnalyzerCard::setResult (std::shared_ptr<const CalibrationResult> r)
{
    result = r;
    wave.setResult (std::move (r));
    repaint();
}

void AnalyzerCard::setFailureText (const juce::String& text)
{
    failureText = text;
    wave.setFailureText (text);
    repaint();
}

void AnalyzerCard::setGuided (const GuidedPrompt& p)
{
    guided = p;
    const bool choice = p.stage == GuidedPrompt::loudChoice;
    for (auto* b : { &retakeNoiseButton, &retakeSpeechButton, &loudButton, &skipLoudButton })
        if (b->isVisible() != choice)
            b->setVisible (choice);
    wave.setGuided (p);
    repaint();
}

void AnalyzerCard::setLoudButtonLabels (const juce::String& captureLabel, const juce::String& analyzeLabel)
{
    loudButton.setButtonText (captureLabel);
    skipLoudButton.setButtonText (analyzeLabel);
    // Keep the buttons packed from the left so a longer label never overflows the row.
    const auto wb = wave.getBounds();
    constexpr int gap = 8, btnH = 30;
    const int bw = juce::jlimit (88, 140, (wb.getWidth() - 24 - gap * 3) / 4);
    int bx = wb.getX() + (wb.getWidth() - (4 * bw + gap * 3)) / 2;
    const int by = wb.getBottom() - 12 - btnH;
    for (auto* b : { &retakeNoiseButton, &retakeSpeechButton, &loudButton, &skipLoudButton })
    {
        b->setBounds (bx, by, bw, btnH);
        bx += bw + gap;
    }
}

void AnalyzerCard::setCompare (bool before)
{
    beforeMode = before;
    wave.setCompareBefore (before);
    if (beforeBtn.getToggleState() != before)
        beforeBtn.setToggleState (before, juce::dontSendNotification);
    if (afterBtn.getToggleState() != ! before)
        afterBtn.setToggleState (! before, juce::dontSendNotification);
    repaint();
}

void AnalyzerCard::setCompareBefore (bool before) { setCompare (before); }

void AnalyzerCard::tickLive()
{
    if (guided.stage == GuidedPrompt::off
        && (wave.isDynamicsVisible() || result == nullptr || ! result->valid))
        wave.repaint();
}

void AnalyzerCard::syncFromParameters()
{
    static const int secs[] = { 5, 8, 10, 12, 15 };
    const int current = (int) std::round (proc.getAPVTS().getRawParameterValue (pid::calSeconds)->load());
    int bestId = 2, bestDiff = 1000;
    for (int i = 0; i < (int) std::size (secs); ++i)
    {
        const int d = std::abs (secs[i] - current);
        if (d < bestDiff) { bestDiff = d; bestId = i + 1; }
    }
    if (captureCombo.getSelectedId() != bestId)
        captureCombo.setSelectedId (bestId, juce::dontSendNotification);
}

void AnalyzerCard::paint (juce::Graphics& g)
{
    CardComponent::paint (g);
    const int w = getWidth(), h = getHeight();

    // --- A/B row ---
    g.setFont (capsFont (10.0f));
    g.setColour (kTextDim);
    g.drawText ("A/B COMPARE", 16, 18, 92, 28, juce::Justification::centredLeft, false);

    const auto seg = juce::Rectangle<float> (110.0f, 16.0f, 120.0f, 32.0f);
    g.setColour (juce::Colour (0xFF0C1319));
    g.fillRoundedRectangle (seg, 8.0f);
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (seg.reduced (0.5f), 8.0f, 1.0f);

    g.setFont (uiFont (12.0f));
    g.setColour (kTextDim);
    // Match amount and bypass controls occupy the right side of the A/B row.

    // --- analyzer header ---
    g.setFont (capsFont (10.0f));
    g.setColour (kTextDim);
    g.drawText ("INPUT ANALYZER", 16, 62, 180, 16, juce::Justification::centredLeft, false);

    juce::String indText;
    juce::Colour indCol;
    if (guided.stage == GuidedPrompt::analyzing)
    {
        indText = "ANALYZING";
        indCol = kAmber;
    }
    else if (guided.stage == GuidedPrompt::loudChoice)
    {
        indText = "LOUD TAKE";
        indCol = kAmber;
    }
    else if (guided.stage != GuidedPrompt::off)
    {
        indText = "RECORDING " + juce::String ((int) std::round (guided.progress * 100.0f)) + "%";
        indCol = kAmber;
    }
    else if (beforeMode)
    {
        indText = "BYPASS PREVIEW";
        indCol = kAmber;
    }
    else
    {
        indText = "SIGNAL PREVIEW";
        indCol = kTeal;
    }
    {
        const auto indFont = capsFont (9.5f);
        const float tw = textW (indFont, indText);
        const float textX = (float) w - 16.0f - tw;
        g.setFont (indFont);
        g.setColour (indCol);
        g.drawText (indText, (int) textX, 62, (int) tw + 4, 16, juce::Justification::centredLeft, false);
        g.fillEllipse (textX - 12.0f, 67.0f, 6.0f, 6.0f);
    }

    // --- stats row (or the guided-calibration prompt in the same space) ---
    const int statsH = 56;
    const int statsTop = h - 16 - statsH;
    const int comboX = captureCombo.getX();
    const int regionX = 16;
    const int regionR = std::max (regionX + 240, comboX - 10 - 92);
    const int colW = std::max (70, (regionR - regionX) / 3);

    if (guided.stage != GuidedPrompt::off)
    {
        g.setFont (capsFont (9.5f));
        g.setColour (guided.stage == GuidedPrompt::loudChoice ? kAmber : kTeal);
        g.drawText (guided.step, regionX, statsTop, regionR - regionX, 14, juce::Justification::centredLeft, false);
        g.setFont (uiFont (11.5f));
        g.setColour (kTextSoft);
        g.drawFittedText (guided.message, regionX, statsTop + 16, regionR - regionX, 38,
                          juce::Justification::topLeft, 2);
    }
    else
    {
        juce::String noise = "-", speech = "-", snr = "-";
        if (result != nullptr && result->valid)
        {
            noise = juce::String (result->noiseFloorDb, 1);
            speech = juce::String (result->speechLevelDb, 1);
            snr = juce::String (result->snrDb, 1);
        }
        struct Stat { const char* label; juce::String value; const char* unit; };
        const Stat stats[3] = { { "NOISE FLOOR", noise, "dBFS" },
                                { "SPEECH LEVEL", speech, "dBFS" },
                                { "SNR", snr, "dB" } };

        const auto lblFont = capsFont (9.5f);
        const auto valFont = numFont (19.0f, true);
        const auto unitFont = numFont (11.5f, false);
        for (int i = 0; i < 3; ++i)
        {
            const int x = regionX + i * colW;
            g.setFont (lblFont);
            g.setColour (kTextDim);
            g.drawText (stats[i].label, x, statsTop, colW - 12, 14, juce::Justification::centredLeft, false);

            const float vw = textW (valFont, stats[i].value);
            g.setFont (valFont);
            g.setColour (kText);
            g.drawText (stats[i].value, x, statsTop + 17, (int) vw + 6, 28, juce::Justification::centredLeft, false);

            g.setFont (unitFont);
            g.setColour (kTextDim);
            g.drawText (stats[i].unit, x + (int) vw + 7, statsTop + 26, 64, 18, juce::Justification::centredLeft, false);

            if (i < 2)
            {
                g.setColour (kCardBorder);
                g.fillRect (x + colW - 12, statsTop + 4, 1, 42);
            }
        }
    }

    g.setFont (capsFont (9.5f));
    g.setColour (kTextDim);
    g.drawText ("SPEECH LEN", comboX - 10 - 92, statsTop + 15, 90, 24, juce::Justification::centredRight, false);
}

//==============================================================================
SessionBar::SessionBar (MicForgeAudioProcessor& p)
    : proc (p)
{
    playButton.onClick = [this]
    {
        if (proc.isSessionPlaying())
            proc.requestSessionStopPlayback();
        else if (proc.hasSession())
            proc.requestSessionPlay();
        refresh();
    };
    playButton.radius = 8.0f;
    playButton.fontSize = 12.5f;
    playButton.fill = kTeal;
    playButton.onFill = kTeal;
    playButton.textColour = kDark;
    playButton.onTextColour = kDark;
    playButton.setButtonText ("Play");
    playButton.glyph = ConsoleButton::Glyph::play;
    playButton.setEnabled (false);
    addAndMakeVisible (playButton);

    loopButton.onClick = [this]
    {
        proc.setSessionLoop (! proc.isSessionLoop());
        refresh();
    };
    loopButton.radius = 8.0f;
    loopButton.fontSize = 12.0f;
    loopButton.fill = juce::Colour (0xFF18222B);
    loopButton.onFill = kTealFill;
    loopButton.border = kCardBorder;
    loopButton.textColour = kTextSoft;
    loopButton.onTextColour = kTeal;
    loopButton.setButtonText ("Loop");
    addAndMakeVisible (loopButton);

    saveButton.onClick = [this]
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (proc.startSessionSave())
        {
            statusText = "Saving WAVs...";
            statusIsError = false;
            statusUntilMs = now + 60000.0; // replaced by the real result when the job finishes
        }
        else if (! proc.isSessionSaveRunning() && ! proc.hasPendingSessionSave())
        {
            statusText = proc.hasSession() ? "Could not start saving WAVs." : "No session to save yet.";
            statusIsError = true;
            statusUntilMs = now + 7000.0;
        }
        refresh();
    };
    saveButton.radius = 8.0f;
    saveButton.fontSize = 12.0f;
    saveButton.fill = juce::Colour (0xFF18222B);
    saveButton.border = kCardBorder;
    saveButton.textColour = kText;
    saveButton.setButtonText ("Save WAVs");
    saveButton.setEnabled (false);
    addAndMakeVisible (saveButton);

    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    liveMonitorButton.setButtonText (standalone ? "Live mic output" : "Live Monitor");
    liveMonitorButton.setWantsKeyboardFocus (false);
    liveMonitorButton.setTooltip (standalone
        ? "Send the processed microphone to the selected output device. For Discord, select CABLE Input as the MicForge output."
        : "When on, the live microphone feeds the plugin output. Turn off to mute live monitoring while auditioning a session or to avoid feedback.");
    monitorAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.getAPVTS(), pid::monitorEnabled, liveMonitorButton);
    addAndMakeVisible (liveMonitorButton);

    if (standalone)
    {
        localMonitorButton.setButtonText ("Local monitor");
        localMonitorButton.setWantsKeyboardFocus (false);
        localMonitorButton.setTooltip ("Send a copy of the virtual microphone audio to the Windows default playback device. Headphones are recommended to prevent feedback.");
        localMonitorButton.onClick = [this]
        {
            if (! proc.setLocalMonitorEnabled (localMonitorButton.getToggleState()))
                localMonitorButton.setToggleState (proc.isLocalMonitorEnabled(), juce::dontSendNotification);
        };
        localMonitorButton.setToggleState (proc.isLocalMonitorEnabled(), juce::dontSendNotification);
        addAndMakeVisible (localMonitorButton);
    }
}

juce::Rectangle<int> SessionBar::waveBounds() const
{
    const int left = 18 + 82 + 8 + 58 + 8 + 86 + 14;
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    const int right = getWidth() - 18 - 164 - (standalone ? 12 + 132 : 0) - 14;
    return { left, 25, juce::jmax (40, right - left), 32 };
}

void SessionBar::resized()
{
    const int y = 25, h = 32;
    playButton.setBounds (18, y, 82, h);
    loopButton.setBounds (18 + 82 + 8, y, 58, h);
    saveButton.setBounds (18 + 82 + 8 + 58 + 8, y, 86, h);
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    liveMonitorButton.setBounds (getWidth() - 18 - 164 - (standalone ? 12 + 132 : 0), y - 2, 164, 30);
    if (standalone)
        localMonitorButton.setBounds (getWidth() - 18 - 132, y - 2, 132, 30);
}

void SessionBar::updateButtons (bool playing, bool hasSession)
{
    const juce::String playText = playing ? juce::String ("Stop") : juce::String ("Play");
    if (playButton.getButtonText() != playText)
        playButton.setButtonText (playText);
    playButton.glyph = playing ? ConsoleButton::Glyph::stop : ConsoleButton::Glyph::play;
    const bool calBusy = proc.isCalRecording();
    const bool saveBusy = proc.isSessionSaveRunning();
    playButton.setEnabled ((hasSession || playing) && ! calBusy);
    const juce::String saveText = saveBusy ? juce::String ("Saving...") : juce::String ("Save WAVs");
    if (saveButton.getButtonText() != saveText)
        saveButton.setButtonText (saveText);
    saveButton.setEnabled (hasSession && ! calBusy && ! saveBusy);

    const bool loop = proc.isSessionLoop();
    if (loopButton.getToggleState() != loop)
        loopButton.setToggleState (loop, juce::dontSendNotification);
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        && localMonitorButton.getToggleState() != proc.isLocalMonitorEnabled())
        localMonitorButton.setToggleState (proc.isLocalMonitorEnabled(), juce::dontSendNotification);
}

void SessionBar::refresh()
{
    const double now = juce::Time::getMillisecondCounterHiRes();

    // WAV writing runs on a background thread; adopt its result here.
    if (! proc.isSessionSaveRunning() && proc.hasPendingSessionSave())
    {
        juce::String msg;
        bool ok = false;
        if (proc.collectSessionSaveResult (msg, ok))
        {
            statusText = msg;
            statusIsError = ! ok;
            statusUntilMs = now + 7000.0;
        }
    }

    const bool playing = proc.isSessionPlaying();
    const bool hasSession = proc.hasSession();
    const bool before = proc.getAPVTS().getRawParameterValue (pid::compareDry)->load() > 0.5f;
    const bool monitor = proc.getAPVTS().getRawParameterValue (pid::monitorEnabled)->load() > 0.5f;
    const bool loop = proc.isSessionLoop();
    const bool saving = proc.isSessionSaveRunning();

    const bool changed = playing != lastPlaying || hasSession != lastHasSession
                         || loop != lastLoop || before != lastBefore || monitor != lastMonitor
                         || saving != lastSaving;
    updateButtons (playing, hasSession);

    if (changed || playing || now < statusUntilMs)
        repaint();

    lastPlaying = playing;
    lastHasSession = hasSession;
    lastLoop = loop;
    lastBefore = before;
    lastMonitor = monitor;
    lastSaving = saving;
}

void SessionBar::paint (juce::Graphics& g)
{
    CardComponent::paint (g);
    const int w = getWidth();
    const double now = juce::Time::getMillisecondCounterHiRes();

    g.setFont (capsFont (10.0f));
    g.setColour (kTextDim);
    g.drawText ("SESSION", 18, 8, 240, 14, juce::Justification::centredLeft, false);
    g.drawText ("LIVE MONITOR", w - 18 - 164, 8, 164, 14, juce::Justification::centredRight, false);

    const bool playing = proc.isSessionPlaying();
    const bool hasSession = proc.hasSession();
    const bool before = proc.getAPVTS().getRawParameterValue (pid::compareDry)->load() > 0.5f;
    const bool monitor = proc.getAPVTS().getRawParameterValue (pid::monitorEnabled)->load() > 0.5f;

    const auto wave = waveBounds().toFloat();
    g.setColour (kInset);
    g.fillRoundedRectangle (wave, 6.0f);

    // Keep the waveform inside the rounded inset
    {
        juce::Graphics::ScopedSaveState save (g);
        juce::Path clip;
        clip.addRoundedRectangle (wave.reduced (1.0f), 6.0f);
        g.reduceClipRegion (clip);

        g.setColour (juce::Colour (0xFF15212A));
        for (int i = 1; i < 6; ++i)
            g.drawVerticalLine ((int) (wave.getX() + wave.getWidth() * (float) i / 6.0f), wave.getY(), wave.getBottom());
        g.setColour (juce::Colour (0xFF22323E));
        g.drawHorizontalLine ((int) wave.getCentreY(), wave.getX(), wave.getRight());

        const float centreY = wave.getCentreY();
        const float ampH = wave.getHeight() * 0.42f;
        const int bars = juce::jlimit (24, 220, (int) (wave.getWidth() / 2.6f));

        if (hasSession)
        {
            // Recompute the envelope only when the session buffers actually change; the
            // buffer can be up to 60 s and paint runs at 30 fps while playing.
            const int gen = proc.getSessionGeneration();
            if (gen != cachedWaveGen || bars != cachedWaveBars || before != cachedWaveBefore)
            {
                cachedWave = proc.getSessionWaveformMinMax (bars, false);
                cachedWaveGen = gen;
                cachedWaveBars = bars;
                cachedWaveBefore = before;
            }
        }

        const float duration = hasSession ? (float) proc.getSessionDurationSeconds() : 0.0f;
        const float position = hasSession ? proc.getSessionPositionSeconds() : 0.0f;
        const float progress = hasSession && duration > 0.0f ? juce::jlimit (0.0f, 1.0f, position / duration) : 0.0f;

        if (hasSession)
        {
            g.setColour (kTeal.withAlpha (0.07f));
            g.fillRect (wave.getX(), wave.getY(), wave.getWidth() * progress, wave.getHeight());

            const float step = wave.getWidth() / (float) bars;
            const float barW = std::max (1.2f, step * 0.62f);
            g.setColour (before ? kAmber : kTeal);
            for (int b = 0; b < bars && (size_t) (b * 2 + 1) < cachedWave.size(); ++b)
            {
                const float mn = cachedWave[(size_t) (b * 2)];
                const float mx = cachedWave[(size_t) (b * 2 + 1)];
                if (mx - mn < 1.0e-5f)
                    continue;
                const float x = wave.getX() + (float) b * step + (step - barW) * 0.5f;
                const float yTop = centreY - mx * ampH;
                const float yBot = centreY - mn * ampH;
                g.fillRect (x, yTop, barW, std::max (1.0f, yBot - yTop));
            }

            const float px = wave.getX() + wave.getWidth() * progress;
            g.setColour (kText.withAlpha (0.85f));
            g.fillRect (px - 0.75f, wave.getY(), 1.5f, wave.getHeight());
        }
        else
        {
            g.setColour (juce::Colour (0xFF33444F));
            for (float x = wave.getX() + 6.0f; x < wave.getRight() - 4.0f; x += 7.0f)
                g.fillRect (x, centreY - 0.75f, 3.0f, 1.5f);

            g.setColour (kTextDim);
            g.setFont (uiFont (10.5f, false));
            g.drawText ("No session yet" + kDash + "press Calibrate to capture the takes.",
                        (int) wave.getX(), (int) centreY - 7, (int) wave.getWidth(), 14,
                        juce::Justification::centred, false);
        }
    }
    g.setColour (kInsetBorder);
    g.drawRoundedRectangle (wave.reduced (0.5f), 6.0f, 1.0f);

    // live monitor state caption
    g.setFont (uiFont (10.0f, false));
    g.setColour (monitor ? kTeal : kAmber);
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    g.drawText (standalone ? (monitor ? "Sending to output" : "Mic output muted")
                           : (monitor ? "Mic feeds output" : "Live output muted"),
                w - 18 - 164, 55, 164, 14, juce::Justification::centredRight, false);

    // status line
    const bool showTransient = statusText.isNotEmpty() && now < statusUntilMs;
    juce::String status;
    juce::Colour statusCol = kTextDim;
    if (showTransient)
    {
        status = statusText;
        statusCol = statusIsError ? kAmber : kTeal;
    }
    else if (playing)
    {
        status = before ? ("Playing Before" + kDash + "raw microphone, no processing. Toggle After to hear the chain.")
                        : ("Playing After" + kDash + "processed chain. Toggle Before to hear the raw microphone.");
        statusCol = before ? kAmber : kTeal;
    }
    else if (hasSession)
    {
        status = "Session ready (" + formatSeconds (proc.getSessionDurationSeconds()) + " s)" + kDash + "press Play, then toggle Before/After to compare.";
        statusCol = kTextDim;
    }
    else
    {
        status = "Calibrate captures the noise, speech and loud takes" + kDash + "then Play and toggle Before/After to hear the difference.";
        statusCol = kTextDim;
    }

    g.setFont (uiFont (11.5f, showTransient));
    g.setColour (statusCol);
    g.drawText (status, 18, 72, w - 36, 16, juce::Justification::centredLeft, true);
}

//==============================================================================
void MeterCard::setState (float inDbIn, float outDbIn, float grDbIn)
{
    const float inC = juce::jlimit (-120.0f, 12.0f, inDbIn);
    const float outC = juce::jlimit (-120.0f, 12.0f, outDbIn);
    const float grC = juce::jmax (0.0f, grDbIn);
    if (std::abs (inC - inDb) < 0.05f && std::abs (outC - outDb) < 0.05f && std::abs (grC - grDb) < 0.05f)
        return;
    inDb = inC; outDb = outC; grDb = grC;
    repaint();
}

void MeterCard::paint (juce::Graphics& g)
{
    CardComponent::paint (g);
    const int colW = (getWidth() - 32) / 3;
    struct M { const char* label; float value; bool isGr; };
    const M ms[3] = { { "INPUT", inDb, false }, { "OUTPUT", outDb, false }, { "GAIN REDUCTION", grDb, true } };

    for (int i = 0; i < 3; ++i)
    {
        const int x = 16 + i * colW;
        const float barW = (float) (colW - 16);

        g.setFont (capsFont (9.5f));
        g.setColour (kTextDim);
        g.drawText (ms[i].label, x, 10, (int) (barW * 0.7f), 14, juce::Justification::centredLeft, false);

        const juce::String val = ms[i].isGr
            ? (juce::String (juce::jmax (0.0f, grDb), 1) + " dB")
            : formatMeterDb (ms[i].value);
        g.setFont (numFont (10.5f, false));
        g.setColour (kTextSoft);
        g.drawText (val, x, 10, (int) barW, 14, juce::Justification::centredRight, false);

        const auto bar = juce::Rectangle<float> ((float) x, 32.0f, barW, 5.0f);
        g.setColour (juce::Colour (0xFF1B2832));
        g.fillRoundedRectangle (bar, 2.5f);

        const float frac = ms[i].isGr
            ? juce::jlimit (0.0f, 1.0f, grDb / 12.0f)
            : juce::jlimit (0.0f, 1.0f, (ms[i].value + 60.0f) / 60.0f);
        if (frac > 0.005f)
        {
            g.setColour (ms[i].isGr ? kAmber : kTeal);
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (4.0f, barW * frac)), 2.5f);
        }
    }
}

//==============================================================================
ChainCard::ChainCard (MicForgeAudioProcessor& p)
    : proc (p)
{
}

void ChainCard::setSelected (int index)
{
    if (selected != index)
    {
        selected = index;
        repaint();
    }
}

void ChainCard::refreshEnabledStates()
{
    bool changed = false;
    for (int i = 0; i < numEffects; ++i)
    {
        const auto* id = enableParamForGroup (chainGroups[i]);
        const bool on = proc.getAPVTS().getRawParameterValue (id)->load() > 0.5f;
        if (on != enabledCache[(size_t) i])
        {
            enabledCache[(size_t) i] = on;
            changed = true;
        }
    }
    if (changed) repaint();
}

juce::Rectangle<int> ChainCard::rowBounds (int index) const
{
    const int rowH = std::max (28, (getHeight() - 38 - 22) / (numEffects + 1));
    const bool global = index == numEffects;
    return { 10, 38 + index * rowH + (global ? 10 : 0), getWidth() - 20, rowH - 4 };
}

void ChainCard::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i <= numEffects; ++i)
    {
        if (rowBounds (i).contains (e.getPosition()))
        {
            selected = i;
            repaint();
            if (onSelect) onSelect (i);
            break;
        }
    }
}

void ChainCard::paint (juce::Graphics& g)
{
    CardComponent::paint (g);

    g.setFont (capsFont (10.0f));
    g.setColour (kTextDim);
    g.drawText ("PROCESSING CHAIN", 16, 14, getWidth() - 32, 16, juce::Justification::centredLeft, false);

    // divider above Global
    {
        const int divY = rowBounds (numEffects).getY() - 6;
        g.setColour (kCardBorder);
        g.fillRect (16, divY, getWidth() - 32, 1);
    }

    for (int i = 0; i <= numEffects; ++i)
    {
        const auto r = rowBounds (i);
        const bool sel = (i == selected);
        const bool isGlobal = (i == numEffects);
        const bool moduleOn = isGlobal || enabledCache[(size_t) i];

        if (sel)
        {
            g.setColour (kTealFill);
            g.fillRoundedRectangle (r.toFloat(), 8.0f);
            g.setColour (kTealDeep);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);
        }

        const int cy = r.getCentreY();

        if (isGlobal)
        {
            drawGear (g, (float) r.getX() + 22.0f, (float) cy, 7.0f, sel ? kTeal : kTextMuted);
        }
        else
        {
            g.setFont (uiFont (10.5f, true, 0.08f));
            g.setColour (sel ? kTeal : kTextMuted);
            g.drawText (juce::String (i + 1).paddedLeft ('0', 2), r.getX() + 12, r.getY(), 26, r.getHeight(),
                        juce::Justification::centredLeft, false);
        }

        g.setFont (uiFont (13.0f, sel));
        g.setColour (sel ? kText : kTextSoft);
        g.drawText (chainGroups[i], r.getX() + 40, r.getY(), r.getWidth() - 62, r.getHeight(),
                    juce::Justification::centredLeft, false);

        g.setColour (moduleOn ? kTeal : juce::Colour (0xFF3D4F5D));
        g.fillEllipse ((float) r.getRight() - 20.0f, (float) cy - 3.0f, 6.0f, 6.0f);
    }
}

//==============================================================================
namespace
{
const char* eqNodeFrequency (int i)
{ return i == 0 ? pid::eqHpfFreq : i <= 4 ? pid::eqFreq[i-1] : pid::extraEqFreq[i-5]; }
const char* eqNodeGain (int i) { return i <= 4 ? pid::eqGain[i-1] : pid::extraEqGain[i-5]; }
const char* eqNodeQ (int i) { return i <= 4 ? pid::eqQ[i-1] : pid::extraEqQ[i-5]; }

struct EqRegion
{
    float low, high;
    const char* name;
    const char* range;
    const char* description;
    juce::uint32 colour;
};

// Approximate listening regions, used only for the visual guide.
constexpr std::array<EqRegion, 8> eqRegions {{
    { 20, 80, "Rumble", "20-80 Hz", "Low vibration and handling noise.", 0xff7798df },
    { 80, 250, "Warmth", "80-250 Hz", "Low-end body and warmth.", 0xff6faee2 },
    { 250, 500, "Boxiness", "250-500 Hz", "A hollow or boxy low-mid sound.", 0xff58c1ce },
    { 500, 1000, "Nasal", "500-1k Hz", "Nose-like midrange resonance.", 0xff58c6a5 },
    { 1000, 2000, "Clarity", "1-2k Hz", "Speech definition and articulation.", 0xff82c887 },
    { 2000, 5000, "Presence", "2-5k Hz", "Forwardness and speech presence.", 0xffc6c56a },
    { 5000, 10000, "Sibilance", "5-10k Hz", "S and sh sounds, brightness and harshness.", 0xffe6a668 },
    { 10000, 20000, "Air", "10-20k Hz", "High-frequency openness and air.", 0xffdf87a8 }
}};
}

VisualEq::VisualEq (MicForgeAudioProcessor& p) : proc (p)
{
    auto setup = [this] (juce::Slider& slider, juce::Label& label, const juce::String& name)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 24);
        slider.setColour (juce::Slider::trackColourId, kTeal);
        slider.setColour (juce::Slider::thumbColourId, kTeal);
        label.setText (name, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, kTextSoft);
        label.setFont (uiFont (12));
        addAndMakeVisible (slider);
        addAndMakeVisible (label);
    };
    setup (frequency, frequencyLabel, "Frequency");
    setup (gain, gainLabel, "Level");
    setup (width, widthLabel, "Width (Q)");
    frequency.onValueChange = [this] { setNodeValue (eqNodeFrequency (selected), (float) frequency.getValue()); };
    gain.onValueChange = [this] { if (selected > 0) setNodeValue (eqNodeGain (selected), (float) gain.getValue()); };
    width.onValueChange = [this] { if (selected > 0) setNodeValue (eqNodeQ (selected), (float) width.getValue()); };
    const std::array<const char*, 7> names { "High-pass", "1 - Low", "2 - Low mid", "3 - Presence", "4 - High", "5 - Mid bell", "6 - High shelf" };
    for (int i = 0; i < (int) names.size(); ++i) bandSelector.addItem (names[i], i+1);
    bandSelector.onChange = [this] { if (bandSelector.getSelectedId() > 0) selectBand (bandSelector.getSelectedId()-1); };
    addAndMakeVisible (bandSelector);
    extraEnabled.setButtonText ("Enabled");
    extraEnabled.onClick = [this]
    {
        if (selected < 5) return;
        if (auto* p = proc.getAPVTS().getParameter (pid::extraEqEnabled[selected-5]))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (extraEnabled.getToggleState() ? 1.0f : 0.0f);
            p->endChangeGesture();
        }
    };
    addAndMakeVisible (extraEnabled);
    hint.setText ("Drag a dot to shape the sound. Width controls how much of the spectrum it affects.", juce::dontSendNotification);
    hint.setFont (uiFont (11));
    hint.setColour (juce::Label::textColourId, kTextDim);
    addAndMakeVisible (hint);
    selectBand (1);
    startTimerHz (20);
}

float VisualEq::value (const char* id) const
{
    const auto p = proc.getDisplayedChainParams();
    for (int i = 0; i < 4; ++i)
    {
        if (std::strcmp (id, pid::eqFreq[i]) == 0) return p.eqFreq[i];
        if (std::strcmp (id, pid::eqGain[i]) == 0) return p.eqGain[i];
        if (std::strcmp (id, pid::eqQ[i]) == 0) return p.eqQ[i];
    }
    return proc.getAPVTS().getRawParameterValue (id)->load();
}

void VisualEq::selectBand (int band)
{
    selected = juce::jlimit (0, 6, band);
    bandSelector.setSelectedId (selected + 1, juce::dontSendNotification);
    extraEnabled.setVisible (selected >= 5);
    if (selected >= 5) extraEnabled.setToggleState (value (pid::extraEqEnabled[selected-5]) > .5f, juce::dontSendNotification);
    auto& state = proc.getAPVTS();
    auto configure = [&] (juce::Slider& slider, const char* id)
    {
        if (auto* p = state.getParameter (id))
        {
            const auto& range = p->getNormalisableRange();
            slider.setRange (range.start, range.end, range.interval);
            slider.setSkewFactor (range.skew);
            slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
            slider.setValue (value (id), juce::dontSendNotification);
        }
    };
    configure (frequency, eqNodeFrequency (selected));
    frequency.setTextValueSuffix (" Hz");
    gain.setVisible (selected != 0); gainLabel.setVisible (selected != 0);
    width.setVisible (selected != 0); widthLabel.setVisible (selected != 0);
    if (selected != 0)
    {
        configure (gain, eqNodeGain (selected));
        configure (width, eqNodeQ (selected));
        gain.setTextValueSuffix (" dB");
    }
    resized();
    repaint();
}

void VisualEq::enableSelectedExtra()
{
    if (selected < 5 || value (pid::extraEqEnabled[selected-5]) > .5f) return;
    if (auto* p = proc.getAPVTS().getParameter (pid::extraEqEnabled[selected-5]))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (1);
        p->endChangeGesture();
        extraEnabled.setToggleState (true, juce::dontSendNotification);
    }
}

void VisualEq::setNodeValue (const char* id, float v)
{
    enableSelectedExtra();
    proc.setDisplayedEqValue (id, v);
}

juce::Rectangle<float> VisualEq::plotBounds() const
{
    return { 32.0f, 42.0f, std::max (20.0f, (float) getWidth() - 42.0f),
             std::max (40.0f, (float) getHeight() - 167.0f) };
}
float VisualEq::xForHz (float hz) const
{
    auto b = plotBounds();
    return b.getX() + b.getWidth() * std::log (std::max (20.0f, hz) / 20.0f) / std::log (1000.0f);
}
float VisualEq::hzForX (float x) const
{
    auto b = plotBounds();
    return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x-b.getX()) / b.getWidth()));
}
float VisualEq::yForDb (float db) const
{
    auto b = plotBounds();
    return b.getBottom() - (db + 12.0f) / 24.0f * b.getHeight();
}

void VisualEq::paint (juce::Graphics& g)
{
    auto b = plotBounds();
    g.setColour (kInset);
    g.fillRoundedRectangle (b, 5);
    for (int i = 0; i < (int) eqRegions.size(); ++i)
    {
        const auto& region = eqRegions[i];
        const juce::Colour colour (region.colour);
        const float left = xForHz (region.low), right = xForHz (region.high);
        g.setColour (colour.withAlpha (hoveredRegion == i ? .12f : .045f));
        g.fillRect (left, b.getY(), right - left, b.getHeight());
        const juce::Rectangle<float> strip (left + 1, 1, std::max (0.0f, right - left - 2), 32);
        g.setColour (colour.withAlpha (hoveredRegion == i ? .36f : .18f));
        g.fillRoundedRectangle (strip, 3);
        g.setColour (colour);
        g.fillRect (strip.getX() + 2, strip.getY(), std::max (0.0f, strip.getWidth() - 4), 2.0f);
        g.setFont (uiFont (11.0f, true));
        g.setColour (kText);
        g.drawFittedText (region.name, strip.toNearestInt().withTrimmedTop (3).withHeight (15),
                          juce::Justification::centred, 1, .8f);
        g.setFont (uiFont (9.5f));
        g.setColour (kTextSoft);
        g.drawFittedText (region.range, strip.toNearestInt().withTrimmedTop (18).withHeight (13),
                          juce::Justification::centred, 1, .8f);
    }
    g.setFont (uiFont (10));
    for (float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
    {
        float y = yForDb (db);
        g.setColour (db == 0 ? kTextMuted : kTrack);
        g.drawHorizontalLine ((int) y, b.getX(), b.getRight());
        g.setColour (kTextDim);
        g.drawText (juce::String ((int) db), 0, (int)y - 7, 27, 14, juce::Justification::centredRight, false);
    }
    for (float hz : { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
    {
        float x = xForHz (hz);
        g.setColour (kTrack);
        g.drawVerticalLine ((int) x, b.getY(), b.getBottom());
        g.setColour (kTextDim);
        juce::String label = hz >= 1000 ? juce::String ((int) (hz/1000)) + "k" : juce::String ((int) hz);
        g.drawText (label, (int)x - 17, (int)b.getBottom() + 2, 34, 14, juce::Justification::centred, false);
    }
    const double sr = std::max (22050.0, proc.getCurrentSampleRate());
    std::array<micforge::Biquad, 7> filters;
    filters[0].setHPF (sr, value (pid::eqHpfFreq));
    for (int i = 0; i < 4; ++i)
        filters[i+1].setPeak (sr, value (pid::eqFreq[i]), value (pid::eqGain[i]), value (pid::eqQ[i]));
    if (value (pid::extraEqEnabled[0]) > .5f)
        filters[5].setPeak (sr, value (pid::extraEqFreq[0]), value (pid::extraEqGain[0]), value (pid::extraEqQ[0]));
    if (value (pid::extraEqEnabled[1]) > .5f)
        filters[6].setHighShelf (sr, value (pid::extraEqFreq[1]), value (pid::extraEqGain[1]), value (pid::extraEqQ[1]));
    juce::Path curve;
    for (int n = 0; n <= (int)b.getWidth(); ++n)
    {
        float hz = hzForX (b.getX() + n);
        auto z = std::polar (1.0, -2.0 * juce::MathConstants<double>::pi * hz / sr);
        double mag = 1;
        for (auto& f : filters)
            mag *= std::abs ((f.b0 + f.b1*z + f.b2*z*z) / (1.0 + f.a1*z + f.a2*z*z));
        float db = (float) (20 * std::log10 (std::max (1e-8, mag)));
        float y = juce::jlimit (b.getY(), b.getBottom(), yForDb (db));
        if (n == 0) curve.startNewSubPath (b.getX(), y); else curve.lineTo (b.getX() + n, y);
    }
    bool enabled = value (pid::eqEnabled) > .5f;
    g.setColour (enabled ? kTeal : kTextMuted);
    g.strokePath (curve, juce::PathStrokeType (2.2f));
    for (int i = 0; i < 7; ++i)
    {
        float x = xForHz (value (eqNodeFrequency (i)));
        float y = yForDb (i == 0 ? -3.0f : value (eqNodeGain (i)));
        const bool active = i < 5 || value (pid::extraEqEnabled[i-5]) > .5f;
        g.setColour (! active ? kTextMuted : i == selected ? kAmber : kTeal);
        g.fillEllipse (x-9, y-9, 18, 18);
        g.setColour (kDark);
        g.setFont (uiFont (10, true));
        g.drawText (i == 0 ? "H" : juce::String (i), (int)x-9, (int)y-9, 18, 18, juce::Justification::centred, false);
    }
}

void VisualEq::resized()
{
    int y = (int) plotBounds().getBottom() + 19;
    bandSelector.setBounds (4, y, 132, 22);
    extraEnabled.setBounds (140, y, 88, 22);
    hint.setBounds (selected >= 5 ? 232 : 140, y, std::max (20, getWidth() - (selected >= 5 ? 236 : 144)), 22);
    y += 22;
    auto row = [&] (juce::Label& label, juce::Slider& slider)
    {
        label.setBounds (5, y, 85, 25);
        slider.setBounds (90, y, std::max (20, getWidth()-96), 25);
        y += 26;
    };
    row (frequencyLabel, frequency); row (gainLabel, gain); row (widthLabel, width);
}

void VisualEq::mouseMove (const juce::MouseEvent& e)
{
    int next = -1;
    if (e.position.y >= 0 && e.position.y <= 33)
        for (int i = 0; i < (int) eqRegions.size(); ++i)
            if (e.position.x >= xForHz (eqRegions[i].low) && e.position.x <= xForHz (eqRegions[i].high))
            { next = i; break; }
    if (next != hoveredRegion) { hoveredRegion = next; repaint(); }
}

void VisualEq::mouseExit (const juce::MouseEvent&)
{
    if (hoveredRegion >= 0) { hoveredRegion = -1; repaint(); }
}

void VisualEq::mouseDown (const juce::MouseEvent& e)
{
    if (! plotBounds().contains (e.position)) return;
    int nearest = 0;
    float dist = 1.0e9f;
    for (int i = 0; i < 7; ++i)
    {
        juce::Point<float> pt (xForHz (value (eqNodeFrequency (i))),
                               yForDb (i == 0 ? -3.0f : value (eqNodeGain (i))));
        float d = pt.getDistanceFrom (e.position);
        if (d < dist) { dist = d; nearest = i; }
    }
    selectBand (nearest);
    if (dist > 28) return;
    dragging = true;
}

void VisualEq::setFromPoint (juce::Point<float> pt)
{
    auto b = plotBounds();
    float db = 12.0f - 24.0f * (pt.y - b.getY()) / b.getHeight();
    setNodeValue (eqNodeFrequency (selected), hzForX (pt.x));
    if (selected > 0) setNodeValue (eqNodeGain (selected), db);
    repaint();
}
void VisualEq::mouseDrag (const juce::MouseEvent& e) { if (dragging) setFromPoint (e.position); }
void VisualEq::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
}
void VisualEq::timerCallback()
{
    if (! isShowing()) return;
    std::array<float, 22> current {};
    current[0] = value (pid::eqHpfFreq);
    for (int i = 0; i < 4; ++i)
    {
        current[1+i*3] = value (pid::eqFreq[i]);
        current[2+i*3] = value (pid::eqGain[i]);
        current[3+i*3] = value (pid::eqQ[i]);
    }
    for (int i = 0; i < 2; ++i)
    {
        current[13+i*4] = value (pid::extraEqEnabled[i]);
        current[14+i*4] = value (pid::extraEqFreq[i]);
        current[15+i*4] = value (pid::extraEqGain[i]);
        current[16+i*4] = value (pid::extraEqQ[i]);
    }
    current[21] = value (pid::eqEnabled);
    frequency.setValue (value (eqNodeFrequency (selected)), juce::dontSendNotification);
    if (selected > 0)
    {
        gain.setValue (value (eqNodeGain (selected)), juce::dontSendNotification);
        width.setValue (value (eqNodeQ (selected)), juce::dontSendNotification);
    }
    if (selected >= 5)
        extraEnabled.setToggleState (value (pid::extraEqEnabled[selected-5]) > .5f, juce::dontSendNotification);
    hint.setText (hoveredRegion >= 0 ? juce::String (eqRegions[hoveredRegion].name) + ": " + eqRegions[hoveredRegion].description
                  : proc.isEditingReferenceEq() ? "Editing matched EQ. Run Reference Match again to replace these adjustments."
                                             : "Drag a dot to shape the sound. Frequency regions are approximate.",
                  juce::dontSendNotification);
    if (current != lastValues) { lastValues = current; repaint(); }
}

ModulePanel::ModulePanel (MicForgeAudioProcessor& proc, const juce::String& groupName,
                          const juce::String& desc)
    : group (groupName), description (desc)
{
    if (const char* id = enableParamForGroup (groupName))
    {
        enableParamId = id;
        hasEnable = true;
        enableButton.setButtonText ("Enabled");
        enableButton.setWantsKeyboardFocus (false);
        addAndMakeVisible (enableButton);
        enableAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            proc.getAPVTS(), enableParamId, enableButton);
    }

    if (group == "EQ")
    {
        visualEq = std::make_unique<VisualEq> (proc);
        addAndMakeVisible (*visualEq);
        return;
    }
    auto& apvts = proc.getAPVTS();
    for (const auto& pi : getParamTable())
    {
        if (group != pi.group) continue;
        auto c = std::make_unique<Control>();

        c->label.setText (pi.name, juce::dontSendNotification);
        c->label.setFont (uiFont (11.5f, false));
        c->label.setColour (juce::Label::textColourId, kTextSoft);
        c->label.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (c->label);

        auto& s = c->slider;
        s.setSliderStyle (group == "Reverb" ? juce::Slider::LinearHorizontal
                                           : juce::Slider::RotaryHorizontalVerticalDrag);
        s.setColour (juce::Slider::trackColourId, kTeal);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 88, 28);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.22f,
                               juce::MathConstants<float>::pi * 2.78f, true);
        s.setColour (juce::Slider::rotarySliderFillColourId, kTeal);
        s.setColour (juce::Slider::rotarySliderOutlineColourId, kTrack);
        s.setColour (juce::Slider::thumbColourId, kText);
        s.setColour (juce::Slider::textBoxTextColourId, kText);
        s.setColour (juce::Slider::textBoxBackgroundColourId, kInset);
        s.setColour (juce::Slider::textBoxOutlineColourId, kInsetBorder);
        s.setColour (juce::Label::textColourId, kText);
        s.setDoubleClickReturnValue (true, pi.def);
        s.setWantsKeyboardFocus (false);

        juce::String suffix = pi.unit;
        if (suffix.isNotEmpty())
        {
            if (suffix[0] != ':') suffix = " " + suffix;
            s.setTextValueSuffix (suffix);
        }

        addAndMakeVisible (s);
        c->attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pi.id, s);
        controls.push_back (std::move (c));
    }

    const int n = (int) controls.size();
    cols = n <= 4 ? std::max (1, n) : (n <= 8 ? 4 : 5);
}

void ModulePanel::resized()
{
    if (hasEnable)
        enableButton.setBounds (getWidth() - 18 - 104, 34, 104, 26);

    if (visualEq)
    {
        visualEq->setBounds (12, 72, getWidth()-24, getHeight()-82);
        return;
    }
    const int n = (int) controls.size();
    if (n == 0) return;
    const int rows = (n + cols - 1) / cols;

    const auto area = juce::Rectangle<float> (10.0f, 124.0f, (float) getWidth() - 20.0f,
                                              (float) getHeight() - 124.0f - 28.0f);
    const float cellW = std::min (area.getWidth() / (float) cols, 215.0f);
    const float gridW = cellW * (float) cols;
    const float left = area.getX() + (area.getWidth() - gridW) * 0.5f;
    const float cellH = std::min (area.getHeight() / (float) rows, 150.0f);
    const float labelH = 16.0f;

    for (int i = 0; i < n; ++i)
    {
        const int col = i % cols, row = i / cols;
        const float x = left + (float) col * cellW;
        const float y = area.getY() + (float) row * cellH;
        auto& c = *controls[(size_t) i];

        const int tbH = (int) juce::jlimit (22.0f, 28.0f, cellH * 0.22f + 6.0f);
        const float knobH = juce::jlimit (28.0f, 58.0f, cellH - labelH - 8.0f - (float) tbH);
        const float blockH = labelH + 2.0f + knobH + 2.0f + (float) tbH;
        const float top = y + std::max (0.0f, (cellH - blockH) * 0.5f);

        c.label.setBounds (juce::Rectangle<float> (x + 2.0f, top, cellW - 4.0f, labelH).toNearestInt());
        const int tbW = (int) juce::jmin (96.0f, cellW - 16.0f);
        c.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, tbW, tbH);
        c.slider.setBounds (juce::Rectangle<float> (x + 4.0f, top + labelH, cellW - 8.0f,
                                                    knobH + 4.0f + (float) tbH).toNearestInt());
    }
}

void ModulePanel::paint (juce::Graphics& g)
{
    CardComponent::paint (g);
    const int w = getWidth();

    g.setFont (capsFont (10.0f));
    g.setColour (kTextDim);
    g.drawText ("PROCESSOR", 18, 15, 200, 14, juce::Justification::centredLeft, false);

    g.setFont (uiFont (24.0f, true));
    g.setColour (kText);
    g.drawText (group, 18, 31, w - 150, 32, juce::Justification::centredLeft, false);

    if (visualEq) return;
    g.setFont (uiFont (12.5f, false));
    g.setColour (kTextDim);
    g.drawFittedText (description, 18, 72, w - 36, 36, juce::Justification::topLeft, 2);

    g.setColour (kCardBorder);
    g.fillRect (18, 112, w - 36, 1);

    g.setFont (uiFont (10.5f, false));
    g.setColour (kTextMuted);
    g.drawText ("Drag a dial vertically, use arrow keys, or type a value.",
                18, getHeight() - 24, w - 36, 16, juce::Justification::centredLeft, false);
}

//==============================================================================
void FooterBar::setTexts (const juce::String& leftText, const juce::String& rightText,
                          juce::Colour rightCol)
{
    if (leftText == left && rightText == right && rightCol == rightColour)
        return;
    left = leftText;
    right = rightText;
    rightColour = rightCol;
    repaint();
}

void FooterBar::paint (juce::Graphics& g)
{
    g.setFont (uiFont (11.5f, false));
    g.setColour (kTextDim);
    g.drawText (left, 14, 0, getWidth() - 28, getHeight(), juce::Justification::centredLeft, false);

    g.setFont (uiFont (11.5f, true));
    g.setColour (rightColour);
    g.drawText (right, getWidth() - 14 - 440, 0, 440, getHeight(), juce::Justification::centredRight, false);
}

//==============================================================================
namespace
{
constexpr double kCalCountdownSeconds = 3.0;

const juce::String kSpeechScript =
    "\"Peter packed a crisp bag of popcorn, took the bright blue keys, and quickly called Kate. "
    "Six shiny seashells sit beside the steep creek. Bob picked plump berries, tapped the desk "
    "twice, and spoke clearly about the big broadcast.\"";
} // namespace

CalibrationModal::CalibrationModal (MicForgeAudioProcessor& p)
    : proc (p)
{
    auto setupBtn = [this] (ConsoleButton& b, const juce::String& text, juce::Colour fill,
                            juce::Colour textCol, juce::Colour borderCol, std::function<void()> cb)
    {
        b.setButtonText (text);
        b.fill = fill;
        b.onFill = fill;
        b.border = borderCol;
        b.textColour = textCol;
        b.onTextColour = textCol;
        b.radius = 8.0f;
        b.fontSize = 13.0f;
        b.bold = true;
        b.onClick = std::move (cb);
        addAndMakeVisible (b);
    };

    setupBtn (readyButton, "Ready", kTeal, kDark, juce::Colour (0),
              [this] { if (onReady) onReady(); });
    readyButton.fontSize = 20.0f;
    setupBtn (skipButton, "Skip", juce::Colour (0xFF18222B), kTextSoft, kCardBorder,
              [this] { if (onSkip) onSkip(); });
    skipButton.fontSize = 19.0f;
    setupBtn (stopButton, "Stop & Use", kAmber, kDark, juce::Colour (0),
              [this] { if (onStop) onStop(); });
    stopButton.fontSize = 20.0f;
    setupBtn (cancelButton, "Cancel", juce::Colour (0), kTextDim, juce::Colour (0),
              [this] { if (onCancel) onCancel(); });
    cancelButton.bold = false;
    cancelButton.fontSize = 19.0f;

    setupBtn (closeButton, juce::String::fromUTF8 ("\xC3\x97"), juce::Colour (0), kTextDim, juce::Colour (0),
              [this] { if (onCancel) onCancel(); });
    closeButton.fontSize = 28.0f;
    closeButton.bold = false;

    setVisible (false);
    setInterceptsMouseClicks (true, true);
}

void CalibrationModal::setState (Mode newMode,
                                 CalibrationTake newTake,
                                 int countdownRemaining,
                                 float recordProgress,
                                 int targetSeconds,
                                 const juce::String& errorText,
                                 bool canSkip,
                                 bool isRecalibrate)
{
    const bool modeChanged = (newMode != mode);
    const bool takeChanged = (newTake != take);
    const bool wasHidden = (mode == Mode::hidden);
    mode = newMode;
    take = newTake;
    countdown = countdownRemaining;
    progress = recordProgress;
    targetSecs = std::max (1, targetSeconds);
    error = errorText;
    skipAllowed = canSkip;
    recalibrate = isRecalibrate;

    if (mode == Mode::hidden)
    {
        setVisible (false);
        return;
    }
    if (wasHidden)
        setVisible (true);
    if (modeChanged && mode == Mode::analyzing)
        animStartMs = juce::Time::getMillisecondCounterHiRes();

    readyButton.setVisible (mode == Mode::prep);
    skipButton.setVisible (mode == Mode::prep || mode == Mode::countdown);
    skipButton.setEnabled (skipAllowed);
    skipButton.setButtonText (take == CalibrationTake::loud ? "Skip"
                              : (skipAllowed ? "Skip (keep)" : "Skip"));
    skipButton.setTooltip (take == CalibrationTake::loud
                               ? "Skip the optional loud take and analyze now."
                               : (skipAllowed ? "Keep your existing take and continue."
                                              : "Required for your first calibration."));
    stopButton.setVisible (mode == Mode::recording);
    cancelButton.setVisible (mode == Mode::prep || mode == Mode::countdown || mode == Mode::recording);
    closeButton.setVisible (mode != Mode::analyzing);

    if (modeChanged || takeChanged || wasHidden)
        resized();
    repaint();
}

void CalibrationModal::resized()
{
    const int maxW = std::max (420, getWidth() - 32);
    const int cardW = std::min (780, maxW);
    const bool speechLayout = (take == CalibrationTake::speech && mode != Mode::analyzing);
    const int maxH = std::max (360, getHeight() - 32);
    const int targetH = mode == Mode::analyzing ? 410
                      : speechLayout ? (mode == Mode::prep ? 740 : 700)
                      : (mode == Mode::prep ? 590 : 540);
    const int cardH = std::min (targetH, maxH);
    cardBounds = juce::Rectangle<int> ((getWidth() - cardW) / 2,
                                       (getHeight() - cardH) / 2,
                                       cardW, cardH);

    closeButton.setBounds (cardBounds.getRight() - 52, cardBounds.getY() + 14, 40, 40);

    const int btnH = 50;
    const int btnY = cardBounds.getBottom() - 26 - btnH;
    cancelButton.setBounds (cardBounds.getX() + 28, btnY, 120, btnH);

    int right = cardBounds.getRight() - 28;
    if (mode == Mode::prep)
    {
        readyButton.setBounds (right - 164, btnY, 164, btnH);
        right -= 164 + 14;
        const int skipW = skipAllowed && take != CalibrationTake::loud ? 190 : 140;
        skipButton.setBounds (right - skipW, btnY, skipW, btnH);
    }
    else if (mode == Mode::countdown)
    {
        const int skipW = skipAllowed && take != CalibrationTake::loud ? 190 : 140;
        skipButton.setBounds (right - skipW, btnY, skipW, btnH);
    }
    else if (mode == Mode::recording)
    {
        stopButton.setBounds (right - 186, btnY, 186, btnH);
    }
}

void CalibrationModal::paint (juce::Graphics& g)
{
    if (mode == Mode::hidden)
        return;

    // Dim backdrop blocking interaction with the controls behind the wizard.
    g.fillAll (juce::Colour (0xCC050A0E));

    const auto card = cardBounds.toFloat();
    // Subtle soft shadow.
    for (int i = 4; i >= 1; --i)
    {
        g.setColour (juce::Colour (0x18000000));
        g.fillRoundedRectangle (card.expanded ((float) i * 4.0f, (float) i * 4.5f).translated (0.0f, (float) i * 2.0f),
                                18.0f + (float) i * 2.0f);
    }
    g.setColour (kCard);
    g.fillRoundedRectangle (card, 16.0f);
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (card.reduced (0.5f), 16.0f, 1.0f);

    const int padX = 34;
    const int x = cardBounds.getX() + padX;
    const int w = cardBounds.getWidth() - padX * 2;
    int y = cardBounds.getY() + 28;

    if (mode == Mode::analyzing)
    {
        const double elapsedSec = (juce::Time::getMillisecondCounterHiRes() - animStartMs) * 0.001;
        const float cx = card.getCentreX();
        const float cy = (float) cardBounds.getY() + 108.0f;

        // Soft pulsing halo.
        const float pulse = 0.5f + 0.5f * (float) std::sin (elapsedSec * 3.2);
        g.setColour (kTeal.withAlpha (0.08f + 0.08f * pulse));
        g.fillEllipse (cx - 54.0f - pulse * 8.0f, cy - 54.0f - pulse * 8.0f,
                       108.0f + pulse * 16.0f, 108.0f + pulse * 16.0f);
        g.setColour (juce::Colour (0xFF102026));
        g.fillEllipse (cx - 42.0f, cy - 42.0f, 84.0f, 84.0f);
        g.setColour (kTealDeep);
        g.drawEllipse (cx - 42.0f, cy - 42.0f, 84.0f, 84.0f, 2.0f);

        // Animated equalizer bars inside the circle.
        static const float phases[] = { 0.0f, 1.1f, 2.3f, 3.4f, 4.5f };
        g.setColour (kTeal);
        for (int i = 0; i < 5; ++i)
        {
            const float wave = 0.35f + 0.65f * (0.5f + 0.5f * (float) std::sin (elapsedSec * 5.0 + phases[i]));
            const float bh = 12.0f + wave * 34.0f;
            const float bx = cx - 18.0f + (float) i * 9.0f;
            g.drawLine (bx, cy - bh * 0.5f, bx, cy + bh * 0.5f, 4.0f);
        }

        g.setFont (uiFont (30.0f, true));
        g.setColour (kText);
        g.drawFittedText ("Making your microphone sound dreamy...", x, cardBounds.getY() + 178, w, 78,
                          juce::Justification::centred, 2);

        g.setFont (uiFont (20.0f, false));
        g.setColour (kTextDim);
        const juce::String sub = recalibrate
            ? "Re-fitting your chain from stored takes and re-applying Reference Match..."
            : "Measuring your noise floor, shaping EQ, taming sibilance, and dialing in dynamics.";
        g.drawFittedText (sub, x + 12, cardBounds.getY() + 266, w - 24, 72,
                          juce::Justification::centredTop, 2);

        // Subtle sweeping progress bar.
        const auto bar = juce::Rectangle<float> ((float) x + 64.0f, (float) cardBounds.getBottom() - 42.0f,
                                                 (float) w - 128.0f, 6.0f);
        g.setColour (kTrack);
        g.fillRoundedRectangle (bar, 3.0f);
        const float sweep = (float) std::fmod (elapsedSec * 0.55, 1.0);
        const float segW = bar.getWidth() * 0.34f;
        const float segX = bar.getX() + (bar.getWidth() - segW) * (0.5f - 0.5f * std::cos (sweep * juce::MathConstants<float>::twoPi));
        g.setColour (kTeal);
        g.fillRoundedRectangle (bar.withX (segX).withWidth (segW), 3.0f);
        return;
    }

    // ---- Step indicator dots (1 · 2 · 3) ----
    const int stepIndex = (int) take;
    {
        const float dotR = 6.0f;
        const float startX = (float) x;
        const float dotY = (float) y + 12.0f;
        for (int i = 0; i < 3; ++i)
        {
            const bool done = i < stepIndex;
            const bool active = i == stepIndex;
            g.setColour (active ? (take == CalibrationTake::speech ? kAmber : kTeal)
                                : (done ? kTealDeep : kTrack));
            const float segW = active ? 32.0f : 16.0f;
            const float sx = startX + (float) i * 26.0f + (i > stepIndex ? 16.0f : 0.0f);
            g.fillRoundedRectangle (sx, dotY - dotR * 0.5f, segW, dotR, dotR * 0.5f);
        }

        const bool important = (take == CalibrationTake::speech);
        const juce::String stepLabel =
            take == CalibrationTake::noise  ? "STEP 1 OF 3" + kDot + "ROOM NOISE"
          : take == CalibrationTake::speech ? "STEP 2 OF 3" + kDot + "NORMAL SPEECH" + kDot + "IMPORTANT"
                                            : "STEP 3 OF 3" + kDot + "LOUD TAKE" + kDot + "OPTIONAL";
        g.setFont (makeFont ("Segoe UI", 18.0f, true, 0.04f));
        g.setColour (important ? kAmber : kTeal);
        g.drawText (stepLabel, x + 106, y, w - 150, 24, juce::Justification::centredLeft, false);
    }
    y += 42;

    // ---- Helper for the Step 2 script card ----
    auto drawScriptCard = [&] (int topY, int height)
    {
        const auto box = juce::Rectangle<float> ((float) x, (float) topY, (float) w, (float) height);
        g.setColour (kInset);
        g.fillRoundedRectangle (box, 12.0f);
        g.setColour (kInsetBorder);
        g.drawRoundedRectangle (box.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (kTeal);
        g.fillRoundedRectangle (box.getX(), box.getY() + 12.0f, 4.0f, box.getHeight() - 24.0f, 2.0f);

        g.setFont (makeFont ("Segoe UI", 16.0f, true, 0.04f));
        g.setColour (kTeal);
        g.drawText ("READ ALOUD (K, P, B, T, D, S, SH)", x + 22, topY + 14, w - 38, 22,
                    juce::Justification::centredLeft, false);
        g.setFont (uiFont (24.0f, false));
        g.setColour (kText);
        g.drawFittedText (kSpeechScript, x + 22, topY + 42, w - 40, height - 56,
                          juce::Justification::topLeft, 8);
    };

    if (mode == Mode::prep)
    {
        const juce::String headline =
            take == CalibrationTake::noise  ? "Get ready to clickity-clack"
          : take == CalibrationTake::speech ? "Talk in your regular voice"
                                            : "Show us some excitement!";
        const juce::String body =
            take == CalibrationTake::noise
                ? "Get ready to clickity-clack your keyboard and mouse" + kDash
                  + "we need to understand your noise floor so clicks don't trigger your mic. Stay quiet while we listen."
          : take == CalibrationTake::speech
                ? "Now this is the main setup. Sit as you would on stream, Discord, or while recording, and talk regularly. Read the script below so we can catch hard letters like K, P, B, T, D, and S."
                : "This is the part where you go all out! You just won a game, hit a million $ jackpot, or inherited 3 bubble gums. Show us excitement!";

        g.setFont (uiFont (34.0f, true));
        g.setColour (kText);
        g.drawText (headline, x, y, w, 46, juce::Justification::centredLeft, false);
        y += 56;

        g.setFont (uiFont (21.0f, false));
        g.setColour (kTextSoft);
        const int bodyH = take == CalibrationTake::speech ? 128 : 132;
        g.drawFittedText (body, x, y, w, bodyH, juce::Justification::topLeft, 5);
        y += bodyH + 18;

        if (take == CalibrationTake::speech)
        {
            drawScriptCard (y, 266);
            y += 284;
        }
        else
        {
            const auto tipBox = juce::Rectangle<float> ((float) x, (float) y, (float) w, 108.0f);
            g.setColour (kInset);
            g.fillRoundedRectangle (tipBox, 12.0f);
            g.setColour (kInsetBorder);
            g.drawRoundedRectangle (tipBox.reduced (0.5f), 12.0f, 1.0f);
            const juce::String tip = take == CalibrationTake::noise
                ? "Records " + juce::String (targetSecs) + " seconds" + kDot
                  + "Keep the mic where it normally sits and the same gain as speech. No talking!"
                : "Records " + juce::String (targetSecs) + " seconds" + kDot
                  + "Same mic distance as Step 2. Shout, cheer, or laugh" + kDash + "used only for compressor & limiter.";
            g.setFont (uiFont (20.0f, false));
            g.setColour (kTextDim);
            g.drawFittedText (tip, x + 22, y + 14, w - 44, 80, juce::Justification::centredLeft, 3);
            y += 126;
        }

        if (error.isNotEmpty())
        {
            const auto errBox = juce::Rectangle<float> ((float) x, (float) y, (float) w, 74.0f);
            g.setColour (kAmberBg);
            g.fillRoundedRectangle (errBox, 10.0f);
            g.setColour (kAmberBorder);
            g.drawRoundedRectangle (errBox.reduced (0.5f), 10.0f, 1.0f);
            g.setFont (uiFont (18.5f, true));
            g.setColour (kAmber);
            g.drawFittedText (error, x + 18, y + 8, w - 36, 58, juce::Justification::centredLeft, 3);
        }
        else
        {
            g.setFont (uiFont (18.5f, false));
            g.setColour (kTextMuted);
            const juce::String hint = (take != CalibrationTake::loud && ! skipAllowed)
                ? "Press Ready for a 3-second countdown before recording starts."
                : "Press Ready for a 3-second countdown, or Skip to move on.";
            g.drawFittedText (hint, x, y + 4, w, 48, juce::Justification::centredLeft, 2);
        }
        return;
    }

    if (mode == Mode::countdown)
    {
        const juce::String sub =
            take == CalibrationTake::noise  ? "Hands on keyboard & mouse" + kDash + "stay quiet..."
          : take == CalibrationTake::speech ? "Get ready to read the script in your normal voice..."
                                            : "Deep breath" + kDash + "get ready to cheer!";
        g.setFont (uiFont (24.0f, true));
        g.setColour (kTextSoft);
        g.drawFittedText (sub, x, y, w, 42, juce::Justification::centred, 2);
        y += 52;

        if (take == CalibrationTake::speech)
        {
            drawScriptCard (y, 260);
            y += 280;
        }

        const float cx = card.getCentreX();
        const float r = take == CalibrationTake::speech ? 70.0f : 86.0f;
        const float cy = (float) y + r + (take == CalibrationTake::speech ? 18.0f : 56.0f);
        g.setColour (kInset);
        g.fillEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour (kTeal);
        g.drawEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f, 4.0f);

        g.setFont (makeFont ("Segoe UI", take == CalibrationTake::speech ? 72.0f : 90.0f, true));
        g.setColour (kText);
        g.drawText (juce::String (std::max (1, countdown)),
                    (int) (cx - r), (int) (cy - r), (int) (r * 2.0f), (int) (r * 2.0f),
                    juce::Justification::centred, false);

        g.setFont (makeFont ("Segoe UI", 18.0f, true, 0.04f));
        g.setColour (kTextDim);
        g.drawText ("STARTING RECORDING", x, (int) (cy + r + 18.0f), w, 26,
                    juce::Justification::centred, false);
        return;
    }

    if (mode == Mode::recording)
    {
        // Recording pill badge + timer.
        const float elapsed = juce::jlimit (0.0f, 1.0f, progress) * (float) targetSecs;
        const juce::String tag = juce::String ("RECORDING") + kDot
            + (take == CalibrationTake::noise ? "NOISE"
               : take == CalibrationTake::speech ? "SPEECH" : "LOUD");
        const auto pillFont = makeFont ("Segoe UI", 16.5f, true, 0.04f);
        const float pillW = textW (pillFont, tag) + 46.0f;
        const auto pill = juce::Rectangle<float> ((float) x, (float) y, pillW, 36.0f);
        g.setColour (kAmberBg);
        g.fillRoundedRectangle (pill, 8.0f);
        g.setColour (kAmberBorder);
        g.drawRoundedRectangle (pill, 8.0f, 1.0f);
        g.setColour (kAmber);
        g.fillEllipse (pill.getX() + 13.0f, pill.getCentreY() - 5.0f, 10.0f, 10.0f);
        g.setFont (pillFont);
        g.drawText (tag, (int) pill.getX() + 30, (int) pill.getY(), (int) pillW, (int) pill.getHeight(),
                    juce::Justification::centredLeft, false);

        g.setFont (numFont (22.0f, true));
        g.setColour (kTextSoft);
        g.drawText (juce::String (elapsed, 1) + " / " + juce::String (targetSecs) + " s",
                    (int) (pill.getRight() + 16.0f), y, 220, 36,
                    juce::Justification::centredLeft, false);
        y += 52;

        if (take == CalibrationTake::speech)
        {
            drawScriptCard (y, 260);
            y += 280;
        }
        else
        {
            const juce::String prompt = take == CalibrationTake::noise
                ? "Clickity-clack your keyboard and mouse" + kDash + "no talking!"
                : "Go all out! Shout, cheer, or laugh!";
            g.setFont (uiFont (24.0f, true));
            g.setColour (kText);
            g.drawFittedText (prompt, x, y, w, 46, juce::Justification::centredLeft, 2);
            y += 58;
        }

        // Live waveform box.
        const int waveH = std::max (110, cardBounds.getBottom() - 102 - y);
        const auto wf = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) waveH);
        g.setColour (kInset);
        g.fillRoundedRectangle (wf, 12.0f);
        g.setColour (kInsetBorder);
        g.drawRoundedRectangle (wf.reduced (0.5f), 12.0f, 1.0f);

        const auto inner = wf.reduced (12.0f, 14.0f);
        const float centreY = inner.getCentreY();
        const float ampH = inner.getHeight() * 0.44f;
        const int buckets = std::max (40, (int) inner.getWidth() / 3);
        const auto live = proc.getLiveWaveformMinMax (buckets);

        g.setColour (juce::Colour (0xFF22323E));
        g.drawHorizontalLine ((int) centreY, inner.getX(), inner.getRight());
        g.setColour (kTeal);
        for (int b = 0; b < buckets && (size_t) (b * 2 + 1) < live.size(); ++b)
        {
            const float bx = inner.getX() + ((float) b + 0.5f) * inner.getWidth() / (float) buckets;
            const float mn = live[(size_t) (b * 2)];
            const float mx = live[(size_t) (b * 2 + 1)];
            if (mx > mn + 1.0e-5f)
                g.drawLine (bx, centreY - mx * ampH, bx, centreY - mn * ampH, 2.2f);
        }

        // Progress bar at bottom of waveform.
        const auto bar = juce::Rectangle<float> (wf.getX() + 12.0f, wf.getBottom() - 12.0f,
                                                 wf.getWidth() - 24.0f, 6.0f);
        g.setColour (kTrack);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (kTeal);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress)), 3.0f);
    }
}

//==============================================================================
MicForgeAudioProcessorEditor::MicForgeAudioProcessorEditor (MicForgeAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processor (p),
      analyzer (p),
      sessionBar (p),
      chain (p),
      calModal (p)
{
    setLookAndFeel (&lnf);

    helpButton.setButtonText ("Help");
    helpButton.fill = kCard;
    helpButton.border = kCardBorder;
    helpButton.textColour = kText;
    helpButton.radius = 9.0f;
    helpButton.fontSize = 13.0f;
    helpButton.setTooltip ("Open the MicForge user guide on GitHub");
    helpButton.onClick = []
    {
        const juce::URL guide ("https://github.com/alexander-shch/MicForge/blob/main/docs/USER_GUIDE.md");
        if (! guide.launchInDefaultBrowser())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                "MicForge Help", "Could not open the browser. Visit " + guide.toString (false));
    };
    addAndMakeVisible (helpButton);

    presetButton.setButtonText ("Presets");
    presetButton.border = kCardBorder;
    presetButton.fontSize = 13.0f;
    presetButton.setTooltip ("Save or load the complete MicForge settings");
    presetButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "Save current preset...");
        menu.addItem (2, "Load preset...");
        auto safe = juce::Component::SafePointer<MicForgeAudioProcessorEditor> (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetButton),
            [safe] (int choice)
            {
                if (safe != nullptr && choice != 0) safe->choosePreset (choice == 1);
            });
    };
    addAndMakeVisible (presetButton);

    resetButton.setButtonText ("Reset");
    resetButton.fill = juce::Colour (0xFF18222B);
    resetButton.border = kCardBorder;
    resetButton.textColour = kText;
    resetButton.radius = 9.0f;
    resetButton.fontSize = 13.0f;
    resetButton.setTooltip ("Restore default settings and clear Reference Match. Keep the learned noise profile.");
    resetButton.onClick = [this] { resetAllParameters(); };
    addAndMakeVisible (resetButton);

    calibrateButton.radius = 9.0f;
    calibrateButton.fontSize = 13.5f;
    calibrateButton.bold = true;
    setCalibrateIdle();
    calibrateButton.onClick = [this] { startStopCalibration(); };
    addAndMakeVisible (calibrateButton);

    recalibrateButton.setButtonText ("Recalibrate");
    recalibrateButton.fill = juce::Colour (0xFF18222B);
    recalibrateButton.onFill = juce::Colour (0xFF18222B);
    recalibrateButton.border = kCardBorder;
    recalibrateButton.textColour = kText;
    recalibrateButton.onTextColour = kText;
    recalibrateButton.radius = 9.0f;
    recalibrateButton.fontSize = 12.0f;
    recalibrateButton.setTooltip ("Re-run calibration from the takes you already captured, without recording again. "
                                  "Re-applies Reference Match when a reference sample is loaded.");
    recalibrateButton.onClick = [this] { beginGuidedAnalysis (true); };
    recalibrateButton.setEnabled (false);
    addAndMakeVisible (recalibrateButton);

    analyzer.onGuidedAction = [this] (int action) { handleGuidedAction (action); };
    analyzer.onClearReferenceMatch = [this]
    {
        referenceStatus = "Reference Match cleared" + kDot + "Calibrated chain restored";
        referenceStatusUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
    };

    referenceButton.setButtonText ("Reference Match");
    referenceButton.border = kCardBorder;
    referenceButton.fontSize = 12.0f;
    referenceButton.onClick = [this]
    {
        if (! processor.hasSession()) return;
        referenceChooser = std::make_unique<juce::FileChooser> (
            "Choose a clean reference voice recording", juce::File(), "*.wav;*.flac;*.aif;*.aiff");
        auto safe = juce::Component::SafePointer<MicForgeAudioProcessorEditor> (this);
        referenceChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe] (const juce::FileChooser& chooser)
            {
                if (safe == nullptr) return;
                const auto file = chooser.getResult();
                if (file.existsAsFile())
                {
                    if (! safe->processor.startReferenceMatch (file))
                    {
                        safe->referenceStatus = "Reference match needs a captured session of at least one second";
                        safe->referenceStatusUntil = juce::Time::getMillisecondCounterHiRes() + 5000;
                    }
                }
            });
    };
    addAndMakeVisible (referenceButton);


    addAndMakeVisible (analyzer);
    addAndMakeVisible (meters);
    addAndMakeVisible (sessionBar);
    addAndMakeVisible (chain);
    chain.onSelect = [this] (int index) { selectModule (index); };
    addAndMakeVisible (footer);

    for (auto* g : chainGroups)
    {
        auto panel = std::make_unique<ModulePanel> (processor, g, descriptionForGroup (g));
        addChildComponent (*panel);
        modules.push_back (std::move (panel));
    }
    selectModule (0);

    calModal.onReady  = [this] { startStepCountdown(); };
    calModal.onSkip   = [this] { skipCurrentStep(); };
    calModal.onStop   = [this] { startStopCalibration(); };
    calModal.onCancel = [this] { cancelGuidedCalibration(); };
    addChildComponent (calModal);
    calModal.toFront (false);

    if (auto r = processor.getLatestResult())
        if (r->valid)
            analyzer.setResult (r);

    // Reopening the editor in the middle of a take / analysis (or after an uncollected
    // take): pick the state back up so the timer finishes the flow.
    if (processor.isCalRecording() || processor.isCalibrationStartPending() || processor.isAnalysisReady())
    {
        calPhase = CalPhase::recording;
        calTake = processor.getActiveCalibrationTake();
        calWaitTicks = 0;
        showGuidedRecording();
        setCalibrateRecording();
        updateCalibrationModal();
    }
    else if (processor.isCalibrationAnalysisRunning() || processor.hasPendingCalibrationResult())
    {
        calPhase = CalPhase::analyzing;
        GuidedPrompt gp;
        gp.stage = GuidedPrompt::analyzing;
        gp.step = "ANALYZING TAKES";
        gp.message = "Making your microphone sound dreamy...";
        analyzer.setGuided (gp);
        setCalibrateAnalyzing();
        updateCalibrationModal();
    }

    beforeState = processor.getAPVTS().getRawParameterValue (pid::compareDry)->load() > 0.5f;
    analyzer.setCompareBefore (beforeState);
    paramSignature = computeParameterSignature (processor);

    setResizable (true, true);
    setResizeLimits (800, 1000, 1400, 1300);
    setSize (880, 1040);
    timerCallback();
    startTimerHz (30);
}

MicForgeAudioProcessorEditor::~MicForgeAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void MicForgeAudioProcessorEditor::choosePreset (bool save)
{
    auto directory = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                         .getChildFile ("MicForge").getChildFile ("Presets");
    if (save) directory.createDirectory();
    if (! directory.isDirectory())
        directory = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    auto initial = save ? directory.getChildFile ("My MicForge.micforge") : directory;
    presetChooser = std::make_unique<juce::FileChooser> (
        save ? "Save MicForge preset" : "Load MicForge preset", initial, "*.micforge");
    auto safe = juce::Component::SafePointer<MicForgeAudioProcessorEditor> (this);
    const int chooserFlags = save ? (juce::FileBrowserComponent::saveMode
                               | juce::FileBrowserComponent::warnAboutOverwriting)
                           : (juce::FileBrowserComponent::openMode
                               | juce::FileBrowserComponent::canSelectFiles);
    presetChooser->launchAsync (chooserFlags, [safe, save] (const juce::FileChooser& chooser)
    {
        if (safe == nullptr) return;
        auto file = chooser.getResult();
        if (file == juce::File()) return;
        juce::String error;
        if (save)
        {
            if (! file.hasFileExtension ("micforge")) file = file.withFileExtension ("micforge");
            auto xml = safe->processor.createPresetXml();
            if (xml == nullptr || ! xml->writeTo (file))
                error = "Could not save the preset.";
        }
        else
        {
            auto xml = file.getSize() <= 1024 * 1024 ? juce::parseXML (file) : nullptr;
            if (xml == nullptr) error = "The preset could not be read.";
            else if (! safe->processor.restorePresetXml (*xml, error) && error.isEmpty())
                error = "Could not load the preset.";
            else if (error.isEmpty())
            {
                safe->analyzer.setResult (safe->processor.getLatestResult());
                safe->analyzer.syncFromParameters();
                safe->analyzer.refreshReference();
            }
        }
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                "MicForge Presets", error);
        else
        {
            safe->presetButton.setButtonText (save ? "Saved" : "Loaded");
            safe->presetFlashUntil = juce::Time::getMillisecondCounterHiRes() + 2200;
        }
    });
}

void MicForgeAudioProcessorEditor::selectModule (int index)
{
    selectedModule = juce::jlimit (0, (int) modules.size() - 1, index);
    for (int i = 0; i < (int) modules.size(); ++i)
        modules[(size_t) i]->setVisible (i == selectedModule);
    chain.setSelected (selectedModule);
}

void MicForgeAudioProcessorEditor::setCalibrateIdle()
{
    calibrateButton.setEnabled (true);
    calibrateButton.setButtonText ("Calibrate");
    calibrateButton.fill = kTeal;
    calibrateButton.onFill = kTeal;
    calibrateButton.textColour = kDark;
    calibrateButton.onTextColour = kDark;
    calibrateButton.repaint();
}

void MicForgeAudioProcessorEditor::setCalibrateRecording()
{
    calibrateButton.setEnabled (true);
    calibrateButton.setButtonText ("Stop & Use");
    calibrateButton.fill = kAmber;
    calibrateButton.onFill = kAmber;
    calibrateButton.textColour = kDark;
    calibrateButton.onTextColour = kDark;
    calibrateButton.repaint();
}

void MicForgeAudioProcessorEditor::setCalibrateLoudChoice()
{
    setCalibrateIdle();
}

void MicForgeAudioProcessorEditor::setCalibrateAnalyzing()
{
    calibrateButton.setEnabled (false);
    calibrateButton.setButtonText ("Analyzing...");
    calibrateButton.fill = kAmber;
    calibrateButton.onFill = kAmber;
    calibrateButton.textColour = kDark;
    calibrateButton.onTextColour = kDark;
    calibrateButton.repaint();
}

void MicForgeAudioProcessorEditor::resetAllParameters()
{
    processor.resetToDefaults();
    analyzer.syncFromParameters();
    analyzer.refreshReference();
    resetFlashUntilMs = juce::Time::getMillisecondCounterHiRes() + 2200.0;
}

void MicForgeAudioProcessorEditor::startStopCalibration()
{
    if (calPhase == CalPhase::idle || calPhase == CalPhase::loudChoice)
    {
        startGuidedCalibration();
    }
    else if (calPhase == CalPhase::recording)
    {
        if (processor.isCalRecording())
        {
            processor.requestCalibrationStop();
        }
        else if (processor.isCalibrationStartPending())
        {
            // Audio has not picked the take up yet: cancel it and go back to prep.
            processor.requestCalibrationStop();
            enterStepPrep (calTake);
        }
    }
}

void MicForgeAudioProcessorEditor::startGuidedCalibration()
{
    resetFlashUntilMs = 0.0;
    calIsRecalibrate = false;
    calModalError.clear();
    analyzer.setFailureText ({});
    analyzer.setResult (nullptr);

    // A complete set of takes means the user is starting over; a partial set (for example
    // noise kept after a failed speech take) continues where it stopped.
    if (processor.hasCalibrationTake (CalibrationTake::noise)
        && processor.hasCalibrationTake (CalibrationTake::speech))
        processor.clearCalibrationTakes();

    if (! processor.hasCalibrationTake (CalibrationTake::noise))
        enterStepPrep (CalibrationTake::noise);
    else if (! processor.hasCalibrationTake (CalibrationTake::speech))
        enterStepPrep (CalibrationTake::speech);
    else
        enterStepPrep (CalibrationTake::loud);
}

void MicForgeAudioProcessorEditor::enterStepPrep (CalibrationTake take, const juce::String& errorMessage)
{
    calTake = take;
    calPhase = CalPhase::prep;
    calWaitTicks = 0;
    calCountdownEndMs = 0.0;
    calLastCountdownSec = 0;
    calModalError = errorMessage;
    setCalibrateIdle();
    analyzer.setGuided (GuidedPrompt {});
    updateCalibrationModal();
}

void MicForgeAudioProcessorEditor::startStepCountdown()
{
    if (calPhase != CalPhase::prep)
        return;
    calModalError.clear();
    calPhase = CalPhase::countdown;
    calCountdownEndMs = juce::Time::getMillisecondCounterHiRes() + kCalCountdownSeconds * 1000.0;
    calLastCountdownSec = (int) kCalCountdownSeconds;
    updateCalibrationModal();
}

void MicForgeAudioProcessorEditor::skipCurrentStep()
{
    if (calPhase != CalPhase::prep && calPhase != CalPhase::countdown)
        return;
    if (calTake == CalibrationTake::noise)
    {
        if (! processor.hasCalibrationTake (CalibrationTake::noise))
            return;
        if (! processor.hasCalibrationTake (CalibrationTake::speech))
            enterStepPrep (CalibrationTake::speech);
        else
            enterStepPrep (CalibrationTake::loud);
    }
    else if (calTake == CalibrationTake::speech)
    {
        if (! processor.hasCalibrationTake (CalibrationTake::speech))
            return;
        enterStepPrep (CalibrationTake::loud);
    }
    else
    {
        // Skipping Step 3 keeps any existing loud take if one is already stored, otherwise clears it.
        if (! processor.hasCalibrationTake (CalibrationTake::loud))
            processor.clearCalibrationTake (CalibrationTake::loud);
        beginGuidedAnalysis (false);
    }
}

void MicForgeAudioProcessorEditor::cancelGuidedCalibration()
{
    if (calPhase == CalPhase::analyzing)
        return;
    if (calPhase == CalPhase::recording && (processor.isCalRecording() || processor.isCalibrationStartPending()))
        processor.requestCalibrationStop();
    calPhase = CalPhase::idle;
    calWaitTicks = 0;
    calCountdownEndMs = 0.0;
    calModalError.clear();
    analyzer.setGuided (GuidedPrompt {});
    setCalibrateIdle();
    updateCalibrationModal();
}

void MicForgeAudioProcessorEditor::beginCalibrationTake (CalibrationTake take)
{
    calTake = take;
    calPhase = CalPhase::recording;
    calWaitTicks = 0;
    calModalError.clear();
    analyzer.setFailureText ({});
    processor.requestCalibrationStart (take);
    setCalibrateRecording();
    showGuidedRecording();
    updateCalibrationModal();
}

void MicForgeAudioProcessorEditor::showGuidedRecording()
{
    GuidedPrompt p;
    p.stage = calTake == CalibrationTake::noise ? GuidedPrompt::noise
            : calTake == CalibrationTake::speech ? GuidedPrompt::speech : GuidedPrompt::loud;
    p.progress = processor.isCalRecording() ? processor.getCalibrationProgress() : 0.0f;
    p.seconds = std::max (1, (int) std::round (processor.getCalibrationTargetSeconds (calTake)));
    if (calTake == CalibrationTake::noise)
    {
        p.step = "STEP 1 OF 3" + kDot + "ROOM NOISE";
        p.message = "Clickity-clack your keyboard and mouse" + kDash + "no talking! Same mic distance and gain as speech.";
    }
    else if (calTake == CalibrationTake::speech)
    {
        p.step = "STEP 2 OF 3" + kDot + "NORMAL SPEECH";
        p.message = "Read at your normal volume: " + kSpeechScript;
    }
    else
    {
        p.step = "STEP 3 OF 3" + kDot + "LOUD TAKE (OPTIONAL)";
        p.message = "Go all out! Shout, cheer, or laugh at the same distance" + kDash + "used only to fit compressor & limiter.";
    }
    analyzer.setGuided (p);
}

void MicForgeAudioProcessorEditor::updateCalibrationModal()
{
    const bool canSkip = (calTake == CalibrationTake::loud)
                         || processor.hasCalibrationTake (calTake);
    const int target = std::max (1, (int) std::round (processor.getCalibrationTargetSeconds (calTake)));
    const float progress = processor.isCalRecording() ? processor.getCalibrationProgress() : 0.0f;
    int cdRemaining = 0;
    if (calPhase == CalPhase::countdown)
    {
        const double remMs = calCountdownEndMs - juce::Time::getMillisecondCounterHiRes();
        cdRemaining = std::max (1, (int) std::ceil (remMs / 1000.0));
    }

    CalibrationModal::Mode mode = CalibrationModal::Mode::hidden;
    switch (calPhase)
    {
        case CalPhase::prep:      mode = CalibrationModal::Mode::prep; break;
        case CalPhase::countdown: mode = CalibrationModal::Mode::countdown; break;
        case CalPhase::recording: mode = CalibrationModal::Mode::recording; break;
        case CalPhase::analyzing: mode = CalibrationModal::Mode::analyzing; break;
        case CalPhase::idle:
        case CalPhase::loudChoice:
        default:                  mode = CalibrationModal::Mode::hidden; break;
    }

    calModal.setState (mode, calTake, cdRemaining, progress, target, calModalError, canSkip, calIsRecalibrate);
    if (mode != CalibrationModal::Mode::hidden)
        calModal.toFront (false);
}

void MicForgeAudioProcessorEditor::enterLoudChoice()
{
    calPhase = CalPhase::loudChoice;
    calWaitTicks = 0;
    analyzer.setFailureText ({});
    analyzer.setLoudButtonLabels (processor.hasCalibrationTake (CalibrationTake::loud) ? "Retake Loud" : "Capture Loud",
                                  processor.hasCalibrationTake (CalibrationTake::loud) ? "Analyze With Loud" : "Skip Loud");
    GuidedPrompt p;
    p.stage = GuidedPrompt::loudChoice;
    p.step = "TAKES READY" + kDot + "OPTIONAL LOUD TAKE";
    p.message = "Noise and speech takes are stored. Add a loud take to fit the compressor and limiter, or analyze now.";
    analyzer.setGuided (p);
    setCalibrateLoudChoice();
    updateCalibrationModal();
}

void MicForgeAudioProcessorEditor::handleGuidedAction (int action)
{
    if (calPhase != CalPhase::loudChoice)
        return;
    switch (action)
    {
        case AnalyzerCard::retakeNoise:
            processor.clearCalibrationTake (CalibrationTake::noise);
            enterStepPrep (CalibrationTake::noise);
            break;
        case AnalyzerCard::retakeSpeech:
            processor.clearCalibrationTake (CalibrationTake::speech);
            enterStepPrep (CalibrationTake::speech);
            break;
        case AnalyzerCard::captureLoud:
            processor.clearCalibrationTake (CalibrationTake::loud);
            enterStepPrep (CalibrationTake::loud);
            break;
        case AnalyzerCard::skipLoud:
            if (! processor.hasCalibrationTake (CalibrationTake::loud))
                processor.clearCalibrationTake (CalibrationTake::loud);
            beginGuidedAnalysis (false);
            break;
        default:
            break;
    }
}

void MicForgeAudioProcessorEditor::beginGuidedAnalysis (bool reapplyReference)
{
    if (calPhase == CalPhase::analyzing || calPhase == CalPhase::recording || calPhase == CalPhase::countdown)
        return;
    if (! processor.hasCalibrationTakesForAnalysis())
    {
        analyzer.setFailureText ("Record the room noise and normal speech takes before calibrating.");
        return;
    }
    calPhase = CalPhase::analyzing;
    calIsRecalibrate = reapplyReference;
    calWaitTicks = 0;
    calModalError.clear();
    analyzer.setFailureText ({});
    GuidedPrompt p;
    p.stage = GuidedPrompt::analyzing;
    p.step = reapplyReference ? "RECALIBRATING" + kDot + "STORED TAKES" : "ANALYZING TAKES";
    p.message = "Making your microphone sound dreamy...";
    analyzer.setGuided (p);
    setCalibrateAnalyzing();
    updateCalibrationModal();
    if (! processor.startCalibrationAnalysis (reapplyReference))
    {
        calPhase = CalPhase::idle;
        analyzer.setGuided (GuidedPrompt {});
        setCalibrateIdle();
        updateCalibrationModal();
        analyzer.setFailureText ("Calibration failed: could not start the analysis. Try again.");
    }
}

void MicForgeAudioProcessorEditor::finishGuidedAnalysis()
{
    const bool reapply = processor.hasRetainedReference();
    calPhase = CalPhase::idle;
    calIsRecalibrate = false;
    calWaitTicks = 0;
    calModalError.clear();
    setCalibrateIdle();
    analyzer.setGuided (GuidedPrompt {});
    updateCalibrationModal();
    auto result = processor.collectCalibrationAnalysis();
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (result != nullptr && result->valid)
    {
        analyzer.setFailureText ({});
        analyzer.setResult (result);
        referenceStatus = reapply ? "Recalibrated from stored takes" + kDot + "Reference Match re-applied"
                                  : juce::String ("Calibrated from your takes");
        referenceStatusUntil = now + 6000.0;
    }
    else
    {
        analyzer.setResult (nullptr);
        const juce::String why = (result != nullptr && ! result->error.empty())
                                     ? juce::String (result->error)
                                     : juce::String ("analysis failed");
        analyzer.setFailureText ("Calibration failed: " + why);
    }
    analyzer.refreshReference();
    analyzer.syncFromParameters();
}

void MicForgeAudioProcessorEditor::failCalibrationTake (const juce::String& message, bool toLoudChoice)
{
    calWaitTicks = 0;
    if (toLoudChoice)
    {
        enterStepPrep (CalibrationTake::loud, message);
    }
    else
    {
        enterStepPrep (calTake, message);
    }
}

void MicForgeAudioProcessorEditor::timerCallback()
{
    auto& apvts = processor.getAPVTS();
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (presetFlashUntil > 0 && now >= presetFlashUntil)
    {
        presetFlashUntil = 0;
        presetButton.setButtonText ("Presets");
    }

    juce::String matchStatus;
    if (processor.collectReferenceMatch (matchStatus))
    {
        analyzer.refreshReference();
        referenceStatus = matchStatus;
        referenceStatusUntil = now + 8000;
    }
    const bool calBusy = calPhase == CalPhase::prep || calPhase == CalPhase::countdown
                         || calPhase == CalPhase::recording || calPhase == CalPhase::analyzing
                         || processor.isCalRecording() || processor.isCalibrationStartPending()
                         || processor.isCalibrationAnalysisRunning();
    referenceButton.setEnabled (processor.hasSession() && ! processor.isReferenceMatchRunning() && ! calBusy);
    recalibrateButton.setEnabled (processor.hasCalibrationTakesForAnalysis() && ! calBusy
                                  && ! processor.isReferenceMatchRunning()
                                  && (calPhase == CalPhase::idle || calPhase == CalPhase::loudChoice));

    // Session bar UI (session adoption/render happens on the message thread).
    sessionBar.refresh();

    // Re-render the processed side of the session shortly after any parameter change
    // so auditioning while tweaking stays in sync with the live chain. The render runs on a
    // background thread; finished results are adopted here and stale jobs are discarded.
    {
        if (! processor.isSessionRefreshRunning() && processor.hasPendingSessionRefresh())
            processor.collectSessionRefresh();

        const uint64_t sig = computeParameterSignature (processor);
        if (sig != paramSignature) analyzer.refreshReference();
        if (processor.hasSession() && ! processor.isSessionRecording())
        {
            if (sig != paramSignature)
            {
                paramSignature = sig;
                paramDirtyAtMs = now;
            }
            if (paramDirtyAtMs > 0.0 && now - paramDirtyAtMs >= 180.0
                && ! processor.isSessionRefreshRunning())
            {
                if (processor.startSessionRefresh())
                    paramDirtyAtMs = 0.0;
            }
        }
        else
        {
            paramSignature = sig;
            if (! processor.hasSession())
                paramDirtyAtMs = 0.0;
        }
    }

    const bool rec = processor.isCalRecording();

    // ---- guided calibration flow: prep -> countdown -> take -> next step -> analyzing ----
    if (calPhase == CalPhase::prep)
    {
        // Modal is waiting for Ready / Skip / Cancel.
    }
    else if (calPhase == CalPhase::countdown)
    {
        const double remMs = calCountdownEndMs - now;
        if (remMs <= 0.0)
        {
            beginCalibrationTake (calTake);
        }
        else
        {
            const int sec = std::max (1, (int) std::ceil (remMs / 1000.0));
            if (sec != calLastCountdownSec)
            {
                calLastCountdownSec = sec;
                updateCalibrationModal();
            }
        }
    }
    else if (calPhase == CalPhase::recording)
    {
        if (rec || processor.isCalibrationStartPending())
        {
            calWaitTicks = 0;
            showGuidedRecording();
            updateCalibrationModal();
        }
        else if (processor.isAnalysisReady())
        {
            calWaitTicks = 0;
            juce::String error;
            const bool stored = processor.storeCalibrationTake (calTake, &error);
            if (! stored)
            {
                failCalibrationTake (error, calTake == CalibrationTake::loud);
            }
            else if (calTake == CalibrationTake::noise)
            {
                if (! processor.hasCalibrationTake (CalibrationTake::speech))
                    enterStepPrep (CalibrationTake::speech);
                else
                    enterStepPrep (CalibrationTake::loud);
            }
            else if (calTake == CalibrationTake::speech)
            {
                if (! processor.hasCalibrationTake (CalibrationTake::noise))
                    enterStepPrep (CalibrationTake::noise);
                else
                    enterStepPrep (CalibrationTake::loud);
            }
            else
            {
                calPhase = CalPhase::idle;
                beginGuidedAnalysis (false);
            }
        }
        else if (++calWaitTicks >= 3)
        {
            failCalibrationTake ("No audio was captured - check the input device and try again.", false);
        }
    }
    else if (calPhase == CalPhase::analyzing)
    {
        if (processor.hasPendingCalibrationResult() && ! processor.isCalibrationAnalysisRunning())
            finishGuidedAnalysis();
        else
            calModal.repaint();
    }
    else
    {
        // A take captured by the processor before the editor existed (or left over from a
        // previous editor instance): pick it up rather than showing idle.
        if (rec || processor.isCalibrationStartPending() || processor.isAnalysisReady())
        {
            calPhase = CalPhase::recording;
            calTake = processor.getActiveCalibrationTake();
            calWaitTicks = 0;
            showGuidedRecording();
            setCalibrateRecording();
            updateCalibrationModal();
        }
        else if (processor.hasPendingCalibrationResult() && ! processor.isCalibrationAnalysisRunning())
        {
            calPhase = CalPhase::analyzing;
            analyzer.setGuided (GuidedPrompt {});
            finishGuidedAnalysis();
        }
        else
        {
            analyzer.tickLive();
        }
    }

    const bool before = apvts.getRawParameterValue (pid::compareDry)->load() > 0.5f;
    if (before != beforeState || before != analyzer.isBefore())
    {
        beforeState = before;
        analyzer.setCompareBefore (before);
    }
    analyzer.syncFromParameters();

    const float inDb = processor.getInputLevelDb();
    const float outDb = processor.getOutputLevelDb();
    const bool sessionPlaying = processor.isSessionPlaying();
    const float gr = before ? 0.0f
                           : (sessionPlaying ? 0.0f
                                             : (processor.getCompGrDb() + processor.getDeEssGrDb() + processor.getLimiterGrDb()));
    meters.setState (inDb, outDb, gr);
    chain.refreshEnabledStates();

    // footer
    const juce::String leftText = juce::String (processor.getCurrentSampleRate() / 1000.0, 1) + " kHz" + kDot
                                  + (processor.getTotalNumOutputChannels() >= 2 ? "Stereo" : "Mono");
    juce::String rightText;
    juce::Colour rc = kTeal;
    if (processor.isReferenceMatchRunning())
    {
        rightText = "Analyzing reference...";
        rc = kAmber;
    }
    else if (referenceStatusUntil > now)
    {
        rightText = referenceStatus;
        rc = kTeal;
    }
    else if (resetFlashUntilMs > now)
    {
        rightText = "Defaults restored";
        rc = kTextSoft;
    }
    else if (processor.isInputSilent() && ! sessionPlaying)
    {
        rightText = "No input signal" + kDot + "Standalone: \"Unmute Input\"";
        rc = kAmber;
    }
    else if (processor.isSessionRecording())
    {
        rightText = "Session recording" + kDot + "press Stop when done";
        rc = kAmber;
    }
    else if (sessionPlaying)
    {
        const bool matched = before && apvts.getRawParameterValue (pid::compareMatch)->load() > 0.5f;
        rightText = "Session" + kDot + (before ? (matched ? "Before raw (level matched)" : "Before raw")
                                               : (matched ? "After processed (level matched)" : "After processed"));
        rc = before ? kAmber : kTeal;
    }
    else if (calPhase == CalPhase::prep)
    {
        rightText = calTake == CalibrationTake::noise ? "Step 1" + kDot + "Ready to record room noise"
                  : calTake == CalibrationTake::speech ? "Step 2" + kDot + "Ready to read the script"
                  : "Step 3" + kDot + "Optional loud take";
        rc = kAmber;
    }
    else if (calPhase == CalPhase::countdown)
    {
        rightText = "Starting in " + juce::String (std::max (1, calLastCountdownSec)) + "...";
        rc = kAmber;
    }
    else if (calPhase == CalPhase::recording)
    {
        rightText = calTake == CalibrationTake::noise ? "Room noise take" + kDot + "clickity-clack"
                  : calTake == CalibrationTake::speech ? "Speech take" + kDot + "read the script"
                  : "Loud take" + kDot + "show excitement";
        rc = kAmber;
    }
    else if (calPhase == CalPhase::loudChoice)
    {
        rightText = "Takes ready" + kDot + "add a loud take or analyze";
        rc = kAmber;
    }
    else if (calPhase == CalPhase::analyzing)
    {
        rightText = "Making your microphone sound dreamy...";
        rc = kTeal;
    }
    else if (before)
    {
        rightText = "Before" + kDot + "chain bypassed";
        rc = kAmber;
    }
    else if (processor.getLatestResult() != nullptr)
    {
        rightText = "After" + kDot + "chain restored";
        rc = kTeal;
    }
    else
    {
        rightText = "After" + kDot + "chain active";
        rc = kTeal;
    }
    footer.setTexts (leftText, rightText, rc);
}

void MicForgeAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBg);

    // logo tile
    const auto logo = juce::Rectangle<float> (14.0f, 14.0f, 44.0f, 44.0f);
    g.setColour (juce::Colour (0xFF102026));
    g.fillRoundedRectangle (logo, 12.0f);
    g.setColour (juce::Colour (0xFF2C6662));
    g.drawRoundedRectangle (logo.reduced (0.5f), 12.0f, 1.0f);

    static const float barH[] = { 8.0f, 15.0f, 22.0f, 14.0f, 9.0f };
    g.setColour (kTeal);
    for (int i = 0; i < 5; ++i)
    {
        const float x = logo.getX() + 11.0f + (float) i * 5.6f;
        const float hh = barH[i];
        g.drawLine (x, logo.getCentreY() - hh * 0.5f, x, logo.getCentreY() + hh * 0.5f, 2.6f);
    }

    g.setFont (uiFont (21.0f, true, 0.02f));
    g.setColour (kText);
    g.drawText ("MICFORGE", 70, 15, 260, 26, juce::Justification::centredLeft, false);

    g.setFont (capsFont (9.5f));
    g.setColour (kTextDim);
    g.drawText ("VOICE CONSOLE", 71, 43, 240, 16, juce::Justification::centredLeft, false);

    g.setColour (juce::Colour (0xFF17232D));
    g.fillRect (14, 82, getWidth() - 28, 1);
}

void MicForgeAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    // header buttons
    const int topY = 14, btnH = 40;
    int right = getWidth() - 14;
    calibrateButton.setBounds (right - 112, topY, 112, btnH);
    right -= 112 + 8;
    recalibrateButton.setBounds (right - 96, topY, 96, btnH);
    right -= 96 + 8;
    resetButton.setBounds (right - 72, topY, 72, btnH);
    right -= 72 + 8;
    referenceButton.setBounds (right - 112, topY, 112, btnH);
    right -= 112 + 8;
    helpButton.setBounds (right - 52, topY, 52, btnH);
    right -= 52 + 8;
    presetButton.setBounds (right - 76, topY, 76, btnH);

    area.removeFromTop (92);
    footer.setBounds (area.removeFromBottom (34));
    area.reduce (14, 0);
    area.removeFromTop (6);

    // Flow, top to bottom: record (session bar) -> see (input analyzer + meters) -> adjust (chain).
    sessionBar.setBounds (area.removeFromTop (96));
    area.removeFromTop (10);
    analyzer.setBounds (area.removeFromTop (306));
    area.removeFromTop (10);
    meters.setBounds (area.removeFromTop (58));
    area.removeFromTop (10);

    auto bottom = area;
    bottom.removeFromBottom (8);
    chain.setBounds (bottom.removeFromLeft (204));
    bottom.removeFromLeft (12);
    for (auto& m : modules)
        m->setBounds (bottom);

    calModal.setBounds (getLocalBounds());
}


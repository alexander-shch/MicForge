#include "PluginEditor.h"
#include "ReleaseCheck.h"
#include "FactoryPresets.h"
#include "ReleaseVersion.h"
#include <BinaryData.h>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

using namespace turdpolish;
using namespace mfui;

namespace
{
const juce::String kDot = juce::String::fromUTF8 (" \xC2\xB7 ");
const juce::String kDash = juce::String::fromUTF8 (" \xE2\x80\x94 ");
constexpr const char* chainGroups[] = { "Gate", "Denoise", "Plosive Filter", "De-Click", "Clarity",
    "Room Echo Reduction", "EQ", "Dynamic EQ", "Compressor", "De-Esser", "Gain Rider",
    "Pitch Correction", "Voice FX", "Reverb", "Limiter", "Global" };
constexpr int numEffects = (int) std::size (chainGroups) - 1;
constexpr auto levelMatchHelp = "Evens out the loudness of Before and After so you can compare how "
                                "the processing sounds at similar volume during session playback.";
const juce::Colour superstarAccent (0xFFFF750B), superstarBackground (0xFF0B0A09),
                   superstarPanel (0xFF171617), superstarBorder (0xFF52321E),
                   superstarText (0xFFF8F9FA);

juce::Rectangle<int> superstarCardBounds (juce::Rectangle<int> area)
{
    area = area.withTrimmedBottom (135);
    return area.withSizeKeepingCentre (std::min (536, area.getWidth() - 48), 400);
}

void drawCentredInk (juce::Graphics& g, const juce::Font& font, const juce::String& text,
                     juce::Rectangle<float> area, juce::Justification alignment = juce::Justification::centred)
{
    if (text.isEmpty() || area.isEmpty()) return;

    juce::GlyphArrangement glyphs;
    glyphs.addFittedText (font, text, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                          alignment, 1, 0.8f);
    juce::Path letters;
    glyphs.createPath (letters);
    const auto ink = letters.getBounds();
    const float xOffset = alignment.testFlags (juce::Justification::horizontallyCentred)
        ? area.getCentreX() - ink.getCentreX() : 0.0f;
    g.fillPath (letters, juce::AffineTransform::translation (xOffset, area.getCentreY() - ink.getCentreY()));
}

juce::ColourGradient superstarRainbow (juce::Rectangle<float> bounds)
{
    auto gradient = juce::ColourGradient::horizontal (juce::Colour (0xFFFF6FAD), bounds.getX(),
                                                      juce::Colour (0xFFBA89FF), bounds.getRight());
    gradient.addColour (0.25, juce::Colour (0xFFFF925E));
    gradient.addColour (0.47, juce::Colour (0xFFFFD66E));
    gradient.addColour (0.72, juce::Colour (0xFF7BE8DA));
    return gradient;
}

void drawSuperstarStar (juce::Graphics& g, juce::Point<float> centre, float radius)
{
    juce::Path star;
    star.addStar (centre, 5, radius * 0.46f, radius);
    g.setGradientFill (superstarRainbow (star.getBounds()));
    g.fillPath (star);
}

void drawSuperstarBackdrop (juce::Graphics& g, juce::Rectangle<float> area, float glow)
{
    g.fillAll (superstarBackground);

    // Let each colour fall off before it reaches the centre of the controls.
    const auto wash = [&g, glow] (juce::Rectangle<float> strip, juce::Point<float> edge,
                                  juce::Point<float> inside, juce::Colour colour)
    {
        juce::ColourGradient gradient (colour.withAlpha (glow), edge,
                                       colour.withAlpha (0.0f), inside, false);
        gradient.addColour (0.36, colour.withAlpha (glow * 0.32f));
        g.setGradientFill (gradient);
        g.fillRect (strip);
    };

    const float horizontalDepth = area.getWidth() * (0.24f + 0.08f * glow);
    const float verticalDepth = area.getHeight() * (0.19f + 0.07f * glow);
    wash (area.withWidth (horizontalDepth), area.getTopLeft(),
          area.getTopLeft().translated (horizontalDepth, 0.0f), juce::Colour (0xFFE84219));
    wash (area.withLeft (area.getRight() - horizontalDepth), area.getTopRight(),
          area.getTopRight().translated (-horizontalDepth, 0.0f), kAccentLight);
    wash (area.withHeight (verticalDepth), area.getTopLeft(),
          area.getTopLeft().translated (0.0f, verticalDepth), superstarAccent);
    wash (area.withTop (area.getBottom() - verticalDepth), area.getBottomLeft(),
          area.getBottomLeft().translated (0.0f, -verticalDepth), juce::Colour (0xFFDB391A));

    const auto rim = area.reduced (3.0f);
    g.setColour (superstarAccent.withAlpha (glow * 0.11f));
    g.drawRoundedRectangle (rim, 15.0f, 7.0f);
    auto gradient = juce::ColourGradient::horizontal (kAccentLight, rim.getX(), superstarAccent, rim.getRight());
    gradient.multiplyOpacity (0.22f + 0.56f * glow);
    g.setGradientFill (gradient);
    g.drawRoundedRectangle (rim, 15.0f, 2.0f);
}

juce::StringArray choiceLabels (const char* id)
{
    if (std::strcmp (id, pid::noiseMode) == 0) return { "Balanced", "Fan", "Keyboard", "Room" };
    if (std::strcmp (id, pid::pitchKey) == 0) return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    if (std::strcmp (id, pid::pitchScale) == 0) return { "Chromatic", "Major", "Minor" };
    if (std::strcmp (id, pid::fxMode) == 0) return { "Off", "Radio", "Telephone", "Robot", "Cinematic" };
    if (std::strcmp (id, pid::chainOrder) == 0) return { "EQ > Comp > De-Esser", "EQ > De-Esser > Comp",
        "Comp > EQ > De-Esser", "Comp > De-Esser > EQ", "De-Esser > EQ > Comp", "De-Esser > Comp > EQ" };
    return {};
}

// Only an explicit menu choice changes the effect's enable parameter. Host state
// updates can still update the combo without changing another parameter.
class FxChoiceBox final : public juce::ComboBox
{
public:
    std::function<void (int)> onChoice;
    void showPopup() override
    {
        juce::PopupMenu menu;
        for (int i = 0; i < getNumItems(); ++i)
            menu.addItem (getItemId (i), getItemText (i), true, getSelectedItemIndex() == i);
        juce::Component::SafePointer<FxChoiceBox> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int id)
        {
            if (safe == nullptr || id == 0) return;
            safe->setSelectedId (id, juce::sendNotificationSync);
            if (safe->onChoice) safe->onChoice (id);
        });
    }
};

const char* enableParamForGroup (const juce::String& g)
{
    if (g == "Gate") return pid::gateEnabled;
    if (g == "Denoise") return pid::nrEnabled;
    if (g == "EQ") return pid::eqEnabled;
    if (g == "Plosive Filter") return pid::plosiveEnabled;
    if (g == "De-Click") return pid::clickEnabled;
    if (g == "Clarity") return pid::clarityEnabled;
    if (g == "Room Echo Reduction") return pid::echoEnabled;
    if (g == "Pitch Correction") return pid::pitchEnabled;
    if (g == "Voice FX") return pid::fxEnabled;
    if (g == "Dynamic EQ") return pid::dynamicEqEnabled;
    if (g == "Gain Rider") return pid::riderEnabled;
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
        return "Denoise estimates background noise automatically. Calibration can provide a recorded noise profile. Raise Amount for a quieter background, or lower it if speech sounds watery.";
    if (g == "EQ")
        return "High-pass filter and four peaking bands. Adjust the tone directly or use calibration to suggest settings.";
    if (g == "Plosive Filter") return "Reduces low-frequency bursts from P and B sounds. Increase Amount for stronger protection.";
    if (g == "De-Click") return "Suppresses isolated sample spikes. Higher sensitivity can affect bright consonants.";
    if (g == "Clarity") return "Adds a gentle presence boost for speech intelligibility.";
    if (g == "Room Echo Reduction") return "Attenuates decaying room tails. Use a light setting to preserve natural word endings.";
    if (g == "Pitch Correction") return "Corrects monophonic singing toward the selected scale. Enabled processing adds 40 ms of latency.";
    if (g == "Voice FX") return "Choose a character effect and blend it with the original voice.";
    if (g == "Dynamic EQ")
        return "Cuts a frequency range only when its band level exceeds the threshold. Start with a low-mid frequency and adjust Max cut to taste.";
    if (g == "Gain Rider")
        return "Slowly adjusts speech level toward Target. Noise floor prevents boosting quiet background sound. Max gain limits both boost and cut.";
    if (g == "Compressor")
        return "Evens out level differences so quiet words stay audible. Adjust threshold, ratio and makeup directly or use calibration for a starting point.";
    if (g == "De-Esser")
        return "Dynamic attenuation above the chosen frequency. Adjust the frequency, threshold and maximum reduction directly.";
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
    if (db <= -90.0f) return "< -90 dBFS";
    return juce::String (db, 1) + " dBFS";
}

juce::String formatSeconds (double seconds)
{
    return juce::String (juce::jmax (0.0, seconds), 1);
}

uint64_t computeParameterSignature (TurdPolishAudioProcessor& p)
{
    uint64_t h = 1469598103934665603ull;
    h ^= p.isSuperstarEnabled() ? (uint64_t) (p.getSuperstarMix() * 1000000.0f) + 1 : 0;
    h *= 1099511628211ull;
    h ^= p.getReferenceRevision();
    h *= 1099511628211ull;
    for (auto* param : p.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
        {
            const auto& id = ranged->getParameterID();
            if (id == pid::monitorEnabled || id == pid::compareDry || id == pid::compareMatch
                || id == pid::liveBypass)
                continue;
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
    setColour (juce::Label::backgroundWhenEditingColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::outlineWhenEditingColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::highlightColourId, kAccentFill);
    setColour (juce::TextEditor::highlightedTextColourId, kText);
    setColour (juce::CaretComponent::caretColourId, kAccentLight);
}

void KnobValueLabel::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    const float radius = b.getHeight() * 0.5f;
    g.setColour (findColour (juce::Label::backgroundColourId));
    g.fillRoundedRectangle (b, radius);
    g.setColour (isBeingEdited() ? kAccent : findColour (juce::Label::outlineColourId));
    g.drawRoundedRectangle (b, radius, 1.0f);
    if (! isBeingEdited())
    {
        g.setColour (findColour (juce::Label::textColourId));
        drawCentredInk (g, getFont(), getText(), b.reduced (4.0f, 0.0f));
    }
}

//==============================================================================
ConsoleLookAndFeel::ConsoleLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, kInset);
    setColour (juce::ComboBox::outlineColourId, kInsetBorder);
    setColour (juce::ComboBox::textColourId, kText);
    setColour (juce::ComboBox::arrowColourId, kTextDim);
    setColour (juce::ComboBox::focusedOutlineColourId, kAccentDeep);
    setColour (juce::PopupMenu::backgroundColourId, kCard);
    setColour (juce::PopupMenu::textColourId, kTextSoft);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kAccentFill);
    setColour (juce::PopupMenu::highlightedTextColourId, kAccent);
    setColour (juce::TooltipWindow::backgroundColourId, kCard);
    setColour (juce::TooltipWindow::textColourId, kTextSoft);
    setColour (juce::TooltipWindow::outlineColourId, kCardBorder);
    setColour (juce::Slider::backgroundColourId, kTrack);
    setColour (juce::Slider::trackColourId, kAccent);
    setColour (juce::Slider::thumbColourId, kText);
    setColour (juce::AlertWindow::backgroundColourId, kCard);
    setColour (juce::AlertWindow::outlineColourId, kCardBorder);
    setColour (juce::AlertWindow::textColourId, kText);
    setColour (juce::TextButton::buttonColourId, kControl);
    setColour (juce::TextButton::textColourOffId, kText);
}

juce::Rectangle<int> ConsoleLookAndFeel::getTooltipBounds (const juce::String& text,
                                                         juce::Point<int> mousePosition,
                                                         juce::Rectangle<int> parentArea)
{
    return juce::LookAndFeel_V4::getTooltipBounds (text, mousePosition, parentArea)
        .expanded (8, 5).constrainedWithin (parentArea);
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
    g.setGradientFill (juce::ColourGradient::vertical (kControl.brighter (0.14f), square.getY(),
                                                      kInset, square.getBottom()));
    g.fillEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2.0f, bodyR * 2.0f);
    g.setColour (kCardBorder);
    g.drawEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2.0f, bodyR * 2.0f, 1.0f);

    // outer arc track
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (kTrack);
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float angle = rotaryStartAngle + juce::jlimit (0.0f, 1.0f, sliderPos) * (rotaryEndAngle - rotaryStartAngle);
    if (angle > rotaryStartAngle + 0.02f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, rotaryStartAngle, angle, true);
        g.setGradientFill (juce::ColourGradient::horizontal (kAccent, square.getX(),
                                                            kAccentLight, square.getRight()));
        g.strokePath (value, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // thumb dot at the end of the value arc
    const juce::Point<float> p (centre.x + std::sin (angle) * arcR, centre.y - std::cos (angle) * arcR);
    const float dotR = juce::jlimit (2.1f, 2.8f, thick * 0.68f);
    g.setColour (kText);
    g.fillEllipse (p.x - dotR, p.y - dotR, dotR * 2.0f, dotR * 2.0f);
}

juce::Label* ConsoleLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* l = new KnobValueLabel();
    l->setColour (juce::Label::textColourId, slider.isColourSpecified (juce::Slider::textBoxTextColourId)
        ? slider.findColour (juce::Slider::textBoxTextColourId) : kText);
    l->setColour (juce::Label::textWhenEditingColourId, l->findColour (juce::Label::textColourId));
    l->setColour (juce::Label::backgroundColourId, slider.isColourSpecified (juce::Slider::textBoxBackgroundColourId)
        ? slider.findColour (juce::Slider::textBoxBackgroundColourId) : kInset);
    l->setColour (juce::Label::outlineColourId, slider.isColourSpecified (juce::Slider::textBoxOutlineColourId)
        ? slider.findColour (juce::Slider::textBoxOutlineColourId) : kInsetBorder);
    l->setJustificationType (juce::Justification::centred);
    l->setFont (numFont (12.0f, true));
    l->setText (slider.getTextFromValue (slider.getValue()), juce::dontSendNotification);
    return l;
}

void ConsoleLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                           bool highlighted, bool down)
{
    const float pw = 34.0f, ph = 18.0f;
    const auto area = button.getLocalBounds().toFloat();
    const auto pill = juce::Rectangle<float> (area.getX(), area.getCentreY() - ph * 0.5f, pw, ph);
    const bool on = button.getToggleState();

    const auto fill = on ? kAccent : kTrack;
    g.setColour (down ? fill.darker (0.18f) : highlighted ? fill.brighter (0.13f) : fill);
    g.fillRoundedRectangle (pill, ph * 0.5f);

    const float kr = ph - 4.0f;
    const float kx = on ? pill.getRight() - kr - 2.0f : pill.getX() + 2.0f;
    g.setColour (on ? kDark : kTextSoft);
    g.fillEllipse (kx, pill.getY() + 2.0f, kr, kr);

    g.setColour (kTextSoft);
    drawCentredInk (g, uiFont (12.0f, false), button.getButtonText(),
                juce::Rectangle<float> (pill.getRight() + 8.0f, area.getY(), area.getWidth() - pw - 8.0f, area.getHeight()),
                juce::Justification::centredLeft);
    if (button.hasKeyboardFocus (true))
    {
        g.setColour (kAccentLight);
        g.drawRoundedRectangle (area.reduced (0.5f), 6.0f, 1.5f);
    }
}

void ConsoleLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                       int, int, int, int, juce::ComboBox& box)
{
    const auto b = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    g.setColour (kInset);
    g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
    const bool focused = box.hasKeyboardFocus (true);
    g.setColour (focused ? kAccentLight : box.isMouseOver() ? kAccentDeep : kInsetBorder);
    g.drawRoundedRectangle (b, b.getHeight() * 0.5f, focused ? 1.8f : 1.0f);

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
    setWantsKeyboardFocus (true);
}

void ConsoleSlider::paint (juce::Graphics& g)
{
    juce::Slider::paint (g);
    if (hasKeyboardFocus (true))
    {
        g.setColour (kAccentLight);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f, 1.5f);
    }
}

void SuperstarButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto frame = getLocalBounds().toFloat().reduced (1.0f);
    if (getToggleState())
    {
        const float radius = frame.getHeight() * 0.5f;
        g.setColour (down ? superstarPanel.darker (0.2f) : highlighted ? kControl : superstarPanel);
        g.fillRoundedRectangle (frame, radius);
        g.setColour (highlighted || hasKeyboardFocus (false) ? kAccentLight : superstarBorder);
        g.drawRoundedRectangle (frame, radius, 1.0f);

        const auto font = uiFont (12.0f, true);
        const float textWidth = juce::GlyphArrangement::getStringWidth (font, getButtonText());
        const float iconX = frame.getCentreX() - (textWidth + 26.0f) * 0.5f;
        const float cy = frame.getCentreY();
        juce::Path arrow;
        arrow.startNewSubPath (iconX + 6, cy - 5);
        arrow.lineTo (iconX + 1, cy);
        arrow.lineTo (iconX + 6, cy + 5);
        arrow.startNewSubPath (iconX + 1, cy);
        arrow.lineTo (iconX + 14, cy);
        g.setColour (kAccentLight);
        g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
        g.setColour (superstarText);
        drawCentredInk (g, font, getButtonText(), frame.withLeft (iconX + 26.0f),
                        juce::Justification::centredLeft);
        return;
    }

    const auto border = superstarRainbow (frame);
    const auto fill = juce::ColourGradient::horizontal (
        juce::Colour (down ? 0xFF4E202E : highlighted ? 0xFF4F2436 : 0xFF351D31), frame.getX(),
        juce::Colour (highlighted ? 0xFF37334F : 0xFF201D36), frame.getRight());
    g.setGradientFill (fill);
    g.fillRoundedRectangle (frame, 13.0f);
    g.setGradientFill (border);
    g.drawRoundedRectangle (frame, 13.0f, highlighted || hasKeyboardFocus (false) ? 2.3f : 1.5f);

    const auto badge = juce::Rectangle<float> (44.0f, 44.0f)
        .withCentre ({ frame.getX() + 34.0f, frame.getCentreY() });
    g.setColour (juce::Colours::white.withAlpha (0.09f));
    g.fillEllipse (badge);
    drawSuperstarStar (g, badge.getCentre(), 17.0f);

    auto textArea = frame.toNearestInt().reduced (16, 0).withTrimmedLeft (50);
    const auto action = textArea.removeFromRight (108).reduced (0, 17);
    g.setColour (juce::Colours::black.withAlpha (0.3f));
    g.fillRoundedRectangle (action.toFloat(), 9.0f);
    g.setColour (isEnabled() ? superstarText : juce::Colour (0xFFE9C3DA));
    drawCentredInk (g, uiFont (12.0f, true), isEnabled() ? "Turn on" : "Unavailable",
                    action.toFloat().reduced (6.0f, 0.0f));

    textArea.removeFromRight (12);
    textArea.removeFromTop (7);
    g.setFont (uiFont (18.0f, true));
    g.setColour (juce::Colours::white);
    g.drawText (getButtonText(), textArea.removeFromTop (27), juce::Justification::centredLeft);
    g.setFont (uiFont (12.0f));
    g.setColour (juce::Colour (0xFFFFCFE5));
    g.drawText ("Singing mode: saturation, doubling and ducked delay",
                textArea.removeFromTop (22), juce::Justification::centredLeft);
}

void ConsoleButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    const float corner = glyph == Glyph::close ? b.getHeight() * 0.5f
                                              : std::max (radius, b.getHeight() * 0.47f);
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
        if (enabled && (on ? onFill : fill) == kAccent)
            g.setGradientFill (juce::ColourGradient::horizontal (base, b.getX(),
                                                                base.interpolatedWith (kAccentLight, 0.28f), b.getRight()));
        else
            g.setColour (base);
        g.fillRoundedRectangle (b, corner);
    }
    if (border.getAlpha() > 0)
    {
        g.setColour (enabled ? border : border.withMultipliedAlpha (0.5f));
        g.drawRoundedRectangle (b, corner, 1.0f);
    }
    if (enabled && hasKeyboardFocus (false))
    {
        g.setColour (kAccentLight);
        g.drawRoundedRectangle (b.reduced (1.0f), corner - 1.0f, 1.0f);
    }
    const auto ink = enabled ? (on ? onTextColour : textColour) : textColour.withMultipliedAlpha (0.35f);
    g.setColour (ink);
    if (glyph == Glyph::close)
    {
        const auto centre = b.getCentre();
        constexpr float half = 4.5f;
        juce::Path cross;
        cross.startNewSubPath (centre.translated (-half, -half));
        cross.lineTo (centre.translated (half, half));
        cross.startNewSubPath (centre.translated (half, -half));
        cross.lineTo (centre.translated (-half, half));
        g.strokePath (cross, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
        return;
    }
    const auto font = uiFont (fontSize, bold, kerning);
    if (glyph == Glyph::none)
    {
        drawCentredInk (g, font, getButtonText(), b.reduced (6.0f, 0.0f));
        return;
    }

    const float textW = juce::GlyphArrangement::getStringWidth (font, getButtonText());
    const float iconW = glyph == Glyph::speaker ? 18.0f : 10.0f;
    const float gap = glyph == Glyph::speaker ? 8.0f : 7.0f;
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
    else if (glyph == Glyph::speaker)
    {
        const auto speakerInk = enabled && ! on ? kAccent : ink;
        g.setColour (speakerInk);
        juce::Path speaker;
        speaker.startNewSubPath (x0 + 1.5f, cy - 3.0f);
        speaker.lineTo (x0 + 5.0f, cy - 3.0f);
        speaker.lineTo (x0 + 9.5f, cy - 6.5f);
        speaker.lineTo (x0 + 9.5f, cy + 6.5f);
        speaker.lineTo (x0 + 5.0f, cy + 3.0f);
        speaker.lineTo (x0 + 1.5f, cy + 3.0f);
        speaker.closeSubPath();
        g.fillPath (speaker);

        if (on)
        {
            g.setColour (base);
            g.drawLine (x0 + 2.0f, cy - 7.0f, x0 + 15.0f, cy + 6.0f, 3.5f);
            g.setColour (speakerInk);
            g.drawLine (x0 + 2.0f, cy - 7.0f, x0 + 15.0f, cy + 6.0f, 1.5f);
        }
        else
        {
            juce::Path waves;
            waves.startNewSubPath (x0 + 12.0f, cy - 3.0f);
            waves.quadraticTo (x0 + 15.2f, cy, x0 + 12.0f, cy + 3.0f);
            waves.startNewSubPath (x0 + 14.2f, cy - 5.3f);
            waves.quadraticTo (x0 + 19.2f, cy, x0 + 14.2f, cy + 5.3f);
            g.strokePath (waves, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
        }
        g.setColour (ink);
    }
    drawCentredInk (g, font, getButtonText(), { x0 + iconW + gap, 0.0f, textW + 2.0f, (float) getHeight() },
                    juce::Justification::centredLeft);
}

//==============================================================================
void CardComponent::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setGradientFill (juce::ColourGradient::vertical (kCard.interpolatedWith (kControl, 0.35f), b.getY(),
                                                      kCard, b.getBottom()));
    g.fillRoundedRectangle (b, kCardRadius);
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (b, kCardRadius, 1.0f);
}

DisclosureButton::DisclosureButton (const juce::String& title, const juce::String& summary)
    : juce::TextButton (title), collapsedSummary (summary)
{
    setClickingTogglesState (true);
    setWantsKeyboardFocus (true);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setDescription (summary);
}

void DisclosureButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto box = getLocalBounds().toFloat().reduced (0.5f);
    const bool expanded = getToggleState();
    const bool focused = hasKeyboardFocus (false);
    g.setColour (down ? kInset : (highlighted || expanded ? kControl : kCard));
    g.fillRoundedRectangle (box, 13.0f);
    g.setColour (focused ? kAccent : kCardBorder);
    g.drawRoundedRectangle (box, 13.0f, focused ? 1.5f : 1.0f);

    auto content = getLocalBounds().reduced (15, 0);
    const auto icon = content.removeFromLeft (24).toFloat().withSizeKeepingCentre (9.0f, 9.0f);
    juce::Path chevron;
    if (expanded)
    {
        chevron.startNewSubPath (icon.getX(), icon.getCentreY() - 2.0f);
        chevron.lineTo (icon.getCentreX(), icon.getCentreY() + 2.0f);
        chevron.lineTo (icon.getRight(), icon.getCentreY() - 2.0f);
    }
    else
    {
        chevron.startNewSubPath (icon.getCentreX() - 2.0f, icon.getY());
        chevron.lineTo (icon.getCentreX() + 2.0f, icon.getCentreY());
        chevron.lineTo (icon.getCentreX() - 2.0f, icon.getBottom());
    }
    g.setColour (expanded ? kAccentLight : kTextDim);
    g.strokePath (chevron, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    g.setColour (kText);
    g.setFont (uiFont (15.0f, true));
    g.drawText (getButtonText(), content.removeFromLeft (184), juce::Justification::centredLeft);
    if (! expanded)
    {
        g.setColour (kTextDim);
        g.setFont (uiFont (12.0f));
        g.drawFittedText (collapsedSummary, content, juce::Justification::centredRight, 1);
    }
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

ReferenceGraph makeReferenceGraph (const WaveformView& view, TurdPolishAudioProcessor& proc,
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

        g.setColour (kInset);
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
        g.setColour (kInsetBorder);
        g.drawHorizontalLine ((int) centreY, bounds.getX(), bounds.getRight());
    }

    g.setColour (kInsetBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f, 1.0f);

    auto drawFlatLine = [&]
    {
        g.setColour (kTextMuted);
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
        g.setColour (kAccent);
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
        const bool speech = guided.stage == GuidedPrompt::speech;
        const auto timerText = speech ? juce::String (elapsed, 1) + " s"
            : juce::String (elapsed, 1) + " / " + juce::String (guided.seconds) + " s";
        g.drawText (timerText,
                    (int) (pill.getRight() + 10.0f), (int) pill.getY(), 120, (int) pill.getHeight(),
                    juce::Justification::centredLeft, false);

        if (! speech)
        {
            const auto bar = juce::Rectangle<float> (inner.getX(), bounds.getBottom() - 10.0f, inner.getWidth(), 3.0f);
            g.setColour (kTrack);
            g.fillRoundedRectangle (bar, 1.5f);
            g.setColour (kAccent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, guided.progress)), 1.5f);
        }

        if (guided.progress <= 0.0f)
        {
            g.setColour (kTextDim);
            g.setFont (uiFont (12.0f));
            g.drawText ("Waiting for audio input...", (int) inner.getX(), (int) centreY - 9, (int) inner.getWidth(), 18,
                        juce::Justification::centred, false);
        }
        return;
    }

    if (activityVisible)
    {
        const auto history = proc.getActivityHistory();
        const float width = inner.getWidth() / (float) history.size();
        for (size_t i = 0; i < history.size(); ++i)
        {
            const float x = inner.getX() + (float) i * width;
            g.setColour (history[i] == 2 ? kAmber : history[i] == 1 ? kAccent : kTrack);
            const float h = history[i] == 2 ? inner.getHeight() * .85f : history[i] == 1 ? inner.getHeight() * .55f : 3.0f;
            g.fillRoundedRectangle (x, inner.getBottom() - h, std::max (1.0f, width - 1), h, 1.0f);
        }
        g.setColour (kTextSoft);
        g.setFont (uiFont (11.0f));
        g.drawText (juce::String ("30 s input activity") + kDot + "amber = clipping", inner.toNearestInt(), juce::Justification::topLeft, false);
        return;
    }
    const auto& plot = proc.getReferencePlot();
    if (referenceVisible && plot.hasPlot)
    {
        const auto graph = makeReferenceGraph (*this, proc, plot);
        g.setFont (uiFont (11.0f));
        const std::array<juce::Colour, 3> colours { kAmber, kTextDim, kAccent };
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
        graph.removeFromTop (gateOn ? 43.0f : 24.0f);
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
        const auto legendArea = inner.toNearestInt().reduced (3, 0);
        auto legend = legendArea.withHeight (20);
        auto label = [&] (const juce::String& text, int width, juce::Colour colour)
        {
            g.setColour (colour);
            g.drawText (text, legend.removeFromLeft (width), juce::Justification::centredLeft, false);
        };
        label ("Raw input peak", 122, kAccent);
        if (gateOn) label ("Gate detector", 126, gateColour);
        if (compOn)
        {
            label ("Compressor input", 110, compColour);
            label ("Threshold " + juce::String (params.compThresholdDb, 1) + " dB", 116, compColour);
            label ("Ratio " + juce::String (params.compRatio, 1) + ":1", 87, compColour);
            label (juce::String (proc.getCompGrDb(), 1) + " dB reduction", 108, compColour);
        }

        const float closeDb = params.gateThresholdDb - params.gateCloseOffsetDb;
        if (gateOn)
        {
            const char* gateStatus = "Closed";
            switch (proc.getGateState())
            {
                case SpeechGate::State::open:      gateStatus = "Open"; break;
                case SpeechGate::State::holding:   gateStatus = "Holding"; break;
                case SpeechGate::State::releasing: gateStatus = "Releasing"; break;
                case SpeechGate::State::bypassed:  gateStatus = "Bypassed"; break;
                case SpeechGate::State::closed:    break;
            }
            legend = legendArea.withTrimmedTop (20).withHeight (19);
            label (juce::String ("Gate ") + gateStatus + kDot
                   + juce::String (proc.getGateReductionDb(), 1) + " dB reduction", 245, gateColour);
            label ("Opens at " + juce::String (params.gateThresholdDb, 1) + " dB", 142, gateColour);
            label ("Closes below " + juce::String (closeDb, 1) + " dB", 170, kTextDim);
        }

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
                                                    / (TurdPolishAudioProcessor::dynamicsHistorySize - 1);
                if (! started) { path.startNewSubPath (x, y (db)); started = true; }
                else path.lineTo (x, y (db));
            }
            g.setColour (colour.withAlpha (.9f));
            g.strokePath (path, juce::PathStrokeType (1.7f));
        };
        trace (0, kAccent);
        if (gateOn) trace (1, gateColour);
        if (compOn) trace (2, compColour);
        if (gateOn)
        {
            drawDashedLine (g, graph.getX(), graph.getRight(), y (params.gateThresholdDb), 3, 4, 1.5f, gateColour);
            if (closeDb > -80.0f)
                drawDashedLine (g, graph.getX(), graph.getRight(), y (closeDb), 2, 5, 1.0f, gateColour.withAlpha (0.50f));
        }
        if (compOn) drawDashedLine (g, graph.getX(), graph.getRight(), y (params.compThresholdDb), 3, 4, 1.5f, compColour);
        return;
    }

    if (result == nullptr || ! result->valid || result->waveMin.empty())
    {
        // Idle: show the live microphone so "is my input working?" is answerable at a glance.
        const int buckets = std::max (40, (int) inner.getWidth() / 3);
        const auto live = proc.getLiveInputWaveformMinMax (buckets);
        g.setColour (kAccent.withAlpha (0.9f));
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
            const auto hint = proc.supportsSuperstar()
                ? "No input signal"
                : "No input signal. Check the microphone selected in your host.";
            g.drawFittedText (hint,
                              inner.toNearestInt().reduced (24, 8), juce::Justification::centred, 2);
        }
        else
        {
            g.setColour (kTextDim);
            g.setFont (uiFont (12.0f));
            g.drawText ("Live input" + juce::String::fromUTF8 (" \xE2\x80\x94 ")
                            + "Choose Set up mic for room noise and speech. The louder take is optional.",
                        inner.toNearestInt(), juce::Justification::centred, false);
        }
        return;
    }

    // captured waveform, rendered as striped bars from the 720-bucket envelope
    const int srcN = (int) result->waveMin.size();
    const int bars = juce::jlimit (40, 300, (int) (inner.getWidth() / 3.2f));
    const float step = inner.getWidth() / (float) bars;
    const float barW = std::max (1.4f, step * 0.64f);
    g.setColour (kAccent);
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
AnalyzerCard::AnalyzerCard (TurdPolishAudioProcessor& p)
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
    setupToggle (afterBtn, "After", kAccent, false);
    setCompare (false);

    curveButton.setButtonText ("Curve");
    curveButton.setClickingTogglesState (true);
    curveButton.setTooltip ("Show reference, input and live predicted EQ response after matching.");
    curveButton.onClick = [this]
    {
        const bool show = curveButton.getToggleState();
        dynamicsButton.setToggleState (! show, juce::dontSendNotification);
        activityButton.setToggleState (false, juce::dontSendNotification);
        wave.showActivity (false);
        wave.showDynamics (! show);
        wave.showReference (show);
    };
    addAndMakeVisible (curveButton);

    dynamicsButton.setButtonText ("Dynamics");
    dynamicsButton.setToggleState (true, juce::dontSendNotification);
    dynamicsButton.setTooltip ("Raw input does not drive the gate directly. Compare the amber detector trace "
                               "with the opening line and the dimmer closing line. Hold and release can keep "
                               "audio audible below threshold. Range sets the attenuation when fully closed.");
    dynamicsButton.onClick = [this]
    {
        activityButton.setToggleState (false, juce::dontSendNotification);
        wave.showActivity (false);
        if (dynamicsButton.getToggleState())
        {
            curveButton.setToggleState (false, juce::dontSendNotification);
            wave.showReference (false);
        }
        wave.showDynamics (dynamicsButton.getToggleState());
    };
    addAndMakeVisible (dynamicsButton);
    activityButton.setButtonText ("Activity");
    activityButton.setClickingTogglesState (true);
    activityButton.setTooltip ("Show 30 seconds of input activity. Amber marks clipping.");
    activityButton.onClick = [this]
    {
        const bool show = activityButton.getToggleState();
        curveButton.setToggleState (false, juce::dontSendNotification);
        dynamicsButton.setToggleState (! show, juce::dontSendNotification);
        wave.showReference (false);
        wave.showDynamics (! show);
        wave.showActivity (show);
    };
    addAndMakeVisible (activityButton);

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
    amountSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 22);
    amountSlider.setWantsKeyboardFocus (true);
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
    matchButton.setWantsKeyboardFocus (true);
    matchButton.setTooltip (levelMatchHelp);
    matchAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.getAPVTS(), pid::compareMatch, matchButton);
    addAndMakeVisible (matchButton);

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
    setupGuided (retakeNoiseButton, "Retake Noise", kControl, kText, kCardBorder, GuidedAction::retakeNoise);
    setupGuided (retakeSpeechButton, "Retake Speech", kControl, kText, kCardBorder, GuidedAction::retakeSpeech);
    setupGuided (loudButton, "Capture Loud", kAccent, kDark, juce::Colour (0), GuidedAction::captureLoud);
    setupGuided (skipLoudButton, "Skip Loud", kAmberBg, kAmber, kAmberBorder, GuidedAction::skipLoud);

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
    matchButton.setBounds (244, 18, 132, 28);
    curveButton.setBounds (388, 18, 70, 28);
    profileButton.setBounds (466, 18, 64, 28);
    amountSlider.setBounds (536, 18, std::max (80, getWidth()-536-96), 28);
    bypassMatch.setBounds (getWidth()-88, 18, 76, 28);
    dynamicsButton.setBounds (142, 59, 120, 22);
    activityButton.setBounds (272, 59, 92, 22);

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
        && (wave.isDynamicsVisible() || wave.isActivityVisible() || result == nullptr || ! result->valid))
        wave.repaint();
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
    g.setColour (kInset);
    g.fillRoundedRectangle (seg, 16.0f);
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (seg.reduced (0.5f), 16.0f, 1.0f);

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
        indText = guided.stage == GuidedPrompt::speech ? juce::String ("RECORDING")
            : "RECORDING " + juce::String ((int) std::round (guided.progress * 100.0f)) + "%";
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
        indCol = kAccent;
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
    const int regionX = 16;
    const int regionR = w - 16;
    const int colW = std::max (70, (regionR - regionX) / 3);

    if (guided.stage != GuidedPrompt::off)
    {
        g.setFont (capsFont (9.5f));
        g.setColour (guided.stage == GuidedPrompt::loudChoice ? kAmber : kAccent);
        g.drawText (guided.step, regionX, statsTop, regionR - regionX, 14, juce::Justification::centredLeft, false);
        g.setFont (uiFont (11.5f));
        g.setColour (kTextSoft);
        g.drawFittedText (guided.message, regionX, statsTop + 16, regionR - regionX, 38,
                          juce::Justification::topLeft, 2);
    }
    else if (result != nullptr && result->valid && result->hasMeasuredLevels)
    {
        struct Stat { const char* label; juce::String value; const char* unit; };
        const Stat stats[3] = { { "CAPTURED ROOM NOISE", juce::String (result->noiseFloorDb, 1), "dBFS" },
                                { "CAPTURED SPEECH", juce::String (result->speechLevelDb, 1), "dBFS" },
                                { "CALIBRATION SNR", juce::String (result->snrDb, 1), "dB" } };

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
    else
    {
        g.setFont (uiFont (12.0f));
        g.setColour (kTextDim);
        const auto hint = result != nullptr && result->valid
            ? "This saved calibration has no room noise or speech readings."
            : "Set up mic to measure room noise and speech.";
        g.drawText (hint, regionX, statsTop, regionR - regionX, statsH, juce::Justification::centredLeft);
    }

}

//==============================================================================
SessionBar::SessionBar (TurdPolishAudioProcessor& p)
    : proc (p)
{
    playButton.onClick = [this]
    {
        if (proc.isSessionPlaying())
        {
            proc.requestSessionStopPlayback();
            if (privatePreviewActive)
            {
                proc.setPrivateSessionPreviewEnabled (false);
                privatePreviewActive = false;
                privatePreviewStopAtMs = 0.0;
            }
        }
        else if (proc.hasSession())
        {
            const bool usePrivatePreview = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
            if (! usePrivatePreview || proc.setPrivateSessionPreviewEnabled (true))
            {
                privatePreviewActive = usePrivatePreview;
                privatePreviewStopAtMs = 0.0;
                proc.requestSessionPlay();
            }
            else
            {
                statusText = "Could not open private preview. Check your playback device.";
                statusIsError = true;
                statusUntilMs = juce::Time::getMillisecondCounterHiRes() + 7000.0;
            }
        }
        refresh();
    };
    playButton.radius = 8.0f;
    playButton.fontSize = 12.5f;
    playButton.fill = kAccent;
    playButton.onFill = kAccent;
    playButton.textColour = kDark;
    playButton.onTextColour = kDark;
    playButton.setButtonText ("Play");
    playButton.setComponentID ("session-play");
    playButton.setTooltip ("Make a voice sample with Voice test or Set up mic before playback.");
    playButton.glyph = ConsoleButton::Glyph::play;
    playButton.setEnabled (false);
    addAndMakeVisible (playButton);

    quickTestButton.setButtonText ("Voice test");
    quickTestButton.setComponentID ("session-quick-mic-test");
    quickTestButton.fill = kControl;
    quickTestButton.border = kCardBorder;
    quickTestButton.textColour = kText;
    quickTestButton.onFill = kAccentFill;
    quickTestButton.onTextColour = kAccent;
    quickTestButton.radius = 8.0f;
    quickTestButton.fontSize = 11.5f;
    quickTestButton.setTooltip (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        ? "Record up to five seconds for private Before/After playback. No calibration or WAV files are needed."
        : "Record up to five seconds for Before/After playback through the plugin output. No calibration or WAV files are needed.");
    quickTestButton.onClick = [this] { if (onQuickTest) onQuickTest(); };
    addAndMakeVisible (quickTestButton);

    loopButton.onClick = [this]
    {
        proc.setSessionLoop (! proc.isSessionLoop());
        refresh();
    };
    loopButton.radius = 8.0f;
    loopButton.fontSize = 12.0f;
    loopButton.fill = kControl;
    loopButton.onFill = kAccentFill;
    loopButton.border = kCardBorder;
    loopButton.textColour = kTextSoft;
    loopButton.onTextColour = kAccent;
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
    saveButton.fill = kControl;
    saveButton.border = kCardBorder;
    saveButton.textColour = kText;
    saveButton.setButtonText ("Save WAVs");
    saveButton.setEnabled (false);
    addAndMakeVisible (saveButton);

    loadButton.setButtonText ("Load WAV");
    loadButton.setTooltip ("Load a saved raw mic WAV for A/B playback or Reference Match.");
    loadButton.fill = kControl;
    loadButton.border = kCardBorder;
    loadButton.fontSize = 12.0f;
    loadButton.onClick = [this] { if (onLoadWav) onLoadWav(); };
    addAndMakeVisible (loadButton);

    auto setupCompare = [this] (ConsoleButton& button, const char* label, bool before)
    {
        button.setButtonText (label);
        button.setComponentID (before ? "session-before" : "session-after");
        button.fill = kControl;
        button.border = kCardBorder;
        button.textColour = kTextSoft;
        button.onFill = before ? kAmber : kAccent;
        button.onTextColour = kDark;
        button.fontSize = 12.0f;
        button.setTooltip (before ? "Hear the raw microphone signal." : "Hear the processed signal.");
        button.onClick = [this, before]
        {
            if (auto* param = proc.getAPVTS().getParameter (pid::compareDry))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (before ? 1.0f : 0.0f);
                param->endChangeGesture();
            }
            refresh();
        };
        addAndMakeVisible (button);
    };
    setupCompare (beforeButton, "Before", true);
    setupCompare (afterButton, "After", false);
    levelMatchButton.setButtonText ("Level match");
    levelMatchButton.setComponentID ("session-level-match");
    levelMatchButton.setTooltip ("Match the levels of Before and After for a fair comparison.");
    matchAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.getAPVTS(), pid::compareMatch, levelMatchButton);
    addAndMakeVisible (levelMatchButton);

    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    if (! standalone)
    {
        liveMonitorButton.setButtonText ("Live Monitor");
        liveMonitorButton.setWantsKeyboardFocus (true);
        liveMonitorButton.setTooltip ("When on, the live microphone feeds the plugin output. Turn off to mute live monitoring while auditioning a session or to avoid feedback.");
        monitorAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            proc.getAPVTS(), pid::monitorEnabled, liveMonitorButton);
        addAndMakeVisible (liveMonitorButton);
    }

    if (standalone)
    {
        localMonitorButton.setButtonText ("Local monitor");
        localMonitorButton.setWantsKeyboardFocus (true);
        localMonitorButton.setTooltip ("Send a copy to the Windows default playback device. Turning this off leaves the virtual microphone active. Use headphones to prevent feedback.");
        localMonitorButton.onClick = [this]
        {
            if (! proc.setLocalMonitorEnabled (localMonitorButton.getToggleState()))
                localMonitorButton.setToggleState (proc.isLocalMonitorEnabled(), juce::dontSendNotification);
        };
        localMonitorButton.setToggleState (proc.isLocalMonitorEnabled(), juce::dontSendNotification);
        addAndMakeVisible (localMonitorButton);
    }

    liveBypassButton.setButtonText ("Live bypass");
    liveBypassButton.setComponentID ("session-live-bypass");
    liveBypassButton.setClickingTogglesState (true);
    liveBypassButton.setTooltip ("Send unprocessed microphone audio to the output. This does not change Before/After session playback.");
    liveBypassButton.fill = kControl;
    liveBypassButton.onFill = kAmber;
    liveBypassButton.border = kCardBorder;
    liveBypassButton.textColour = kTextSoft;
    liveBypassButton.onTextColour = kDark;
    liveBypassButton.radius = 8.0f;
    liveBypassButton.fontSize = 11.5f;
    liveBypassAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        proc.getAPVTS(), pid::liveBypass, liveBypassButton);
    addAndMakeVisible (liveBypassButton);
}

juce::Rectangle<int> SessionBar::waveBounds() const
{
    const int left = loadButton.getRight() + 14;
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    const int right = getWidth() - 18 - (standalone ? 132 : 164) - 8 - 92 - 14;
    return { left, 25, juce::jmax (40, right - left), 32 };
}

void SessionBar::resized()
{
    const int y = 25, h = 32;
    playButton.setBounds (18, y, 82, h);
    loopButton.setBounds (18 + 82 + 8, y, 58, h);
    saveButton.setBounds (18 + 82 + 8 + 58 + 8, y, 86, h);
    loadButton.setBounds (saveButton.getRight() + 8, y, 88, h);
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    const int monitorWidth = standalone ? 132 : 164;
    const int monitorX = getWidth() - 18 - monitorWidth;
    liveBypassButton.setBounds (monitorX - 8 - 92, y, 92, h);
    if (standalone)
        localMonitorButton.setBounds (monitorX, y - 2, monitorWidth, 30);
    else
        liveMonitorButton.setBounds (monitorX, y - 2, monitorWidth, 30);
    quickTestButton.setBounds (18, 65, 90, 30);
    beforeButton.setBounds (114, 66, 75, 28);
    afterButton.setBounds (193, 66, 66, 28);
    levelMatchButton.setBounds (271, 65, 145, 30);
}

void SessionBar::updateButtons (bool playing, bool hasSession)
{
    const juce::String playText = playing ? juce::String ("Stop") : juce::String ("Play");
    if (playButton.getButtonText() != playText)
        playButton.setButtonText (playText);
    playButton.glyph = playing ? ConsoleButton::Glyph::stop : ConsoleButton::Glyph::play;
    const bool calBusy = proc.isCalRecording();
    const bool saveBusy = proc.isSessionSaveRunning();
    const bool playEnabled = (hasSession || playing) && ! calBusy;
    playButton.setEnabled (playEnabled);
    playButton.fill = playEnabled ? kAccent : kControl;
    playButton.textColour = playEnabled ? kDark : kTextMuted;
    playButton.setTooltip (playing ? "Stop session playback."
        : hasSession ? "Play the session for a Before/After comparison."
                     : "Make a voice sample with Voice test or Set up mic before playback.");
    const juce::String saveText = saveBusy ? juce::String ("Saving...") : juce::String ("Save WAVs");
    if (saveButton.getButtonText() != saveText)
        saveButton.setButtonText (saveText);
    saveButton.setEnabled (hasSession && ! calBusy && ! saveBusy);

    juce::String testText = "Voice test";
    if (quickTestState == QuickTestState::starting) testText = "Starting...";
    else if (quickTestState == QuickTestState::recording) testText = "Stop test";
    else if (quickTestState == QuickTestState::processing) testText = "Preparing...";
    if (quickTestButton.getButtonText() != testText)
        quickTestButton.setButtonText (testText);
    quickTestButton.setEnabled (quickTestState == QuickTestState::recording
                                || (quickTestState == QuickTestState::ready && quickTestEnabled && ! calBusy));
    quickTestButton.fill = quickTestState == QuickTestState::recording ? kAmberBg : kControl;
    quickTestButton.border = quickTestState == QuickTestState::recording ? kAmberBorder : kCardBorder;
    quickTestButton.textColour = quickTestState == QuickTestState::recording ? kAmber : kText;
    quickTestButton.repaint();

    const bool loop = proc.isSessionLoop();
    const bool before = proc.getAPVTS().getRawParameterValue (pid::compareDry)->load() > 0.5f;
    beforeButton.setToggleState (before, juce::dontSendNotification);
    afterButton.setToggleState (! before, juce::dontSendNotification);
    if (loopButton.getToggleState() != loop)
        loopButton.setToggleState (loop, juce::dontSendNotification);
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone
        && localMonitorButton.getToggleState() != proc.isLocalMonitorEnabled())
        localMonitorButton.setToggleState (proc.isLocalMonitorEnabled(), juce::dontSendNotification);
}

void SessionBar::setQuickTestState (QuickTestState state)
{
    if (quickTestState == state)
        return;
    quickTestState = state;
    refresh();
}

void SessionBar::setStatus (juce::String text, bool isError, double durationMs)
{
    statusText = std::move (text);
    statusIsError = isError;
    statusUntilMs = juce::Time::getMillisecondCounterHiRes() + durationMs;
    repaint();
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
    if (privatePreviewActive)
    {
        if (playing || proc.isSessionPlayPending())
            privatePreviewStopAtMs = 0.0;
        else if (privatePreviewStopAtMs == 0.0)
            privatePreviewStopAtMs = now + 180.0;
        else if (now >= privatePreviewStopAtMs)
        {
            proc.setPrivateSessionPreviewEnabled (false);
            privatePreviewActive = false;
            privatePreviewStopAtMs = 0.0;
        }
    }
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
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    g.drawText (standalone ? "LOCAL MONITOR" : "LIVE MONITOR",
                w - 18 - 164, 8, 164, 14, juce::Justification::centredRight, false);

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

        g.setColour (kInset);
        for (int i = 1; i < 6; ++i)
            g.drawVerticalLine ((int) (wave.getX() + wave.getWidth() * (float) i / 6.0f), wave.getY(), wave.getBottom());
        g.setColour (kInsetBorder);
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
            g.setColour (kAccent.withAlpha (0.07f));
            g.fillRect (wave.getX(), wave.getY(), wave.getWidth() * progress, wave.getHeight());

            const float step = wave.getWidth() / (float) bars;
            const float barW = std::max (1.2f, step * 0.62f);
            g.setColour (before ? kAmber : kAccent);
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
            g.setColour (kTextDim);
            g.setFont (uiFont (10.5f, false));
            const juce::String hint = wave.getWidth() < 145.0f
                ? "No sample" : "No sample yet" + kDash + "Voice test or Set up mic.";
            g.drawText (hint,
                        (int) wave.getX(), (int) centreY - 7, (int) wave.getWidth(), 14,
                        juce::Justification::centred, false);
        }
    }
    g.setColour (kInsetBorder);
    g.drawRoundedRectangle (wave.reduced (0.5f), 6.0f, 1.0f);

    g.setFont (uiFont (10.0f, false));
    g.setColour (standalone ? kTextDim : monitor ? kAccent : kAmber);
    g.drawText (standalone ? (playing ? "Private preview" : "Playback copy only")
                           : monitor ? "Mic feeds output" : "Live output muted",
                w - 18 - 164, 55, 164, 14, juce::Justification::centredRight, false);

    // status line
    const bool showTransient = statusText.isNotEmpty() && now < statusUntilMs;
    juce::String status;
    juce::Colour statusCol = kTextDim;
    if (showTransient)
    {
        status = statusText;
        statusCol = statusIsError ? kAmber : kAccent;
    }
    else if (playing)
    {
        status = before ? ("Playing Before" + kDash + "raw microphone")
                        : ("Playing After" + kDash + "processed signal");
        if (privatePreviewActive) status << "  ·  Private preview";
        statusCol = before ? kAmber : kAccent;
    }
    else if (hasSession)
    {
        status = "Session ready (" + formatSeconds (proc.getSessionDurationSeconds()) + " s)" + kDash
                 + "press Play to compare.";
        statusCol = kTextDim;
    }
    else
    {
        status = "Voice test records up to five seconds for Before/After playback. No calibration or files needed.";
        statusCol = kTextDim;
    }

    g.setFont (uiFont (11.5f, showTransient));
    g.setColour (statusCol);
    g.drawText (status, 18, 99, w - 36, 16, juce::Justification::centredLeft, true);
}

//==============================================================================
namespace
{
constexpr std::array<int, 4> overviewGroups { 0, 1, 2, 4 };
}

ChainOverview::ChainOverview (TurdPolishAudioProcessor& p) : proc (p)
{
    for (int i = 0; i < moduleCount; ++i)
    {
        auto& button = buttons[(size_t) i];
        button.setComponentID ("chain-overview-" + juce::String (i));
        button.setButtonText (moduleNames[(size_t) i]);
        button.fill = kControl;
        button.border = kCardBorder;
        button.textColour = kTextSoft;
        button.fontSize = 11.0f;
        button.setWantsKeyboardFocus (true);
        button.setTooltip ("Open " + juce::String (moduleNames[(size_t) i]) + " controls");
        button.onClick = [this, i] { if (onSelect) onSelect (i); };
        addChildComponent (button);
    }

    auto setupSimpleLabel = [this] (juce::Label& label, const juce::String& text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (uiFont (10.5f, true));
        label.setColour (juce::Label::textColourId, kTextDim);
        label.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (label);
    };
    setupSimpleLabel (noiseCleanupLabel, "Noise reduction");
    setupSimpleLabel (speechClarityLabel, "Speech clarity");
    setupSimpleLabel (voiceLevelLabel, "Voice level");

    auto setupSimpleChoice = [this] (juce::ComboBox& choice, const juce::String& id,
                                     const juce::String& tooltip)
    {
        choice.setComponentID (id);
        choice.setWantsKeyboardFocus (true);
        choice.setTooltip (tooltip);
        choice.setColour (juce::ComboBox::backgroundColourId, kControl);
        choice.setColour (juce::ComboBox::outlineColourId, kCardBorder);
        choice.setColour (juce::ComboBox::textColourId, kTextSoft);
        choice.setColour (juce::ComboBox::arrowColourId, kTextDim);
        choice.addItem ("Off", 1);
        choice.addItem ("Light", 2);
        choice.addItem ("Strong", 3);
        choice.addItem ("Custom", 4);
        choice.setItemEnabled (4, false);
        addAndMakeVisible (choice);
    };
    setupSimpleChoice (noiseCleanupChoice, "simple-background-noise",
        "Set background-noise reduction to Off, Light, or Strong. Custom appears when Advanced controls use another amount.");
    setupSimpleChoice (speechClarityChoice, "simple-speech-clarity",
        "Add a gentle presence boost for intelligibility. Custom appears when Advanced controls use another amount.");
    noiseCleanupChoice.onChange = [this]
    {
        const int choice = noiseCleanupChoice.getSelectedId();
        const float strength = choice == 2 ? 0.50f : choice == 3 ? 0.80f : 0.0f;
        auto& apvts = proc.getAPVTS();
        if (choice == 2 || choice == 3)
            if (auto* amount = apvts.getParameter (pid::nrStrength))
            {
                amount->beginChangeGesture();
                amount->setValueNotifyingHost (amount->convertTo0to1 (strength));
                amount->endChangeGesture();
            }
        if (choice != 4)
            if (auto* enabledParam = apvts.getParameter (pid::nrEnabled))
            {
                enabledParam->beginChangeGesture();
                enabledParam->setValueNotifyingHost (enabledParam->convertTo0to1 (choice == 1 ? 0.0f : 1.0f));
                enabledParam->endChangeGesture();
            }
    };
    speechClarityChoice.onChange = [this]
    {
        const int choice = speechClarityChoice.getSelectedId();
        const float amountValue = choice == 2 ? 0.35f : choice == 3 ? 0.65f : 0.0f;
        auto& apvts = proc.getAPVTS();
        if (choice == 2 || choice == 3)
            if (auto* amount = apvts.getParameter (pid::clarityAmount))
            {
                amount->beginChangeGesture();
                amount->setValueNotifyingHost (amount->convertTo0to1 (amountValue));
                amount->endChangeGesture();
            }
        if (choice != 4)
            if (auto* enabledParam = apvts.getParameter (pid::clarityEnabled))
            {
                enabledParam->beginChangeGesture();
                enabledParam->setValueNotifyingHost (enabledParam->convertTo0to1 (choice == 1 ? 0.0f : 1.0f));
                enabledParam->endChangeGesture();
            }
    };

    voiceLevelSlider.setComponentID ("simple-voice-level");
    voiceLevelSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    voiceLevelSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
    voiceLevelSlider.setRange (-12.0, 12.0, 0.1);
    voiceLevelSlider.setNumDecimalPlacesToDisplay (1);
    voiceLevelSlider.setTextValueSuffix (" dB");
    voiceLevelSlider.setTooltip ("Adjust the output level from 12 dB quieter to 12 dB louder.");
    voiceLevelSlider.setColour (juce::Slider::textBoxTextColourId, kTextSoft);
    voiceLevelSlider.setColour (juce::Slider::textBoxBackgroundColourId, kControl);
    voiceLevelSlider.setColour (juce::Slider::textBoxOutlineColourId, kCardBorder);
    voiceLevelSlider.setWantsKeyboardFocus (true);
    voiceLevelAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        proc.getAPVTS(), pid::outputGain, voiceLevelSlider);
    addAndMakeVisible (voiceLevelSlider);
    refresh();
}

void ChainOverview::refresh()
{
    const auto p = proc.getDisplayedChainParams();
    const auto nextOrder = resolveModuleOrder (p.modulePositions, p.chainOrder);
    bool changed = nextOrder != order;
    order = nextOrder;
    for (int i = 0; i < moduleCount; ++i)
    {
        const auto* value = proc.getAPVTS().getRawParameterValue (moduleEnabledId (i));
        const bool on = value != nullptr && value->load() > .5f;
        if (enabled[(size_t) i] != on) { enabled[(size_t) i] = on; changed = true; }
    }
    auto simpleChoiceFor = [] (bool isEnabled, float amount, float light, float strong)
    {
        if (! isEnabled) return 1;
        if (std::abs (amount - light) <= 0.005f) return 2;
        if (std::abs (amount - strong) <= 0.005f) return 3;
        return 4;
    };
    const auto& apvts = proc.getAPVTS();
    const auto* noiseOn = apvts.getRawParameterValue (pid::nrEnabled);
    const auto* noiseAmount = apvts.getRawParameterValue (pid::nrStrength);
    const auto* clarityOn = apvts.getRawParameterValue (pid::clarityEnabled);
    const auto* clarityAmount = apvts.getRawParameterValue (pid::clarityAmount);
    const int noiseChoice = noiseOn != nullptr && noiseAmount != nullptr
        ? simpleChoiceFor (noiseOn->load() > 0.5f, noiseAmount->load(), 0.50f, 0.80f) : 1;
    const int clarityChoice = clarityOn != nullptr && clarityAmount != nullptr
        ? simpleChoiceFor (clarityOn->load() > 0.5f, clarityAmount->load(), 0.35f, 0.65f) : 1;
    if (noiseCleanupChoice.getSelectedId() != noiseChoice)
        noiseCleanupChoice.setSelectedId (noiseChoice, juce::dontSendNotification);
    if (speechClarityChoice.getSelectedId() != clarityChoice)
        speechClarityChoice.setSelectedId (clarityChoice, juce::dontSendNotification);
    if (changed) { resized(); repaint(); }
}

void ChainOverview::resized()
{
    for (auto& button : buttons) button.setVisible (false);
    noiseCleanupLabel.setBounds (16, 6, 94, 24);
    noiseCleanupChoice.setBounds (112, 6, 86, 24);
    speechClarityLabel.setBounds (210, 6, 76, 24);
    speechClarityChoice.setBounds (288, 6, 84, 24);
    voiceLevelLabel.setBounds (384, 6, 70, 24);
    voiceLevelSlider.setBounds (456, 6, std::max (120, getWidth() - 472), 24);
    for (int row = 0; row < (int) overviewGroups.size(); ++row)
    {
        int x = 170;
        for (const int id : order)
        {
            if (moduleGroup (id) != overviewGroups[(size_t) row]
                || (! enabled[(size_t) id] && id != (int) Module::limiter)) continue;
            auto& button = buttons[(size_t) id];
            const auto label = juce::String (moduleNames[(size_t) id])
                + (enabled[(size_t) id] ? "" : " (off)");
            button.setButtonText (label);
            const int width = label.length() * 8 + 22;
            button.setBounds (x, 37 + row * 22, width, 20);
            button.setVisible (true);
            x += width + 5;
        }
    }
}

void ChainOverview::paint (juce::Graphics& g)
{
    CardComponent::paint (g);
    g.setFont (uiFont (10.5f, true));
    g.setColour (kTextDim);
    for (int row = 0; row < (int) overviewGroups.size(); ++row)
    {
        const int group = overviewGroups[(size_t) row];
        g.drawText (moduleGroupNames[(size_t) group], 16, 37 + row * 22, 148, 20,
                    juce::Justification::centredLeft, false);
        bool any = false;
        for (int id : order) if (moduleGroup (id) == group && enabled[(size_t) id]) any = true;
        if (! any && group != 4)
            g.drawText ("None added", 170, 37 + row * 22, 130, 20, juce::Justification::centredLeft, false);
    }
}

//==============================================================================
MeterCard::MeterCard()
{
    setInputGuidance (false, false);
}

void MeterCard::setInputGuidance (bool noLiveInput, bool standalone)
{
    auto guidance = juce::String ("Input and Output show peak levels in dBFS. Loudness shows integrated LUFS and estimated true peak in dBTP. ")
                  + "At 0 dBTP or higher, lower the output level to leave headroom. Click to reset loudness and peak hold. "
                  + "Peak Reduction sums the compressor, de-esser and limiter. See the gate's reduction in Dynamics.";
    if (noLiveInput)
    {
        guidance += standalone
            ? " No live input has reached the app for about 2 seconds. Check the selected microphone and mute state, then use Mic check."
            : " No live input has reached the processor for about 2 seconds. Check the host's input selection and track routing.";
    }
    if (getTooltip() != guidance)
        setTooltip (guidance);
}

void MeterCard::setState (float inDbIn, float outDbIn, float grDbIn, float lufsIn, float tpIn)
{
    const float inC = juce::jlimit (-120.0f, 12.0f, inDbIn);
    const float outC = juce::jlimit (-120.0f, 12.0f, outDbIn);
    const float grC = juce::jmax (0.0f, grDbIn);
    if (std::abs (inC - inDb) < 0.05f && std::abs (outC - outDb) < 0.05f && std::abs (grC - grDb) < 0.05f
        && std::abs (lufsIn - lufs) < .05f && std::abs (tpIn - truePeak) < .05f)
        return;
    inDb = inC; outDb = outC; grDb = grC; lufs = lufsIn; truePeak = tpIn;
    repaint();
}

void MeterCard::paint (juce::Graphics& g)
{
    CardComponent::paint (g);
    const int colW = (getWidth() - 20) / 4;
    struct M { const char* label; float value; bool isGr; };
    const M ms[3] = { { "INPUT", inDb, false }, { "OUTPUT", outDb, false }, { "PEAK REDUCTION", grDb, true } };

    for (int i = 0; i < 4; ++i)
    {
        const auto tile = juce::Rectangle<int> (10 + i * colW, 7, colW, getHeight() - 14).reduced (3, 0);
        const int x = tile.getX() + 10;
        const float barW = (float) (tile.getWidth() - 20);
        g.setColour (kInset);
        g.fillRoundedRectangle (tile.toFloat(), 13.0f);

        if (i == 3)
        {
            g.setFont (capsFont (9.5f)); g.setColour (kTextDim);
            g.drawText ("LOUDNESS", x, 12, (int) barW, 14, juce::Justification::centredLeft, false);
            g.setFont (numFont (10.5f, false)); g.setColour (kTextSoft);
            const auto unavailable = juce::String::charToString (0x2014);
            const auto text = (lufs <= -90 ? unavailable : juce::String (lufs, 1))
                + " LUFS / " + (truePeak <= -90 ? unavailable : juce::String (truePeak, 1)) + " dBTP";
            g.drawFittedText (text, x, 29, (int) barW, 17, juce::Justification::centredLeft, 1);
            continue;
        }
        g.setFont (capsFont (9.5f));
        g.setColour (kTextDim);
        g.drawText (ms[i].label, x, 14, (int) (barW * 0.7f), 14, juce::Justification::centredLeft, false);

        const juce::String val = ms[i].isGr
            ? (juce::String (juce::jmax (0.0f, grDb), 1) + " dB")
            : formatMeterDb (ms[i].value);
        g.setFont (numFont (10.5f, false));
        g.setColour (kTextSoft);
        g.drawText (val, x, 14, (int) barW, 14, juce::Justification::centredRight, false);

        const auto bar = juce::Rectangle<float> ((float) x, 35.0f, barW, 6.0f);
        g.setColour (kTrack);
        g.fillRoundedRectangle (bar, 3.0f);

        const float frac = ms[i].isGr
            ? juce::jlimit (0.0f, 1.0f, grDb / 12.0f)
            : juce::jlimit (0.0f, 1.0f, (ms[i].value + 60.0f) / 60.0f);
        if (frac > 0.005f)
        {
            const auto energy = ms[i].isGr ? kAmber : kAccent;
            g.setGradientFill (juce::ColourGradient::horizontal (energy, bar.getX(),
                                                                kAccentLight, bar.getRight()));
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (4.0f, barW * frac)), 3.0f);
        }
    }
}

//==============================================================================
ChainCard::ChainCard (TurdPolishAudioProcessor& p, bool effects)
    : proc (p), effectsOnly (effects)
{
    refreshEnabledStates();
    setTooltip (effectsOnly ? "Select an effect to edit it. Use the remove button or the arrows to reorder."
                            : "Select a processor to edit it. Use the arrows to move it within its group.");
}

void ChainCard::setSelected (int index)
{
    if (selected != index) { selected = index; repaint(); }
}

void ChainCard::refreshEnabledStates()
{
    bool changed = false;
    const auto p = proc.getDisplayedChainParams();
    const auto order = resolveModuleOrder (p.modulePositions, p.chainOrder);
    if (order != orderCache) { orderCache = order; changed = true; }
    for (int i = 0; i < moduleCount; ++i)
    {
        const auto* value = proc.getAPVTS().getRawParameterValue (moduleEnabledId (i));
        const bool on = value != nullptr && value->load() > .5f;
        if (enabledCache[(size_t) i] != on) { enabledCache[(size_t) i] = on; changed = true; }
    }
    if (changed) repaint();
}

int ChainCard::rowHeight() const
{
    int count = effectsOnly ? 0 : 1;
    for (int i = 0; i < moduleCount; ++i)
        if ((moduleGroup (i) == 3) == effectsOnly && (enabledCache[(size_t) i] || i == (int) Module::limiter)) ++count;
    int headings = 0;
    if (! effectsOnly)
        for (int group = 0; group < 5; ++group) if (groupVisible (group)) ++headings;
    return juce::jlimit (22, 32, (getHeight() - 42 - headings * 27 - 8) / std::max (1, count));
}

bool ChainCard::groupVisible (int group) const
{
    if ((group == 3) != effectsOnly) return false;
    for (int id = 0; id < moduleCount; ++id)
        if (moduleGroup (id) == group && (enabledCache[(size_t) id] || id == (int) Module::limiter)) return true;
    return false;
}

juce::Rectangle<int> ChainCard::rowBounds (int module) const
{
    int y = 40;
    const int h = rowHeight();
    for (int group = 0; group < 5; ++group)
    {
        if (! groupVisible (group)) continue;
        if (! effectsOnly) y += 27;
        for (int id : orderCache)
        {
            if (moduleGroup (id) != group || (! enabledCache[(size_t) id] && id != (int) Module::limiter)) continue;
            if (id == module) return { 9, y, getWidth() - 18, h - 2 };
            y += h;
        }
    }
    if (! effectsOnly && module == moduleCount) return { 9, y + 5, getWidth() - 18, h - 2 };
    return {};
}

void ChainCard::setParameter (const char* id, float value)
{
    if (auto* p = proc.getAPVTS().getParameter (id))
    {
        const float normalized = p->convertTo0to1 (value);
        if (std::abs (p->getValue() - normalized) < .00001f) return;
        p->beginChangeGesture(); p->setValueNotifyingHost (normalized); p->endChangeGesture();
    }
}

void ChainCard::removeEffect (int module)
{
    if (! effectsOnly || module < 0 || module >= moduleCount || moduleGroup (module) != 3) return;
    setParameter (moduleEnabledId (module), 0);
    if (selected == module) selected = -1;
    refreshEnabledStates();
    repaint();
}

void ChainCard::moveModule (int module, int direction)
{
    if (module < 0 || module >= moduleCount || module == (int) Module::limiter) return;
    auto next = orderCache;
    int at = 0;
    while (at < moduleCount && next[(size_t) at] != module) ++at;
    for (int j = at + direction; j >= 0 && j < moduleCount; j += direction)
    {
        const int other = next[(size_t) j];
        if (moduleGroup (other) != moduleGroup (module)) break;
        if (! enabledCache[(size_t) other]) continue;
        std::swap (next[(size_t) at], next[(size_t) j]);
        setParameter (pid::chainOrder, 0);
        for (int pos = 0; pos < moduleCount; ++pos)
            setParameter (modulePositionIds[(size_t) next[(size_t) pos]], (float) pos);
        refreshEnabledStates();
        return;
    }
}

void ChainCard::showAddMenu()
{
    juce::PopupMenu menu;
    for (int group = 0; group < 4; ++group)
    {
        if ((group == 3) != effectsOnly) continue;
        bool heading = false;
        for (int id = 0; id < moduleCount; ++id)
        {
            if (moduleGroup (id) != group || enabledCache[(size_t) id]) continue;
            if (! heading) { menu.addSectionHeader (moduleGroupNames[(size_t) group]); heading = true; }
            menu.addItem (id + 1, moduleNames[(size_t) id]);
        }
    }
    if (menu.getNumItems() == 0) return;
    juce::Component::SafePointer<ChainCard> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int result)
    {
        if (safe == nullptr || result <= 0 || result > moduleCount) return;
        const int id = result - 1;
        if (id == (int) Module::voiceFx && safe->proc.getAPVTS().getRawParameterValue (pid::fxMode)->load() < .5f)
            safe->setParameter (pid::fxMode, 1);
        safe->setParameter (moduleEnabledId (id), 1);
        safe->refreshEnabledStates();
        if (safe->onSelect) safe->onSelect (id);
    });
}

void ChainCard::mouseDown (const juce::MouseEvent& e)
{
    if (e.y < 38 && e.x >= getWidth() - 40) { showAddMenu(); return; }
    for (int id = 0; id <= moduleCount; ++id)
    {
        const auto r = rowBounds (id);
        if (r.isEmpty() || ! r.contains (e.getPosition())) continue;
        if (effectsOnly && e.x >= r.getRight() - 24)
        {
            removeEffect (id);
            return;
        }
        const int right = r.getRight() - (effectsOnly ? 24 : 0);
        if (id < moduleCount && id != (int) Module::limiter && e.x >= right - 42)
        {
            moveModule (id, e.x < right - 21 ? -1 : 1);
            return;
        }
        setSelected (id);
        if (onSelect) onSelect (id);
        return;
    }
}

void ChainCard::paint (juce::Graphics& g)
{
    CardComponent::paint (g);
    g.setFont (capsFont (10.0f)); g.setColour (kTextDim);
    g.drawText (effectsOnly ? "EFFECTS" : "PROCESSING CHAIN", 15, 11, getWidth() - 58, 20,
                juce::Justification::centredLeft, false);
    const auto add = juce::Rectangle<int> (getWidth() - 37, 8, 27, 24);
    g.setColour (kInset); g.fillRoundedRectangle (add.toFloat(), 6);
    g.setColour (kAccent); g.setFont (uiFont (17, true));
    g.drawText ("+", add, juce::Justification::centred, false);
    int y = 40;
    for (int group = 0; group < 5; ++group)
    {
        if (! groupVisible (group)) continue;
        if (! effectsOnly)
        {
            g.setColour (kCardBorder);
            g.fillRect (15, y + 1, getWidth() - 30, 1);
            g.setColour (kTextSoft); g.setFont (uiFont (11.5f, true));
            g.drawText (moduleGroupNames[(size_t) group], 16, y + 4, getWidth() - 32, 20,
                        juce::Justification::centredLeft, false);
            y += 27;
        }
        for (int id : orderCache)
        {
            if (moduleGroup (id) != group || (! enabledCache[(size_t) id] && id != (int) Module::limiter)) continue;
            const auto r = rowBounds (id);
            if (selected == id) { g.setColour (kAccentFill); g.fillRoundedRectangle (r.toFloat(), 7); }
            g.setColour (selected == id ? kText : kTextSoft); g.setFont (uiFont (12.5f, selected == id));
            g.drawText (moduleNames[(size_t) id], r.getX() + 8, r.getY(), r.getWidth() - 50, r.getHeight(),
                        juce::Justification::centredLeft, false);
            if (id != (int) Module::limiter)
            {
                g.setColour (kTextDim); g.setFont (uiFont (13, true));
                const int right = r.getRight() - (effectsOnly ? 24 : 0);
                g.drawText (juce::String::charToString (0x2191), right - 42, r.getY(), 20, r.getHeight(), juce::Justification::centred, false);
                g.drawText (juce::String::charToString (0x2193), right - 21, r.getY(), 20, r.getHeight(), juce::Justification::centred, false);
                if (effectsOnly)
                {
                    g.setColour (kTextSoft);
                    g.drawText (juce::String::charToString (0x00d7), r.getRight() - 23, r.getY(), 22, r.getHeight(),
                                juce::Justification::centred, false);
                }
            }
            y += rowHeight();
        }
    }
    if (effectsOnly && ! groupVisible (3))
    {
        g.setColour (kTextMuted); g.setFont (uiFont (11.5f));
        g.drawText ("Use + to add an effect", 16, 40, getWidth() - 32, 25, juce::Justification::centredLeft, false);
    }
    if (! effectsOnly)
    {
        const auto r = rowBounds (moduleCount);
        if (selected == moduleCount) { g.setColour (kAccentFill); g.fillRoundedRectangle (r.toFloat(), 7); }
        g.setColour (kTextSoft); g.setFont (uiFont (12.5f, selected == moduleCount));
        g.drawText ("Global", r.getX() + 8, r.getY(), r.getWidth() - 16, r.getHeight(), juce::Justification::centredLeft, false);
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

VisualEq::VisualEq (TurdPolishAudioProcessor& p) : proc (p)
{
    auto setup = [this] (juce::Slider& slider, juce::Label& label, const juce::String& name)
    {
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setWantsKeyboardFocus (true);
        slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 24);
        slider.setColour (juce::Slider::trackColourId, kAccent);
        slider.setColour (juce::Slider::thumbColourId, kAccent);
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
    std::array<turdpolish::Biquad, 7> filters;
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
    g.setColour (enabled ? kAccent : kTextMuted);
    g.strokePath (curve, juce::PathStrokeType (2.2f));
    for (int i = 0; i < 7; ++i)
    {
        float x = xForHz (value (eqNodeFrequency (i)));
        float y = yForDb (i == 0 ? -3.0f : value (eqNodeGain (i)));
        const bool active = i < 5 || value (pid::extraEqEnabled[i-5]) > .5f;
        g.setColour (! active ? kTextMuted : i == selected ? kAmber : kAccent);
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

CompressorCurve::CompressorCurve (TurdPolishAudioProcessor& processor) : proc (processor)
{
    setTitle ("Compressor input and output preview");
    setInterceptsMouseClicks (false, false);
    refresh();
    startTimerHz (20);
}

void CompressorCurve::timerCallback()
{
    if (isShowing())
        refresh();
}

float CompressorCurve::reductionAt (float input) const
{
    return params.compEnabled
        ? Compressor::targetReductionDb (input - params.compThresholdDb, 1.0f - 1.0f / params.compRatio,
                                          params.compKneeDb, params.compMaxReductionDb)
        : 0.0f;
}

void CompressorCurve::refresh()
{
    const auto next = proc.getDisplayedChainParams();
    if (hasParams && next.compEnabled == params.compEnabled
        && next.compThresholdDb == params.compThresholdDb && next.compRatio == params.compRatio
        && next.compKneeDb == params.compKneeDb && next.compMaxReductionDb == params.compMaxReductionDb
        && next.compMakeupDb == params.compMakeupDb)
        return;

    params = next;
    hasParams = true;
    const auto describeLevel = [this] (float input)
    {
        return juce::String (input, 1) + " dBFS in, "
             + juce::String (input - reductionAt (input) + makeupGain(), 1) + " dBFS out.";
    };
    setDescription (params.compEnabled ? "Steady levels with " + juce::String (makeupGain(), 1)
                       + " dB of makeup gain. Quiet example: " + describeLevel (params.compThresholdDb - 8.0f)
                       + " Loud example: " + describeLevel (params.compThresholdDb + 8.0f)
                                     : "The compressor is off, so the input level stays the same.");
    repaint();
}

void CompressorCurve::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    const auto viewing = bounds.toFloat();
    g.setColour (kInset);
    g.fillRoundedRectangle (viewing.reduced (0.5f), 12.0f);
    g.setColour (kInsetBorder);
    g.drawRoundedRectangle (viewing.reduced (0.5f), 12.0f, 1.0f);

    auto content = bounds.reduced (14, 10);
    auto title = content.removeFromTop (22);
    g.setColour (kText);
    g.setFont (uiFont (13.5f, true));
    g.drawText ("What the compressor does", title, juce::Justification::centredLeft);
    g.setColour (kAccentLight);
    g.drawText (juce::String (params.compRatio, 1) + ":1", title, juce::Justification::centredRight);

    const juce::Colour outputColour (0xff62d9c2);
    constexpr float dashes[] { 4.0f, 4.0f };
    const float makeupDb = makeupGain();
    const bool showMakeup = makeupDb > 0.0f;
    auto legend = content.removeFromTop (19);
    const auto legendItem = [&] (const juce::String& text, int width, juce::Colour colour, bool dashed = false)
    {
        auto item = legend.removeFromLeft (width);
        const auto line = item.removeFromLeft (18);
        const juce::Line<float> key ((float) line.getX(), (float) line.getCentreY(),
                                     (float) line.getRight() - 3.0f, (float) line.getCentreY());
        g.setColour (colour);
        if (dashed) g.drawDashedLine (key, dashes, 2, 1.2f);
        else        g.drawLine (key, 2.0f);
        g.setColour (kTextDim);
        g.setFont (uiFont (11.0f));
        g.drawText (text, item, juce::Justification::centredLeft);
    };
    legendItem ("Original input", 100, kTextMuted, true);
    if (params.compEnabled)
        legendItem (showMakeup ? "Before makeup" : "Compressor output", 125, kAccentLight);
    if (showMakeup)
        legendItem ("Final output", 100, outputColour);

    auto example = content.removeFromRight (190).withTrimmedLeft (12);
    const auto drawExample = [&] (const juce::String& label, float input)
    {
        const float delta = makeupDb - reductionAt (input);
        g.setColour (kTextDim);
        g.setFont (uiFont (11.0f));
        g.drawText (label, example.removeFromTop (16), juce::Justification::centredLeft);
        g.setColour (showMakeup ? outputColour : kText);
        g.setFont (uiFont (15.0f, true));
        g.drawText (juce::String (input, 1) + " to " + juce::String (input + delta, 1) + " dBFS",
                    example.removeFromTop (23), juce::Justification::centredLeft);
        g.setColour (kTextSoft);
        g.setFont (uiFont (11.5f));
        const auto change = std::abs (delta) < 0.05f ? juce::String ("Same level as input")
            : juce::String (std::abs (delta), 1) + (delta > 0.0f ? " dB louder than input" : " dB quieter than input");
        g.drawText (change, example.removeFromTop (16), juce::Justification::centredLeft);
    };
    drawExample ("8 dB below the threshold", params.compThresholdDb - 8.0f);
    example.removeFromTop (6);
    drawExample ("8 dB above the threshold", params.compThresholdDb + 8.0f);
    g.setColour (kTextDim);
    g.setFont (uiFont (11.0f));
    const auto makeupLabel = params.compEnabled ? "Makeup adds " + juce::String (makeupDb, 1) + " dB"
                                                : juce::String ("Compressor is off");
    g.drawText (makeupLabel, example.removeFromTop (20), juce::Justification::centredLeft);
    g.drawText ("Steady levels, compressor only", example.removeFromTop (16), juce::Justification::centredLeft);

    content.removeFromRight (8);
    auto outputCaption = content.removeFromTop (17);
    auto inputCaption = content.removeFromBottom (18);
    content.removeFromBottom (15);
    content.removeFromLeft (26);
    content.removeFromRight (10);
    if (content.isEmpty()) return;

    g.setColour (kTextDim);
    g.drawText ("Output (dBFS)", outputCaption, juce::Justification::centredLeft);
    g.drawText ("Input (dBFS)", inputCaption, juce::Justification::centred);
    const auto plot = content.toFloat();
    const auto point = [plot] (float in, float out)
    {
        return juce::Point<float> { plot.getX() + (in + 72.0f) * plot.getWidth() / 84.0f,
                                    plot.getBottom() - (out + 72.0f) * plot.getHeight() / 108.0f };
    };

    for (const int tick : { -72, -48, -24, 0, 12 })
    {
        const auto p = point ((float) tick, 0.0f);
        const auto label = tick > 0 ? "+" + juce::String (tick) : juce::String (tick);
        g.setColour (kTrack);
        g.drawVerticalLine ((int) p.x, plot.getY(), plot.getBottom());
        g.setColour (kTextDim);
        g.drawText (label, (int) p.x - 12, (int) plot.getBottom() + 1, 24, 14,
                    juce::Justification::centred, false);
    }
    for (const int tick : { -72, -48, -24, 0, 24 })
    {
        const auto p = point (0.0f, (float) tick);
        g.setColour (kTrack);
        g.drawHorizontalLine ((int) p.y, plot.getX(), plot.getRight());
        g.setColour (kTextDim);
        g.drawText (tick > 0 ? "+" + juce::String (tick) : juce::String (tick),
                    (int) plot.getX() - 26, (int) p.y - 7, 22, 14, juce::Justification::centredRight, false);
    }

    g.setColour (kTextMuted);
    g.drawDashedLine ({ point (-72.0f, -72.0f), point (12.0f, 12.0f) }, dashes, 2, 1.3f);

    if (params.compEnabled)
    {
        const float thresholdX = point (params.compThresholdDb, 0.0f).x;
        g.setColour (kAccentLight.withAlpha (0.46f));
        g.drawDashedLine ({ thresholdX, plot.getY(), thresholdX, plot.getBottom() }, dashes, 2, 1.0f);
        g.setColour (kAccentLight);
        g.drawText ("Threshold", juce::roundToInt (thresholdX) - 30, (int) plot.getY(), 60, 14,
                    juce::Justification::centred, false);

        juce::Path response;
        juce::Path finalOutput;
        response.startNewSubPath (point (-72.0f, -72.0f));
        finalOutput.startNewSubPath (point (-72.0f, -72.0f + makeupDb));
        for (int step = 1; step <= 168; ++step)
        {
            const float input = -72.0f + (float) step * 0.5f;
            const float compressed = input - reductionAt (input);
            response.lineTo (point (input, compressed));
            finalOutput.lineTo (point (input, compressed + makeupDb));
        }
        g.setColour (kAccentLight);
        g.strokePath (response, juce::PathStrokeType (2.5f));
        if (showMakeup)
        {
            g.setColour (outputColour);
            g.strokePath (finalOutput, juce::PathStrokeType (2.5f));
        }
        for (const float offset : { -8.0f, 8.0f })
        {
            const float input = params.compThresholdDb + offset;
            const auto output = point (input, input - reductionAt (input) + makeupDb);
            g.drawLine ({ point (input, input), output }, 1.0f);
            g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (output));
        }
    }
}

ModulePanel::ModulePanel (TurdPolishAudioProcessor& proc, const juce::String& groupName,
                          const juce::String& desc)
    : group (groupName), description (desc)
{
    if (const char* id = enableParamForGroup (groupName))
    {
        enableParamId = id;
        hasEnable = true;
        enableButton.setButtonText ("Enabled");
        enableButton.setWantsKeyboardFocus (true);
        addAndMakeVisible (enableButton);
        enableAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            proc.getAPVTS(), enableParamId, enableButton);
        if (group == "Voice FX")
            enableButton.onClick = [&proc, this]
            {
                if (enableButton.getToggleState() && proc.getAPVTS().getRawParameterValue (pid::fxMode)->load() < .5f)
                    if (auto* mode = proc.getAPVTS().getParameter (pid::fxMode))
                        mode->setValueNotifyingHost (mode->convertTo0to1 (1));
            };
    }

    if (group == "EQ")
    {
        visualEq = std::make_unique<VisualEq> (proc);
        addAndMakeVisible (*visualEq);
        return;
    }
    if (group == "Compressor")
    {
        compressorCurve = std::make_unique<CompressorCurve> (proc);
        addAndMakeVisible (*compressorCurve);
    }
    auto& apvts = proc.getAPVTS();
    for (const auto& pi : getParamTable())
    {
        if (group != pi.group) continue;
        if (std::strcmp (pi.id, pid::chainOrder) == 0) continue; // Legacy host automation remains supported.
        auto c = std::make_unique<Control>();

        c->label.setText (pi.name, juce::dontSendNotification);
        c->label.setFont (uiFont (11.5f, false));
        c->label.setColour (juce::Label::textColourId, kTextSoft);
        c->label.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (c->label);

        const auto choices = choiceLabels (pi.id);
        if (! choices.isEmpty())
        {
            if (juce::String (pi.id) == pid::fxMode)
            {
                auto fxChoice = std::make_unique<FxChoiceBox>();
                fxChoice->onChoice = [&proc] (int id)
                {
                    if (auto* enabled = proc.getAPVTS().getParameter (pid::fxEnabled))
                    {
                        enabled->beginChangeGesture();
                        enabled->setValueNotifyingHost (id > 1 ? 1.0f : 0.0f);
                        enabled->endChangeGesture();
                    }
                };
                c->choice = std::move (fxChoice);
            }
            else c->choice = std::make_unique<juce::ComboBox>();
            c->choice->setWantsKeyboardFocus (true);
            c->choice->addItemList (choices, 1);
            addAndMakeVisible (*c->choice);
            c->choiceAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, pi.id, *c->choice);
            controls.push_back (std::move (c));
            continue;
        }
        auto& s = c->slider;
        s.setSliderStyle (group == "Reverb" ? juce::Slider::LinearHorizontal
                                           : juce::Slider::RotaryHorizontalVerticalDrag);
        s.setColour (juce::Slider::trackColourId, kAccent);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 88, 28);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.22f,
                               juce::MathConstants<float>::pi * 2.78f, true);
        s.setColour (juce::Slider::rotarySliderFillColourId, kAccent);
        s.setColour (juce::Slider::rotarySliderOutlineColourId, kTrack);
        s.setColour (juce::Slider::thumbColourId, kText);
        s.setColour (juce::Slider::textBoxTextColourId, kText);
        s.setColour (juce::Slider::textBoxBackgroundColourId, kInset);
        s.setColour (juce::Slider::textBoxOutlineColourId, kInsetBorder);
        s.setColour (juce::Label::textColourId, kText);
        s.setDoubleClickReturnValue (true, pi.def);
        s.setWantsKeyboardFocus (true);
        if (group == "Compressor" && juce::String (pi.id) == pid::compRelease)
            s.setTooltip ("How quickly the compressor gives level back. Recovery slows automatically while the gate closes to reduce hiss between phrases.");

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

    auto area = getLocalBounds().withTrimmedTop (124).withTrimmedBottom (28).reduced (10, 0);
    if (compressorCurve)
    {
        compressorCurve->setBounds (area.removeFromTop (CompressorCurve::height).reduced (8, 0));
        area.removeFromTop (12);
    }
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
        if (c.choice)
        {
            c.choice->setBounds (juce::Rectangle<float> (x + 6.0f, top + labelH + 10, cellW - 12, 32).toNearestInt());
            continue;
        }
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

CalibrationModal::CalibrationModal (TurdPolishAudioProcessor& p)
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

    setupBtn (readyButton, "Ready", kAccent, kDark, juce::Colour (0),
              [this] { if (onReady) onReady(); });
    readyButton.fontSize = 20.0f;
    setupBtn (skipButton, "Skip", kControl, kTextSoft, kCardBorder,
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
    closeButton.setTitle ("Close calibration");
    closeButton.glyph = ConsoleButton::Glyph::close;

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
    stopButton.setButtonText (take == CalibrationTake::speech ? "Done" : "Stop & Use");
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
        g.setColour (kAccent.withAlpha (0.08f + 0.08f * pulse));
        g.fillEllipse (cx - 54.0f - pulse * 8.0f, cy - 54.0f - pulse * 8.0f,
                       108.0f + pulse * 16.0f, 108.0f + pulse * 16.0f);
        g.setColour (kAccentFill);
        g.fillEllipse (cx - 42.0f, cy - 42.0f, 84.0f, 84.0f);
        g.setColour (kAccentDeep);
        g.drawEllipse (cx - 42.0f, cy - 42.0f, 84.0f, 84.0f, 2.0f);

        // Animated equalizer bars inside the circle.
        static const float phases[] = { 0.0f, 1.1f, 2.3f, 3.4f, 4.5f };
        g.setColour (kAccent);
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
        g.setColour (kAccent);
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
            g.setColour (active ? (take == CalibrationTake::speech ? kAmber : kAccent)
                                : (done ? kAccentDeep : kTrack));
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
        g.setColour (important ? kAmber : kAccent);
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
        g.setColour (kAccent);
        g.fillRoundedRectangle (box.getX(), box.getY() + 12.0f, 4.0f, box.getHeight() - 24.0f, 2.0f);

        g.setFont (makeFont ("Segoe UI", 16.0f, true, 0.04f));
        g.setColour (kAccent);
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
                ? "Sit as you normally would and read the script at your own pace. Click Done when you finish. The recording stops automatically after " + juce::String (targetSecs) + " seconds."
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
        g.setColour (kAccent);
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
        const auto timerText = take == CalibrationTake::speech ? juce::String (elapsed, 1) + " s"
            : juce::String (elapsed, 1) + " / " + juce::String (targetSecs) + " s";
        g.drawText (timerText,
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

        g.setColour (kInsetBorder);
        g.drawHorizontalLine ((int) centreY, inner.getX(), inner.getRight());
        g.setColour (kAccent);
        for (int b = 0; b < buckets && (size_t) (b * 2 + 1) < live.size(); ++b)
        {
            const float bx = inner.getX() + ((float) b + 0.5f) * inner.getWidth() / (float) buckets;
            const float mn = live[(size_t) (b * 2)];
            const float mx = live[(size_t) (b * 2 + 1)];
            if (mx > mn + 1.0e-5f)
                g.drawLine (bx, centreY - mx * ampH, bx, centreY - mn * ampH, 2.2f);
        }

        // Progress bar at bottom of waveform.
        if (take == CalibrationTake::speech)
            return;
        const auto bar = juce::Rectangle<float> (wf.getX() + 12.0f, wf.getBottom() - 12.0f,
                                                 wf.getWidth() - 24.0f, 6.0f);
        g.setColour (kTrack);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (kAccent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, progress)), 3.0f);
    }
}

//==============================================================================
TurdPolishAudioProcessorEditor::TurdPolishAudioProcessorEditor (TurdPolishAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processor (p),
      tooltips (this, 450),
      analyzer (p),
      sessionBar (p),
      chain (p),
      effectsChain (p, true),
      chainOverview (p),
      calModal (p)
{
    updateCheckTarget->editor = this;
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        muteMicButton.setComponentID ("microphone-live-state");
        muteMicButton.setWantsKeyboardFocus (true);
        muteMicButton.fill = kInset;
        muteMicButton.border = kCardBorder;
        muteMicButton.onFill = kAmberBg;
        muteMicButton.onTextColour = kAmber;
        muteMicButton.fontSize = 11.5f;
        muteMicButton.glyph = ConsoleButton::Glyph::speaker;
        auto& param = *p.getAPVTS().getParameter (pid::monitorEnabled);
        muteMicAttachment = std::make_unique<juce::ParameterAttachment> (param, [this] (float)
        {
            updateMicStatus();
        }, nullptr);
        muteMicButton.onClick = [this]
        {
            updateMicStatus();
            if (micStatus.action.isNotEmpty() || micStatus.inputMuted)
                processor.recoverStandaloneMic (muteMicButton);
            else
                muteMicAttachment->setValueAsCompleteGesture (muteMicButton.getToggleState() ? 1.0f : 0.0f);
            updateMicStatus();
        };
        consolePage.addAndMakeVisible (muteMicButton);
        micStatusLabel.setComponentID ("microphone-route-status");
        micStatusLabel.setFont (uiFont (12.0f));
        micStatusLabel.setColour (juce::Label::textColourId, kTextSoft);
        micStatusLabel.setInterceptsMouseClicks (true, false);
        consolePage.addAndMakeVisible (micStatusLabel);

        micCheckButton.setComponentID ("microphone-connection-check");
        micCheckButton.setButtonText ("Mic check");
        micCheckButton.fill = kInset;
        micCheckButton.border = kCardBorder;
        micCheckButton.textColour = kTextSoft;
        micCheckButton.radius = 8.0f;
        micCheckButton.fontSize = 11.5f;
        micCheckButton.setWantsKeyboardFocus (true);
        micCheckButton.setTooltip ("Check that TurdPolish receives your microphone and that other apps can use its virtual microphone.");
        micCheckButton.onClick = [this] { processor.showSignalCheck (micCheckButton); };
        consolePage.addChildComponent (micCheckButton);
        muteMicAttachment->sendInitialUpdate();
    }

    helpButton.setButtonText ("Help");
    helpButton.fill = kCard;
    helpButton.border = kCardBorder;
    helpButton.textColour = kText;
    helpButton.radius = 9.0f;
    helpButton.fontSize = 13.0f;
    helpButton.setTooltip ("Open the user guide on GitHub");
    const auto openGuide = []
    {
        const juce::URL guide ("https://github.com/alexander-shch/TurdPolish/blob/main/docs/USER_GUIDE.md");
        if (! guide.launchInDefaultBrowser())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                "TurdPolish Help", "Could not open the browser. Visit " + guide.toString (false));
    };
    helpButton.onClick = [this, openGuide]
    {
        if (processor.wrapperType != juce::AudioProcessor::wrapperType_Standalone)
        {
            openGuide();
            return;
        }

        juce::PopupMenu menu;
        menu.addItem (1, "User guide");
        if (processor.supportsSuperstar()) menu.addItem (2, "Signal Check");
        menu.addItem (3, "Check for updates", ! updateCheckRunning);
        juce::Component::SafePointer<TurdPolishAudioProcessorEditor> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&helpButton),
            [safe, openGuide] (int choice)
            {
                if (safe == nullptr) return;
                if (choice == 1) openGuide();
                if (choice == 2) safe->processor.showSignalCheck (safe->helpButton);
                if (choice == 3) safe->checkForUpdates();
            });
    };
    if (p.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        helpButton.setTooltip ("Open the user guide or check for updates.");
    consolePage.addAndMakeVisible (helpButton);

    presetButton.setButtonText ("Presets");
    presetButton.border = kCardBorder;
    presetButton.fontSize = 13.0f;
    presetButton.setTooltip ("Save or load the complete TurdPolish settings");
    presetButton.onClick = [this]
    {
        juce::PopupMenu menu;
        commitHistory();
        menu.addItem (1, "Save current preset...");
        menu.addItem (2, "Load preset...");
        juce::PopupMenu factory;
        const auto& presets = factoryPresets();
        for (int i = 0; i < (int) presets.size(); ++i) factory.addItem (10 + i, presets[(size_t) i].name);
        menu.addSubMenu ("Factory presets", factory);
        menu.addSeparator();
        menu.addItem (3, "Undo parameter changes", historyIndex > 0);
        menu.addItem (4, "Redo parameter changes", historyIndex + 1 < historyStates.size());
        auto safe = juce::Component::SafePointer<TurdPolishAudioProcessorEditor> (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetButton),
            [safe] (int choice)
            {
                if (safe == nullptr || choice == 0) return;
                if (choice == 1 || choice == 2) safe->choosePreset (choice == 1);
                else if (choice == 3 || choice == 4) safe->moveHistory (choice == 3 ? -1 : 1);
                else if (choice >= 10 && safe->processor.applyFactoryPreset (choice - 10)) safe->commitHistory();
            });
    };
    consolePage.addAndMakeVisible (presetButton);

    resetButton.setButtonText ("Reset...");
    resetButton.setComponentID ("reset-sound-settings");
    resetButton.fill = kControl;
    resetButton.border = kCardBorder;
    resetButton.textColour = kText;
    resetButton.radius = 9.0f;
    resetButton.fontSize = 13.0f;
    resetButton.setTooltip ("Reset sound settings. Clears Reference Match and recorded calibration takes. Keeps the learned noise profile and mic mute. This also clears Undo history.");
    resetButton.onClick = [this] { confirmReset(); };
    consolePage.addAndMakeVisible (resetButton);

    calibrateButton.radius = 9.0f;
    calibrateButton.fontSize = 13.5f;
    calibrateButton.bold = true;
    calibrateButton.setComponentID ("primary-mic-setup");
    calibrateButton.setTooltip ("Follow a guided mic setup with room noise and normal speech. The louder sample is optional.");
    setCalibrateIdle();
    calibrateButton.onClick = [this] { startStopCalibration(); };
    consolePage.addAndMakeVisible (calibrateButton);

    recalibrateButton.setButtonText ("Recalibrate");
    recalibrateButton.fill = kControl;
    recalibrateButton.onFill = kControl;
    recalibrateButton.border = kCardBorder;
    recalibrateButton.textColour = kText;
    recalibrateButton.onTextColour = kText;
    recalibrateButton.radius = 9.0f;
    recalibrateButton.fontSize = 12.0f;
    recalibrateButton.setTooltip ("Re-run calibration from the takes you already captured, without recording again. "
                                  "Re-applies Reference Match when a reference sample is loaded.");
    recalibrateButton.onClick = [this] { beginGuidedAnalysis (true); };
    recalibrateButton.setEnabled (false);
    consolePage.addAndMakeVisible (recalibrateButton);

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
        if (processor.hasReferenceSource())
        {
            chooseReference();
            return;
        }
        juce::PopupMenu menu;
        menu.addItem (1, "Record 8 seconds of my voice");
        menu.addItem (2, "Load my saved raw WAV...");
        auto safe = juce::Component::SafePointer<TurdPolishAudioProcessorEditor> (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&referenceButton),
            [safe] (int choice)
            {
                if (safe == nullptr) return;
                if (choice == 1) safe->captureReferenceSource();
                if (choice == 2) safe->chooseSessionWav (true);
            });
    };
    consolePage.addAndMakeVisible (referenceButton);
    // Keep an enabled tooltip target over the disabled button.
    referenceUnavailable.setInterceptsMouseClicks (true, false);
    referenceUnavailable.setAccessible (false);
    consolePage.addChildComponent (referenceUnavailable);

    consolePage.addAndMakeVisible (analyzer);
    consolePage.addAndMakeVisible (meters);
    consolePage.addAndMakeVisible (sessionBar);
    consolePage.addAndMakeVisible (analysisHeader);
    processingHeader.setComponentID ("sound-controls-disclosure");
    consolePage.addAndMakeVisible (processingHeader);
    processingHeader.setToggleState (false, juce::dontSendNotification);
    chainOverview.setComponentID ("simple-chain-overview");
    consolePage.addAndMakeVisible (chainOverview);
    chainOverview.onSelect = [this] (int index)
    {
        selectModule (index);
        revealPanel (processingHeader, 170);
    };
    soundModeButton.setComponentID ("sound-mode-toggle");
    soundModeButton.setClickingTogglesState (false);
    soundModeButton.fill = kControl;
    soundModeButton.border = kCardBorder;
    soundModeButton.textColour = kTextSoft;
    soundModeButton.radius = 9.0f;
    soundModeButton.fontSize = 12.0f;
    soundModeButton.setWantsKeyboardFocus (true);
    soundModeButton.onClick = [this]
    {
        const bool showAdvanced = ! processingHeader.getToggleState();
        processingHeader.setToggleState (showAdvanced, juce::dontSendNotification);
        updatePanelVisibility();
        resized();
        if (showAdvanced) revealPanel (processingHeader, 170);
    };
    consolePage.addAndMakeVisible (soundModeButton);
    analysisHeader.onClick = [this]
    {
        setAnalysisExpanded (analysisHeader.getToggleState());
        if (analysisHeader.getToggleState()) revealPanel (analysisHeader, 160);
    };
    processingHeader.onClick = [this]
    {
        updatePanelVisibility();
        resized();
        if (processingHeader.getToggleState()) revealPanel (processingHeader, 170);
    };
    sessionBar.onLoadWav = [this] { chooseSessionWav (false); };
    sessionBar.onQuickTest = [this] { startQuickVoiceTest(); };
    consoleViewport.setScrollBarsShown (true, false);
    consoleViewport.setScrollBarThickness (12);
    consoleViewport.setSingleStepSizes (0, 36);
    consoleViewport.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::never);
    consoleViewport.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, kAccent);
    consoleViewport.getVerticalScrollBar().setColour (juce::ScrollBar::trackColourId, kTrack);
    consoleViewport.setViewedComponent (&consolePage, false);
    addAndMakeVisible (consoleViewport);
    meters.onReset = [this] { processor.resetLoudness(); };
    consolePage.addAndMakeVisible (chain);
    chain.onSelect = [this] (int index) { selectModule (index); };
    consolePage.addChildComponent (effectsChain);
    effectsChain.onSelect = [this] (int index)
    {
        if (! showingSuperstar) { selectModule (index); return; }
        if (index < 0 || index >= moduleCount) return;
        const auto* name = moduleNames[(size_t) index];
        auto panel = std::make_unique<ModulePanel> (processor, name, descriptionForGroup (name));
        panel->setSize (500, panel->getMinimumHeight());
        juce::CallOutBox::launchAsynchronously (std::move (panel), effectsChain.getScreenBounds(), nullptr);
    };
    consolePage.addAndMakeVisible (footer);

    for (auto* g : chainGroups)
    {
        auto panel = std::make_unique<ModulePanel> (processor, g, descriptionForGroup (g));
        consolePage.addChildComponent (*panel);
        modules.push_back (std::move (panel));
    }
    chain.setSelected (selectedModule);
    effectsChain.setSelected (selectedModule);
    updatePanelVisibility();

    if (p.supportsSuperstar())
    {
        shortcutsButton.setComponentID ("keyboard-shortcuts");
        shortcutsButton.setButtonText ("Keyboard shortcuts");
        shortcutsButton.setTooltip ("View or change the Windows shortcuts for mute, showing TurdPolish and Superstar.");
        shortcutsButton.setWantsKeyboardFocus (true);
        shortcutsButton.fill = kInset;
        shortcutsButton.border = kCardBorder;
        shortcutsButton.fontSize = 11.5f;
        shortcutsButton.onClick = [this] { processor.showShortcutMenu (shortcutsButton); };
        consolePage.addAndMakeVisible (shortcutsButton);

        superstarButton.setButtonText ("I'm a Superstar");
        superstarButton.setClickingTogglesState (true);
        superstarButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
        superstarButton.onClick = [this]
        {
            processor.setSuperstarEnabled (superstarButton.getToggleState());
            updateSuperstarView();
        };
        superstarButton.setEnabled (false);
        consolePage.addAndMakeVisible (superstarButton);

        superstarMix.setTitle ("Superstar Dry/Wet");
        superstarMix.setSliderStyle (juce::Slider::LinearHorizontal);
        superstarMix.setRange (0.0, 100.0, 1.0);
        superstarMix.setTextBoxStyle (juce::Slider::TextBoxRight, false, 72, 32);
        superstarMix.setWantsKeyboardFocus (true);
        superstarMix.setTextValueSuffix ("%");
        superstarMix.setColour (juce::Slider::trackColourId, superstarAccent);
        superstarMix.setColour (juce::Slider::backgroundColourId, superstarBorder);
        superstarMix.setColour (juce::Slider::thumbColourId, superstarText);
        superstarMix.setColour (juce::Slider::textBoxTextColourId, superstarText);
        superstarMix.setColour (juce::Slider::textBoxBackgroundColourId, superstarBackground);
        superstarMix.setColour (juce::Slider::textBoxOutlineColourId, superstarBorder);
        superstarMix.setTooltip ("Blend your microphone with the Superstar sound.");
        superstarMix.setValue (100.0 * p.getSuperstarMix(), juce::dontSendNotification);
        superstarMix.onValueChange = [this] { processor.setSuperstarMix ((float) superstarMix.getValue() * 0.01f); };
        addChildComponent (superstarMix);
        updateSuperstarView();
    }

    calModal.onReady  = [this] { startStepCountdown(); };
    calModal.onSkip   = [this] { skipCurrentStep(); };
    calModal.onStop   = [this] { startStopCalibration(); };
    calModal.onCancel = [this] { cancelGuidedCalibration(); };
    addChildComponent (calModal);
    calModal.setAlwaysOnTop (true);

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
    if (beforeState) setAnalysisExpanded (true);
    paramSignature = computeParameterSignature (processor);

    setLookAndFeel (&lnf);
    setResizable (true, true);
    setResizeLimits (800, 640, 1400, 1300);
    setSize (880, 720);
    timerCallback();
    historyStates.push_back (captureHistory());
    pendingHistory = historyStates.front();
    startTimerHz (30);
}

TurdPolishAudioProcessorEditor::~TurdPolishAudioProcessorEditor()
{
    if (quickTestCaptureActive)
        processor.requestSessionStop();
    updateCheckTarget->editor = nullptr;
    stopTimer();
    setLookAndFeel (nullptr);
}

void TurdPolishAudioProcessorEditor::showReferenceStatus (juce::String text, double durationMs)
{
    referenceStatus = std::move (text);
    referenceStatusUntil = juce::Time::getMillisecondCounterHiRes() + durationMs;
}

void TurdPolishAudioProcessorEditor::chooseReference()
{
    referenceChooser = std::make_unique<juce::FileChooser> (
        "Choose a clean reference voice recording", juce::File(), "*.wav;*.flac;*.aif;*.aiff");
    auto safe = juce::Component::SafePointer<TurdPolishAudioProcessorEditor> (this);
    referenceChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe] (const juce::FileChooser& chooser)
        {
            if (safe == nullptr || chooser.getResult() == juce::File()) return;
            if (! safe->processor.startReferenceMatch (chooser.getResult()))
                safe->showReferenceStatus ("Could not start Reference Match. Check the source and reference files.");
        });
}

void TurdPolishAudioProcessorEditor::chooseSessionWav (bool continueToReference)
{
    if (referenceCaptureDeadline > 0.0 || processor.isSessionImportBusy() || processor.isReferenceMatchRunning())
        return;
    auto directory = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                         .getChildFile ("TurdPolish").getChildFile ("Sessions");
    if (! directory.isDirectory())
        directory = directory.getParentDirectory().getParentDirectory();
    sessionChooser = std::make_unique<juce::FileChooser> ("Load your raw mic WAV", directory, "*.wav");
    auto safe = juce::Component::SafePointer<TurdPolishAudioProcessorEditor> (this);
    sessionChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, continueToReference] (const juce::FileChooser& chooser)
        {
            if (safe == nullptr || chooser.getResult() == juce::File()) return;
            if (safe->processor.startSessionImport (chooser.getResult()))
                safe->referenceAfterImport = continueToReference;
            else
                safe->showReferenceStatus ("Could not start loading the raw WAV.");
        });
}

void TurdPolishAudioProcessorEditor::captureReferenceSource()
{
    if (! processor.hasSavedCalibration() || processor.isSessionImportBusy() || processor.isSessionRecording()
        || processor.isSessionStartPending() || processor.isCalRecording() || processor.isReferenceMatchRunning())
        return;
    processor.requestSessionStart (8.0);
    referenceCaptureDeadline = juce::Time::getMillisecondCounterHiRes() + 12000.0;
}

void TurdPolishAudioProcessorEditor::startQuickVoiceTest()
{
    if (quickTestCaptureActive)
    {
        if (processor.isSessionRecording())
        {
            processor.requestSessionStop();
            sessionBar.setStatus ("Finishing the voice test...", false, 5000.0);
        }
        return;
    }

    if (processor.isSessionImportBusy() || processor.isSessionRecording() || processor.isSessionStartPending()
        || processor.isCalRecording() || processor.isCalibrationStartPending()
        || processor.isCalibrationAnalysisRunning() || processor.hasPendingCalibrationResult()
        || processor.isReferenceMatchRunning()
        || referenceCaptureDeadline > 0.0)
    {
        sessionBar.setStatus ("Finish the current audio task before starting a mic test.", true);
        return;
    }

    auto safe = juce::Component::SafePointer<TurdPolishAudioProcessorEditor> (this);
    auto begin = [safe]
    {
        if (safe == nullptr) return;
        safe->processor.requestSessionStart (5.0);
        safe->quickTestCaptureActive = true;
        safe->quickTestCaptureDeadline = juce::Time::getMillisecondCounterHiRes() + 12000.0;
        safe->sessionBar.setQuickTestState (SessionBar::QuickTestState::starting);
        safe->sessionBar.setStatus ("Speak naturally for up to five seconds. You can stop early.", false, 12000.0);
    };

    if (processor.hasSession())
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon,
            "Replace the current session?",
            "The new mic test will replace the current in-memory listening session. Any WAV files already saved will stay untouched.",
            "Replace", "Cancel", this,
            juce::ModalCallbackFunction::create ([begin] (int choice)
            {
                if (choice == 1) begin();
            }));
        return;
    }

    begin();
}

void TurdPolishAudioProcessorEditor::checkForUpdates()
{
    if (updateCheckRunning) return;
    updateCheckRunning = true;
    const auto target = updateCheckTarget;
    const bool started = juce::Thread::launch ([target]
    {
        const auto result = turdpolish::updates::fetchLatestRelease();
        juce::MessageManager::callAsync ([target, result]
        {
            auto* editor = target->editor;
            if (editor == nullptr) return;
            editor->updateCheckRunning = false;
            const auto& latestTag = result.tag;
            const auto latest = turdpolish::updates::parseReleaseVersion (latestTag.toStdString());
            const auto installed = turdpolish::updates::parseReleaseVersion (TURDPOLISH_BUILD_VERSION);
            const juce::String title ("TurdPolish Updates");
            if (! latest || ! installed)
            {
                const auto message = result.status == 403 || result.status == 429
                    ? "GitHub is limiting update checks. Please try again later."
                    : "Could not check for updates. Check your internet connection and try again.";
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, message);
                return;
            }
            if (*latest <= *installed)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, title,
                    "No newer release found. Installed version: " + juce::String (TURDPOLISH_BUILD_VERSION) + ".");
                return;
            }
            const auto releaseUrl = juce::URL ("https://github.com/alexander-shch/TurdPolish/releases/tag/" + latestTag);
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::InfoIcon, title,
                "Version " + latestTag + " is available. You have " + juce::String (TURDPOLISH_BUILD_VERSION) + ".",
                "Open release", "Later", editor,
                juce::ModalCallbackFunction::create ([releaseUrl] (int choice)
                {
                    if (choice == 1) releaseUrl.launchInDefaultBrowser();
                }));
        });
    });
    if (! started)
    {
        updateCheckRunning = false;
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
            "TurdPolish Updates", "Could not start the update check. Please try again.");
    }
}

std::vector<float> TurdPolishAudioProcessorEditor::captureHistory() const
{
    std::vector<float> values;
    for (auto* p : processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        const auto id = ranged != nullptr ? ranged->getParameterID() : juce::String();
        const bool transport = id == pid::monitorEnabled || id == pid::compareDry
                            || id == pid::compareMatch || id == pid::liveBypass;
        values.push_back (transport ? 0.0f : p->getValue());
    }
    return values;
}

void TurdPolishAudioProcessorEditor::commitHistory()
{
    auto values = captureHistory();
    pendingHistory = values;
    if (historyStates.empty()) { historyStates.push_back (values); historyIndex = 0; return; }
    if (values == historyStates[historyIndex]) return;
    historyStates.resize (historyIndex + 1);
    historyStates.push_back (std::move (values));
    if (historyStates.size() > 40) historyStates.erase (historyStates.begin());
    historyIndex = historyStates.size() - 1;
}

void TurdPolishAudioProcessorEditor::pollHistory (double now)
{
    if (now < nextHistoryPoll) return;
    nextHistoryPoll = now + 150;
    auto values = captureHistory();
    if (values != pendingHistory)
    {
        pendingHistory = std::move (values);
        historyChangedAt = now;
    }
    else if (now - historyChangedAt > 500) commitHistory();
}

void TurdPolishAudioProcessorEditor::moveHistory (int direction)
{
    commitHistory();
    if (historyStates.empty()) return;
    const int next = (int) historyIndex + direction;
    if (next < 0 || next >= (int) historyStates.size()) return;
    historyIndex = (size_t) next;
    const auto& values = historyStates[historyIndex];
    int i = 0;
    for (auto* p : processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        const auto id = ranged != nullptr ? ranged->getParameterID() : juce::String();
        const bool transport = id == pid::monitorEnabled || id == pid::compareDry
                            || id == pid::compareMatch || id == pid::liveBypass;
        if (! transport && (size_t) i < values.size() && p->getValue() != values[(size_t) i])
        {
            p->beginChangeGesture(); p->setValueNotifyingHost (values[(size_t) i]); p->endChangeGesture();
        }
        ++i;
    }
    pendingHistory = captureHistory();
}

void TurdPolishAudioProcessorEditor::choosePreset (bool save)
{
    auto directory = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                         .getChildFile ("TurdPolish").getChildFile ("Presets");
    if (save) directory.createDirectory();
    if (! directory.isDirectory())
        directory = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    auto initial = save ? directory.getChildFile ("My TurdPolish.turdpolish") : directory;
    presetChooser = std::make_unique<juce::FileChooser> (
        save ? "Save TurdPolish preset" : "Load TurdPolish preset", initial, "*.turdpolish");
    auto safe = juce::Component::SafePointer<TurdPolishAudioProcessorEditor> (this);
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
            if (! file.hasFileExtension ("turdpolish")) file = file.withFileExtension ("turdpolish");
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
                safe->analyzer.refreshReference();
            }
        }
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                "TurdPolish Presets", error);
        else
        {
            safe->presetButton.setButtonText (save ? "Saved" : "Loaded");
            safe->presetFlashUntil = juce::Time::getMillisecondCounterHiRes() + 2200;
        }
    });
}

void TurdPolishAudioProcessorEditor::selectModule (int index)
{
    selectedModule = juce::jlimit (0, (int) modules.size() - 1, index);
    chain.setSelected (selectedModule);
    effectsChain.setSelected (selectedModule);
    processingHeader.setToggleState (true, juce::dontSendNotification);
    updatePanelVisibility();
    if (getWidth() > 0) resized();
}

void TurdPolishAudioProcessorEditor::setCalibrateIdle()
{
    calibrateButton.setEnabled (true);
    calibrateButton.setButtonText ("Set up mic");
    calibrateButton.fill = kAccent;
    calibrateButton.onFill = kAccent;
    calibrateButton.textColour = kDark;
    calibrateButton.onTextColour = kDark;
    calibrateButton.repaint();
}

void TurdPolishAudioProcessorEditor::setCalibrateRecording()
{
    calibrateButton.setEnabled (true);
    calibrateButton.setButtonText (calTake == CalibrationTake::speech ? "Done" : "Stop & Use");
    calibrateButton.fill = kAmber;
    calibrateButton.onFill = kAmber;
    calibrateButton.textColour = kDark;
    calibrateButton.onTextColour = kDark;
    calibrateButton.repaint();
}

void TurdPolishAudioProcessorEditor::setCalibrateLoudChoice()
{
    setCalibrateIdle();
}

void TurdPolishAudioProcessorEditor::setCalibrateAnalyzing()
{
    calibrateButton.setEnabled (false);
    calibrateButton.setButtonText ("Analyzing...");
    calibrateButton.fill = kAmber;
    calibrateButton.onFill = kAmber;
    calibrateButton.textColour = kDark;
    calibrateButton.onTextColour = kDark;
    calibrateButton.repaint();
}

void TurdPolishAudioProcessorEditor::confirmReset()
{
    auto safe = juce::Component::SafePointer<TurdPolishAudioProcessorEditor> (this);
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon,
        "Reset sound settings?",
        "This resets sound controls, clears Reference Match and removes recorded calibration takes. "
        "Your learned noise profile and live mic mute stay unchanged. Undo history is cleared, so this action cannot be undone.",
        "Reset", "Cancel", this,
        juce::ModalCallbackFunction::create ([safe] (int choice)
        {
            if (safe != nullptr && choice == 1) safe->resetAllParameters();
        }));
}

void TurdPolishAudioProcessorEditor::resetAllParameters()
{
    processor.resetToDefaults();
    analyzer.refreshReference();
    historyStates.clear();
    pendingHistory = captureHistory();
    historyStates.push_back (pendingHistory);
    historyIndex = 0;
    resetFlashUntilMs = juce::Time::getMillisecondCounterHiRes() + 2200.0;
}

void TurdPolishAudioProcessorEditor::startStopCalibration()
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

void TurdPolishAudioProcessorEditor::startGuidedCalibration()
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

void TurdPolishAudioProcessorEditor::enterStepPrep (CalibrationTake take, const juce::String& errorMessage)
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

void TurdPolishAudioProcessorEditor::startStepCountdown()
{
    if (calPhase != CalPhase::prep)
        return;
    calModalError.clear();
    calPhase = CalPhase::countdown;
    calCountdownEndMs = juce::Time::getMillisecondCounterHiRes() + kCalCountdownSeconds * 1000.0;
    calLastCountdownSec = (int) kCalCountdownSeconds;
    updateCalibrationModal();
}

void TurdPolishAudioProcessorEditor::skipCurrentStep()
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

void TurdPolishAudioProcessorEditor::cancelGuidedCalibration()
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

void TurdPolishAudioProcessorEditor::beginCalibrationTake (CalibrationTake take)
{
    calTake = take;
    calPhase = CalPhase::recording;
    calWaitTicks = 0;
    calModalError.clear();
    analyzer.setFailureText ({});
    processor.requestCalibrationStart (take, true);
    setCalibrateRecording();
    showGuidedRecording();
    updateCalibrationModal();
}

void TurdPolishAudioProcessorEditor::showGuidedRecording()
{
    GuidedPrompt p;
    p.stage = calTake == CalibrationTake::noise ? GuidedPrompt::noise
            : calTake == CalibrationTake::speech ? GuidedPrompt::speech : GuidedPrompt::loud;
    p.progress = processor.isCalRecording() ? processor.getCalibrationProgress() : 0.0f;
    p.seconds = std::max (1, (int) std::round (processor.getCalibrationTargetSeconds (calTake, true)));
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

void TurdPolishAudioProcessorEditor::updateCalibrationModal()
{
    analysisHeader.setEnabled (calPhase != CalPhase::loudChoice);
    const bool canSkip = (calTake == CalibrationTake::loud)
                         || processor.hasCalibrationTake (calTake);
    const int target = std::max (1, (int) std::round (processor.getCalibrationTargetSeconds (calTake, true)));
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

void TurdPolishAudioProcessorEditor::enterLoudChoice()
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
    setAnalysisExpanded (true);
    revealPanel (analysisHeader, analyzer.getHeight());
}

void TurdPolishAudioProcessorEditor::handleGuidedAction (int action)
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

void TurdPolishAudioProcessorEditor::beginGuidedAnalysis (bool reapplyReference)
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

juce::String mfui::calibrationCompletionFeedback (const turdpolish::CalibrationResult& result)
{
    if (! result.valid)
        return "Calibration did not complete. Check the mic input and try again.";
    if (! result.hasMeasuredLevels)
        return "Calibration saved. Try Before/After to hear the result.";
    if (result.speechTake.clipped)
        return "Speech peak " + juce::String (result.speechTake.peakDb, 1)
             + " dBFS. Lower gain, then recalibrate.";
    if (result.noiseTake.clipped)
        return "Noise peak " + juce::String (result.noiseTake.peakDb, 1)
             + " dBFS. Check gain, then retake noise.";
    if (result.snrDb < 12.0f)
        return "SNR " + juce::String (result.snrDb, 1)
             + " dB. Move closer or reduce room noise.";

    const bool hasNoiseProfile = std::any_of (result.noisePsd.begin(), result.noisePsd.end(),
        [] (float value) { return std::isfinite (value) && value > 0.0f; });
    if (! hasNoiseProfile)
        return "Noise profile unavailable. Retake 2 s of room noise.";
    if (std::abs (result.pauseFloorDb - result.noiseFloorDb) > 6.0f)
        return "Room noise changed. Keep mic distance and gain steady.";
    if (! result.usedLoudTake && result.dynamicSpreadDb > 18.0f)
        return "Speech varied. An optional loud take may help compression.";

    return "Calibration saved. SNR " + juce::String (result.snrDb, 1) + " dB. Try Before/After.";
}

void TurdPolishAudioProcessorEditor::finishGuidedAnalysis()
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
        referenceStatus = reapply ? "Recalibrated. Reference Match was re-applied."
                                  : calibrationCompletionFeedback (*result);
        referenceStatusUntil = now + 10000.0;
    }
    else
    {
        analyzer.setResult (nullptr);
        const juce::String why = (result != nullptr && ! result->error.empty())
                                     ? juce::String (result->error)
                                     : juce::String ("analysis failed");
        analyzer.setFailureText ("Calibration failed: " + why);
    }
    setAnalysisExpanded (true);
    if (result != nullptr && result->valid)
        consoleViewport.setViewPosition (0, 0);
    else
        revealPanel (analysisHeader, analyzer.getHeight());
    analyzer.refreshReference();
}

void TurdPolishAudioProcessorEditor::failCalibrationTake (const juce::String& message, bool toLoudChoice)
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

void TurdPolishAudioProcessorEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    pollHistory (now);
    if (muteMicAttachment != nullptr && now >= nextMicStatusRefresh)
    {
        updateMicStatus();
        nextMicStatusRefresh = now + 250.0;
    }
    auto& apvts = processor.getAPVTS();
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
    if (referenceCaptureDeadline > 0.0)
    {
        if (! processor.isSessionStartPending() && ! processor.isSessionRecording())
        {
            referenceCaptureDeadline = 0.0;
            if (processor.startCapturedSessionImport())
                referenceAfterImport = true;
            else
                showReferenceStatus ("No voice sample captured. Check the mic input and try again.");
        }
        else if (now >= referenceCaptureDeadline)
        {
            processor.requestSessionStop();
            referenceCaptureDeadline = 0.0;
            showReferenceStatus ("The recording did not finish. Check the mic input and try again.");
        }
    }

    if (quickTestCaptureActive)
    {
        if (processor.isSessionRecording())
            sessionBar.setQuickTestState (SessionBar::QuickTestState::recording);

        if (quickTestCaptureDeadline > 0.0 && now >= quickTestCaptureDeadline)
        {
            processor.requestSessionStop();
            quickTestCaptureActive = false;
            quickTestCaptureDeadline = 0.0;
            sessionBar.setQuickTestState (SessionBar::QuickTestState::ready);
            sessionBar.setStatus ("The mic test timed out. Check the input route and try again.", true);
        }
        else if (! processor.isSessionStartPending() && ! processor.isSessionRecording())
        {
            quickTestCaptureActive = false;
            quickTestCaptureDeadline = 0.0;
            if (processor.startCapturedSessionImport())
            {
                quickTestAfterImport = true;
                sessionBar.setQuickTestState (SessionBar::QuickTestState::processing);
                sessionBar.setStatus ("Preparing the Before and After clips...", false, 30000.0);
            }
            else
            {
                sessionBar.setQuickTestState (SessionBar::QuickTestState::ready);
                const bool tooShort = processor.getSessionRecordedSamples() < processor.getSessionSampleRate();
                sessionBar.setStatus (tooShort
                    ? "Speak for at least one second to make a voice test."
                    : "Could not prepare the voice test. Please try again.", true);
            }
        }
    }

    juce::String importStatus;
    bool importOk = false;
    if (processor.collectSessionImport (importStatus, importOk))
    {
        const bool quickTestResult = std::exchange (quickTestAfterImport, false);
        if (quickTestResult)
        {
            sessionBar.setQuickTestState (SessionBar::QuickTestState::ready);
            sessionBar.setStatus (importOk
                ? "Voice test ready. Choose Before or After, then press Play."
                : importStatus, ! importOk);
        }
        else
        {
            showReferenceStatus (importStatus);
            const bool continueToReference = std::exchange (referenceAfterImport, false);
            if (importOk && continueToReference)
            {
                if (processor.hasReferenceSource())
                    chooseReference();
                else
                    showReferenceStatus ("Reference Match needs a voice sample at 24 kHz or higher.");
            }
        }
    }

    const bool sourceBusy = referenceCaptureDeadline > 0.0 || quickTestCaptureActive
                            || processor.isSessionImportBusy();
    const bool referenceBusy = processor.isReferenceMatchRunning();
    const bool hasSource = processor.hasReferenceSource();
    const bool calibrated = processor.hasSavedCalibration();
    const bool referenceAvailable = ! calBusy && ! sourceBusy && ! referenceBusy && (hasSource || calibrated);
    const juce::String referenceTip =
        calBusy ? "Finish calibration before starting Reference Match."
        : sourceBusy ? "Wait for the voice sample to finish recording or loading."
        : referenceBusy ? "Reference Match is analyzing the reference audio."
        : hasSource ? "Compare this raw mic session with a reference voice recording."
        : calibrated ? "Record a short voice sample or load a saved raw WAV. Your mic setup is already saved."
        : "Set up mic or use Load WAV to add a raw mic recording before matching a reference.";
    referenceButton.setEnabled (referenceAvailable);
    referenceButton.setTooltip (referenceTip);
    referenceUnavailable.setTooltip (referenceTip);
    referenceUnavailable.setVisible (! referenceAvailable && analysisHeader.getToggleState() && ! showingSuperstar);
    sessionBar.setLoadEnabled (! calBusy && ! sourceBusy && ! referenceBusy);
    sessionBar.setQuickTestEnabled (! calBusy && ! sourceBusy && ! referenceBusy
                                    && ! processor.isSessionRecording() && ! processor.isSessionStartPending()
                                    && ! processor.hasPendingCalibrationResult());
    presetButton.setEnabled (! sourceBusy);
    resetButton.setEnabled (! sourceBusy);
    if (! calBusy) calibrateButton.setEnabled (! sourceBusy);

    if (processor.supportsSuperstar())
    {
        const bool available = processor.canEnableSuperstar() && calPhase == CalPhase::idle
                            && ! calBusy && ! referenceBusy && ! sourceBusy;
        superstarButton.setEnabled (processor.isSuperstarEnabled() || available);
        superstarButton.setTooltip (processor.canEnableSuperstar()
            ? "Open Superstar and its creative effects."
            : "Superstar is available in the standalone app.");
        if (showingSuperstar != processor.isSuperstarEnabled()) updateSuperstarView();
    }
    const bool hasTakes = processor.hasCalibrationTakesForAnalysis();
    recalibrateButton.setEnabled (hasTakes && ! calBusy
                                  && ! referenceBusy && ! sourceBusy
                                  && (calPhase == CalPhase::idle || calPhase == CalPhase::loudChoice));
    const bool showRecalibrate = hasTakes && ! showingSuperstar;
    if (recalibrateButton.isVisible() != showRecalibrate)
    {
        recalibrateButton.setVisible (showRecalibrate);
        resized();
    }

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
        if (processor.hasSession() && ! processor.isSessionRecording() && ! sourceBusy)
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
        else if (analyzer.isShowing())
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

    const float inDb = processor.getInputLevelDb();
    if (showingSuperstar && isShowing())
    {
        const float elapsed = (float) juce::jlimit (0.0, 0.1, (now - superstarGlowFrameMs) * 0.001);
        superstarGlowFrameMs = now;
        const float level = std::isfinite (inDb) ? juce::jlimit (0.0f, 1.0f, (inDb + 44.0f) / 36.0f) : 0.0f;
        const float time = level > superstarVoiceGlow ? 0.085f : 0.45f;
        superstarVoiceGlow += (level - superstarVoiceGlow) * (1.0f - std::exp (-elapsed / time));
        repaint();
    }
    const float outDb = processor.getOutputLevelDb();
    const bool sessionPlaying = processor.isSessionPlaying();
    const bool liveBypassed = ! processor.isSuperstarEnabled()
        && apvts.getRawParameterValue (pid::liveBypass)->load() > 0.5f;
    const float gr = (liveBypassed || sessionPlaying) ? 0.0f
        : processor.getCompGrDb() + processor.getDeEssGrDb() + processor.getLimiterGrDb();
    meters.setState (inDb, outDb, gr, processor.getIntegratedLoudness(), processor.getTruePeak());
    meters.setInputGuidance (processor.isInputSilent() && ! sessionPlaying && ! micStatus.inputMuted,
                             processor.supportsSuperstar());
    chain.refreshEnabledStates();
    chainOverview.refresh();
    effectsChain.refreshEnabledStates();

    // footer
    const juce::String leftText = juce::String (processor.getCurrentSampleRate() / 1000.0, 1) + " kHz" + kDot
                                  + (processor.getTotalNumOutputChannels() >= 2 ? "Stereo" : "Mono");
    juce::String rightText;
    juce::Colour rc = kAccent;
    if (referenceCaptureDeadline > 0.0)
    {
        rightText = "Recording your voice for Reference Match"
                  + kDot + juce::String ((int) std::round (processor.getSessionRecordProgress() * 100.0f)) + "%";
        rc = kAmber;
    }
    else if (processor.isSessionImportBusy())
    {
        rightText = "Preparing your raw mic session...";
        rc = kAmber;
    }
    else if (processor.isReferenceMatchRunning())
    {
        rightText = "Analyzing reference...";
        rc = kAmber;
    }
    else if (referenceStatusUntil > now)
    {
        rightText = referenceStatus;
        rc = kAccent;
    }
    else if (resetFlashUntilMs > now)
    {
        rightText = "Defaults restored";
        rc = kTextSoft;
    }
    else if (processor.isInputSilent() && ! sessionPlaying
             && micStatus.action.isEmpty() && ! micStatus.inputMuted)
    {
        rightText = "No input signal";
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
        rc = before ? kAmber : kAccent;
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
        rc = kAccent;
    }
    else if (liveBypassed)
    {
        rightText = "Live processing bypassed";
        rc = kAmber;
    }
    else
    {
        rightText = "Live processing active";
        rc = kAccent;
    }
    footer.setTexts (leftText, rightText, rc);
}

StandaloneShortcutTarget::SuperstarResult TurdPolishAudioProcessorEditor::toggleSuperstarFromShortcut()
{
    if (processor.isSuperstarEnabled())
    {
        processor.setSuperstarEnabled (false);
        updateSuperstarView();
        return SuperstarResult::disabled;
    }
    if (! processor.canEnableSuperstar()) return SuperstarResult::unavailable;
    if (! superstarButton.isEnabled() || calPhase != CalPhase::idle || isCurrentlyBlockedByAnotherModalComponent())
        return SuperstarResult::busy;
    processor.setSuperstarEnabled (true);
    updateSuperstarView();
    return SuperstarResult::enabled;
}

void TurdPolishAudioProcessorEditor::updateMicStatus()
{
    const auto status = processor.getStandaloneMicStatus();
    const auto* output = processor.getAPVTS().getRawParameterValue (pid::monitorEnabled);
    const bool muted = status.inputMuted || output->load() < 0.5f;
    const bool needsAction = status.action.isNotEmpty();
    const auto text = needsAction ? status.action : juce::String (muted ? "Muted" : "Live");
    if (muteMicButton.getButtonText() == text && micStatus.message == status.message
        && micStatus.action == status.action && micStatus.inputMuted == status.inputMuted
        && micStatus.inputDevice == status.inputDevice && micStatus.outputDevice == status.outputDevice)
        return;

    micStatus = status;
    muteMicButton.setButtonText (text);
    muteMicButton.setTitle (needsAction ? text : juce::String (muted ? "Muted. Click to unmute." : "Live. Click to mute."));
    muteMicButton.setToggleState (muted || needsAction, juce::dontSendNotification);
    muteMicButton.glyph = needsAction ? ConsoleButton::Glyph::none : ConsoleButton::Glyph::speaker;
    const auto route = "Input: " + status.inputDevice + "  /  Output: " + status.outputDevice;
    const bool showRoute = ! needsAction && status.inputDevice.isNotEmpty() && status.outputDevice.isNotEmpty();
    const auto detail = showRoute ? route + (status.message.isNotEmpty() ? "\n" + status.message : juce::String())
                                  : status.message;
    muteMicButton.setTooltip (needsAction ? status.message
        : juce::String (muted ? "Click to unmute the microphone." : "Click to mute the microphone.")
            + (detail.isNotEmpty() ? "\n" + detail : juce::String()));
    const auto instruction = status.message.fromLastOccurrenceOf ("choose ", false, false);
    const auto visibleStatus = showRoute && status.message.isNotEmpty()
        ? (instruction.isNotEmpty() ? "Other apps: " + instruction : status.message)
        : showRoute ? route : status.message;
    micStatusLabel.setText (visibleStatus, juce::dontSendNotification);
    micStatusLabel.setTitle (detail);
    micStatusLabel.setTooltip (detail);
    resized();
}

void TurdPolishAudioProcessorEditor::updateSuperstarView()
{
    showingSuperstar = processor.isSuperstarEnabled();
    superstarGlowStartMs = superstarGlowFrameMs = juce::Time::getMillisecondCounterHiRes();
    superstarVoiceGlow = 0.0f;
    superstarButton.setToggleState (showingSuperstar, juce::dontSendNotification);
    superstarButton.setButtonText (showingSuperstar ? "Back to speaking" : "I'm a Superstar");
    superstarMix.setVisible (showingSuperstar);
    if (showingSuperstar)
    {
        addAndMakeVisible (effectsChain);
    }
    else if (processor.supportsSuperstar())
    {
        effectsChain.setVisible (false);
    }
    juce::Component& controls = showingSuperstar ? static_cast<juce::Component&> (*this) : consolePage;
    if (superstarButton.getParentComponent() != &controls)
    {
        controls.addAndMakeVisible (superstarButton);
        if (muteMicAttachment != nullptr)
        {
            controls.addAndMakeVisible (muteMicButton);
            controls.addAndMakeVisible (micStatusLabel);
        }
    }
    muteMicButton.setVisible (muteMicAttachment != nullptr);
    micCheckButton.setVisible (! showingSuperstar && muteMicAttachment != nullptr);
    shortcutsButton.setVisible (! showingSuperstar && processor.supportsSuperstar());
    for (auto* button : { &helpButton, &presetButton, &calibrateButton })
        button->setVisible (! showingSuperstar);
    recalibrateButton.setVisible (! showingSuperstar && processor.hasCalibrationTakesForAnalysis());
    consoleViewport.setVisible (! showingSuperstar);
    updatePanelVisibility();
    resized();
    repaint();
}

void TurdPolishAudioProcessorEditor::updatePanelVisibility()
{
    const bool showAnalysis = ! showingSuperstar && analysisHeader.getToggleState();
    const bool showProcessing = ! showingSuperstar && processingHeader.getToggleState();
    soundModeButton.setVisible (! showingSuperstar);
    soundModeButton.setButtonText (showProcessing ? "Simple" : "Advanced");
    soundModeButton.setTooltip (showProcessing
        ? "Show the simple signal-chain overview."
        : "Show detailed controls for the selected processor.");
    analyzer.setVisible (showAnalysis);
    referenceButton.setVisible (showAnalysis);
    referenceUnavailable.setVisible (showAnalysis && ! referenceButton.isEnabled());
    resetButton.setVisible (! showingSuperstar);
    chain.setVisible (showProcessing);
    chainOverview.setVisible (! showingSuperstar && ! showProcessing);
    if (! processor.supportsSuperstar()) effectsChain.setVisible (showProcessing);
    for (int i = 0; i < (int) modules.size(); ++i)
        modules[(size_t) i]->setVisible (showProcessing && i == selectedModule);
}

void TurdPolishAudioProcessorEditor::setAnalysisExpanded (bool expanded)
{
    analysisHeader.setToggleState (expanded || calPhase == CalPhase::loudChoice, juce::dontSendNotification);
    updatePanelVisibility();
    if (getWidth() > 0) resized();
}

void TurdPolishAudioProcessorEditor::revealPanel (const DisclosureButton& header, int belowHeader)
{
    const int viewTop = consoleViewport.getViewPositionY();
    const int viewHeight = consoleViewport.getHeight();
    const int requestedBottom = header.getBottom() + belowHeader + 10;
    if (header.getY() < viewTop || requestedBottom > viewTop + viewHeight)
        consoleViewport.setViewPosition (0, juce::jmax (0,
            juce::jmin (header.getY() - 10, requestedBottom - viewHeight)));
}

void TurdPolishAudioProcessorEditor::paint (juce::Graphics& g)
{
    if (showingSuperstar)
    {
        const auto seconds = (superstarGlowFrameMs - superstarGlowStartMs) * 0.001;
        const float breath = (float) (0.5 - 0.5 * std::cos (seconds * juce::MathConstants<double>::twoPi / 4.8));
        const float glow = 0.18f + 0.12f * breath + 0.52f * superstarVoiceGlow;
        drawSuperstarBackdrop (g, getLocalBounds().toFloat(), glow);

        const auto card = superstarCardBounds (getLocalBounds()).toFloat();
        const auto centre = juce::Point<float> (card.getCentreX(), card.getY() + 104.0f);
        constexpr float radius = 24.0f;
        g.setColour (superstarPanel);
        g.fillRoundedRectangle (card, radius);
        g.setGradientFill (juce::ColourGradient (superstarAccent.withAlpha (0.17f + 0.20f * glow), centre,
                                                  superstarAccent.withAlpha (0.0f), centre.translated (170.0f, 0.0f), true));
        g.fillRoundedRectangle (card, radius);
        g.setColour (superstarBorder.interpolatedWith (kAccentLight, 0.24f * glow));
        g.drawRoundedRectangle (card.reduced (0.5f), radius, 1.0f);

        for (int ring = 0; ring < 3; ++ring)
        {
            const float size = 94.0f + 20.0f * (float) ring + 10.0f * superstarVoiceGlow;
            g.setColour (superstarAccent.withAlpha ((0.19f + 0.31f * glow) / (1.0f + 0.65f * (float) ring)));
            g.drawEllipse (juce::Rectangle<float> (size, size).withCentre (centre), 1.0f);
        }
        drawSuperstarStar (g, centre, 31.0f + 3.0f * superstarVoiceGlow);

        g.setColour (superstarText);
        drawCentredInk (g, uiFont (39.0f, true), "I'm a Superstar", card.withTrimmedTop (184.0f).withHeight (50.0f));
        g.setColour (kTextSoft);
        drawCentredInk (g, uiFont (13.0f), "Saturation, vocal doubling and ducked delay",
                        card.withTrimmedTop (237.0f).withHeight (28.0f));

        const auto bounds = superstarMix.getBounds().toFloat();
        const auto mixPanel = bounds.expanded (15.0f, 0.0f).withTrimmedTop (-29.0f).withTrimmedBottom (-25.0f);
        g.setColour (kInset);
        g.fillRoundedRectangle (mixPanel, 16.0f);
        g.setColour (kInsetBorder);
        g.drawRoundedRectangle (mixPanel.reduced (0.5f), 16.0f, 1.0f);
        g.setColour (superstarText);
        drawCentredInk (g, uiFont (12.0f, true), "Dry/Wet", bounds.withY (bounds.getY() - 23.0f).withHeight (20.0f),
                        juce::Justification::centredLeft);
        const auto labels = bounds.withY (bounds.getBottom()).withHeight (16.0f).withTrimmedRight (82.0f);
        g.setColour (kTextDim);
        drawCentredInk (g, uiFont (10.0f), "Original voice", labels, juce::Justification::centredLeft);
        drawCentredInk (g, uiFont (10.0f), "Full effect", labels, juce::Justification::centredRight);

        return;
    }

    g.fillAll (kBg);
}

void TurdPolishAudioProcessorEditor::ConsolePage::paint (juce::Graphics& g)
{
    const auto header = juce::Rectangle<float> (14.0f, 10.0f, (float) getWidth() - 28.0f,
                                               owner.muteMicAttachment != nullptr ? 98.0f : 76.0f);
    g.setColour (kCard);
    g.fillRoundedRectangle (header, kCardRadius);
    const auto logoGlow = juce::Point<float> (46.0f, 37.0f);
    const juce::ColourGradient headerFill (kAccent.withAlpha (0.22f), logoGlow,
                                           kAccent.withAlpha (0.0f), logoGlow.translated (224.0f, 0.0f), true);
    g.setGradientFill (headerFill);
    g.fillRoundedRectangle (header, kCardRadius);
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (header.reduced (0.5f), kCardRadius, 1.0f);

    const auto logo = juce::Rectangle<float> (24.0f, 19.0f, 44.0f, 44.0f);
    const auto logoImage = juce::ImageCache::getFromMemory (BinaryData::TurdPolishLogo_png,
                                                            BinaryData::TurdPolishLogo_pngSize);
    if (logoImage.isValid())
    {
        juce::Graphics::ScopedSaveState clipState (g);
        juce::Path clip;
        clip.addRoundedRectangle (logo, 13.0f);
        g.reduceClipRegion (clip);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (logoImage, logo, juce::RectanglePlacement::fillDestination);
    }
    else
    {
        g.setColour (kAccent);
        g.fillRoundedRectangle (logo, 13.0f);
    }
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (logo.reduced (0.5f), 13.0f, 1.0f);

    g.setFont (uiFont (22.0f, true));
    g.setColour (kText);
    g.drawText ("TurdPolish", 80, 19, 132, 28, juce::Justification::centredLeft, false);

    g.setFont (capsFont (9.5f));
    g.setColour (kTextDim);
    g.drawText ("VOICE CONSOLE", 81, 46, 128, 16, juce::Justification::centredLeft, false);
}

void TurdPolishAudioProcessorEditor::resized()
{
    const auto window = getLocalBounds();
    calModal.setBounds (window);

    constexpr int sessionHeight = 120, analyzerHeight = 370, meterHeight = 58, bannerHeight = 66;
    constexpr int gap = 10, sectionHeight = 44, bottomPadding = 8, footerHeight = 34;
    const int headerHeight = muteMicAttachment != nullptr ? 120 : 98;
    const bool hasBanner = processor.supportsSuperstar();
    const bool showAnalysis = analysisHeader.getToggleState();
    const bool showProcessing = processingHeader.getToggleState() && ! modules.empty();
    const int processorHeight = showProcessing ? modules[(size_t) selectedModule]->getMinimumHeight() : 0;
    const int effectsHeight = showProcessing && ! processor.supportsSuperstar() ? 130 : 0;
    const int minimumHeight = headerHeight + meterHeight + sessionHeight + 2 * sectionHeight + 4 * gap
                            + (hasBanner ? bannerHeight + gap : 0)
                            + (! showProcessing ? ChainOverview::preferredHeight : 0)
                            + (showAnalysis ? analyzerHeight + gap : 0) + processorHeight + (effectsHeight ? effectsHeight + gap : 0)
                            + bottomPadding + footerHeight;
    const int pageHeight = juce::jmax (minimumHeight, window.getHeight());

    if (! showingSuperstar)
    {
        const int scrollY = consoleViewport.getViewPositionY();
        const int gutter = pageHeight > window.getHeight() ? consoleViewport.getScrollBarThickness() : 0;
        consoleViewport.setBounds (window);
        consolePage.setSize (juce::jmax (0, window.getWidth() - gutter), pageHeight);
        consoleViewport.setViewPosition (0, juce::jlimit (0, pageHeight - window.getHeight(), scrollY));
    }

    auto area = showingSuperstar ? window : consolePage.getLocalBounds();
    const int width = area.getWidth();

    // header buttons
    const int topY = 21, btnH = 39;
    const int micRowY = showingSuperstar ? 24 : 70;
    muteMicButton.setBounds (24, micRowY, micStatus.action.isEmpty() ? 104 : 180, 28);
    shortcutsButton.setBounds (width - 180, micRowY, 156, 28);
    micCheckButton.setBounds (shortcutsButton.getX() - 98, micRowY, 88, 28);
    const int statusRight = showingSuperstar ? width - 24
        : micCheckButton.isVisible() ? micCheckButton.getX() - 10 : shortcutsButton.getX() - 10;
    micStatusLabel.setBounds (muteMicButton.getRight() + 12, micRowY,
                              juce::jmax (0, statusRight - muteMicButton.getRight() - 12), 28);
    if (showingSuperstar)
    {
        const auto card = superstarCardBounds (window);
        superstarMix.setBounds (card.reduced (48, 0).withY (card.getY() + 310).withHeight (38));
        superstarButton.setBounds (card.getCentreX() - 106, card.getBottom() + 18, 212, 43);
        effectsChain.setBounds (card.getX(), card.getBottom() + 68, card.getWidth(), 120);
        return;
    }

    int right = width - 24;
    calibrateButton.setBounds (right - 112, topY, 112, btnH);
    right -= 112 + 8;
    if (recalibrateButton.isVisible())
    {
        recalibrateButton.setBounds (right - 96, topY, 96, btnH);
        right -= 96 + 8;
    }
    helpButton.setBounds (right - 52, topY, 52, btnH);
    right -= 52 + 8;
    presetButton.setBounds (right - 76, topY, 76, btnH);
    area.removeFromTop (headerHeight);
    footer.setBounds (area.removeFromBottom (footerHeight));
    area.reduce (14, 0);

    meters.setBounds (area.removeFromTop (meterHeight));
    area.removeFromTop (gap);
    sessionBar.setBounds (area.removeFromTop (sessionHeight));
    area.removeFromTop (gap);

    if (hasBanner)
    {
        superstarButton.setBounds (area.removeFromTop (bannerHeight));
        area.removeFromTop (gap);
    }

    auto analysisRow = area.removeFromTop (sectionHeight);
    area.removeFromTop (gap);
    if (showAnalysis)
    {
        referenceButton.setBounds (analysisRow.removeFromRight (128));
        referenceUnavailable.setBounds (referenceButton.getBounds());
        analysisRow.removeFromRight (gap);
        analyzer.setBounds (area.removeFromTop (analyzerHeight));
        area.removeFromTop (gap);
    }
    analysisHeader.setBounds (analysisRow);

    auto processingRow = area.removeFromTop (sectionHeight);
    area.removeFromTop (gap);
    resetButton.setBounds (processingRow.removeFromRight (84));
    processingRow.removeFromRight (gap);
    soundModeButton.setBounds (processingRow.removeFromRight (88));
    processingRow.removeFromRight (gap);
    if (showProcessing)
    {
        auto processors = area.removeFromTop (processorHeight);
        chain.setBounds (processors.removeFromLeft (204));
        processors.removeFromLeft (12);
        for (auto& m : modules)
            m->setBounds (processors);
        if (effectsHeight)
        {
            area.removeFromTop (gap);
            effectsChain.setBounds (area.removeFromTop (effectsHeight));
        }
    }
    else
    {
        chainOverview.setBounds (area.removeFromTop (ChainOverview::preferredHeight));
    }
    processingHeader.setBounds (processingRow);
}


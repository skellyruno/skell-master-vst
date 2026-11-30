#include "PluginEditor.h"
#include "UI/StarSkullMark.h"
#include "UI/HardwareFinish.h"
#include <BinaryData.h>
#include <algorithm>
#include <cmath>

namespace {
constexpr float pi = juce::MathConstants<float>::pi;
namespace hw = skelly::hardware;
const juce::Colour neon(0xffcaff5d);
const juce::Colour mint(0xff82d48b);
const juce::Colour edge = hw::brass;
const juce::Colour ink = hw::black;
const juce::Colour panel = hw::iron;
const juce::Colour pale = hw::parchment;
const juce::Colour muted(0xffbda776);
// Warm near-white for all live numeric readouts; status LEDs remain green.
const juce::Colour readoutWhite(0xfffaf9f6);

// SkellCore selects skins, SKELL Master renders coherent physical materials.
// Hardware controls and exposed metal are *fixed*. A theme never paints
// the skull button, rotary knobs, screws, text, or glass in a different hue.
juce::Colour hardwareAccent(skellcore::ui::SkullSkin) {
    return juce::Colour(0xffa78a5a); // aged solid-brass engraved details
}
juce::Colour hardwareText(skellcore::ui::SkullSkin) {
    return juce::Colour(0xffe8d9bd); // warm ivory lettering at every skin
}
// The only theme-controlled areas are the two formerly green enamel plates
// and the dark iron chassis/panel background underneath the live hardware.
juce::Colour themeEnamel(skellcore::ui::SkullSkin skin) {
    using Skin=skellcore::ui::SkullSkin;
    switch(skin) {
        case Skin::Neon: return juce::Colour(0xff246c3b); // worn neon green
        case Skin::Ivory: return juce::Colour(0xff736048); // aged umber
        case Skin::Obsidian: return juce::Colour(0xff304e5d); // gunmetal blue
        default: return juce::Colour(0xff24543b); // dark enamel green
    }
}
juce::Colour themeBackground(skellcore::ui::SkullSkin skin) {
    using Skin=skellcore::ui::SkullSkin;
    switch(skin) {
        case Skin::Neon: return juce::Colour(0xff08180f);
        case Skin::Ivory: return juce::Colour(0xff1c160f);
        case Skin::Obsidian: return juce::Colour(0xff101e26);
        default: return juce::Colour(0xff0d110e);
    }
}
// Tint only the painted inset of a plate. Leave the physically machined brass
// trim, screws, typography, and separate interactive controls unchanged.
void themeInset(juce::Graphics& g,juce::Rectangle<float> r,
                skellcore::ui::SkullSkin skin,bool enamel) {
    juce::Graphics::ScopedSaveState save(g);
    const auto inset=r.reduced(enamel?7.4f:8.2f);
    const auto base=enamel?themeEnamel(skin):themeBackground(skin);
    const float strength=enamel?0.80f:0.36f;
    juce::ColourGradient tint(base.brighter(enamel?0.24f:0.06f).withAlpha(strength),
                              inset.getX(),inset.getY(),
                              base.darker(enamel?0.67f:0.23f).withAlpha(
                                  enamel?0.88f:0.43f),
                              inset.getRight(),inset.getBottom(),false);
    tint.addColour(0.38,base.withAlpha(strength));
    g.setGradientFill(tint);
    g.fillRoundedRectangle(inset,enamel?3.2f:4.5f);
    // Paint chips and drag marks remain on top of the coloured enamel,
    // with deterministic scratches cached once, never per audio buffer.
    if(enamel)
        hw::patina(g,inset.reduced(2.0f),
                   static_cast<uint32_t>(r.getX()*67+r.getY()*31),0.38f);
}

// User-facing name for the existing neutral program (factory ID1) and
// unselected ID0 startup/reset label. Only text changes; factory values
// and all persisted host/automation identities remain frozen.
constexpr const char* defaultPresetName="DEFAULT";
constexpr const char* labels[11] = {
    "INPUT", "DRIVE", "GLUE", "WIDTH", "LOWS", "HIGHS",
    "SAUCE", "TRANSIENTS", "OUTPUT", "CEILING", "CLIP"
};
constexpr const char* ids[11] = {
    "input", "drive", "glue", "dynamics", "lows", "highs",
    "sauce", "transients", "output", "ceiling", "clipper"
};
// Frozen published factory values (in the existing APVTS ID order).
constexpr const char* panelId(int i) noexcept { return i==3 ? "spatialWidth" : ids[i]; }
constexpr float panelValue(int i,float original) noexcept { return i==3 ? 0.0f : original; }
constexpr float factoryValues[13][11] = {
    // PUBLISHED: frozen forever; existing projects and automation unchanged.
    {0,0,0,0,0,0,0,0,0,0,0},
    {0,15,18,10,0,0,12,0,0,0,0},
    {0,8,12,7,0,0,0,22,0,0,0},
    {0,10,24,18,0,0,8,8,0,0,12},
    // Principal reference sound: clip35, full 5-plugin coloration,
    // Measured full-song gain staging: Input +5, Glue 20%, Sauce 12%.
    {5,8,20,11,-1,3,12,0,0,3,35},
    // Existing v7 opt-in five-plugin source-matched factory.
    {4,8,17,11,-1,3,20,0,0,0,35},
    // New v8 alternatives tested by actual hosted VST3 WAV render:
    // warmer tonal balance, stronger attack preservation, louder density.
    {0,15,15,8,2,-1,20,0,0,0,0},   // 7 WARM MASTER+
    {-2,8,6,4,0,1,0,60,0,0,0},    // 8 PUNCH MASTER+
    {0,12,14,11,0,1,8,8,2,0,20},  // 9 LOUD MASTER+
    {5,8,20,11,-1,3,12,0,0,3,0}, // 10 SKELL MASTER NO CLIP
    {4,14,21,11,0,1,16,0,0,3,22}, // 11 WARM (new voicing)
    {4,8,15,8,-1,3,12,22,0,3,20}, // 12 PUNCH (new voicing)
    {6,12,24,16,-1,3,16,4,0,3,50} // 13 LOUD (new voicing)
};
// Retired factory identities remain loadable through saved host state.
constexpr int menuForFactory(int factory) noexcept {
    return factory==1 || factory==5 || (factory>=10 && factory<=13) ? factory : 0;
}
constexpr const char* subtitles[8] = {
    "GAIN STAGE", "HARMONIC DRIVE", "BUS COMPRESSION", "STEREO FIELD",
    "115 Hz SHELF", "8.2 kHz SHELF", "ANALOG ENHANCE", "ATTACK SHAPE"
};

void font(juce::Graphics& g, float size, bool bold = false) {
    // Georgia is the supplied vintage serif face on Windows.
    // Linux/Xvfb has DejaVu Serif, so the shared renderer can check an
    // equivalent physical-engraved style rather than silently using sans.
   #if JUCE_LINUX
    constexpr const char* family = "DejaVu Serif";
   #else
    constexpr const char* family = "Georgia";
   #endif
    g.setFont(juce::Font(juce::FontOptions(size)
                        .withName(family)
                        .withStyle(bold ? "Bold" : "Regular")));
}
void text(juce::Graphics& g, const juce::String& s, float x, float y,
          float w, float h, juce::Justification j = juce::Justification::centred) {
    g.drawFittedText(s, juce::Rectangle<int>(juce::roundToInt(x),
                                          juce::roundToInt(y),
                                          juce::roundToInt(w),
                                          juce::roundToInt(h)), j, 1);
}
void plate(juce::Graphics& g, juce::Rectangle<float> r, float radius = 10.0f) {
    hw::plate(g,r,false,static_cast<uint32_t>(r.getX()*37+r.getY()*97),radius,0.5f);
}

float peakDb(float value) {
    return juce::jmax(-80.0f, juce::Decibels::gainToDecibels(juce::jmax(value, 0.000001f), -80.0f));
}
float normalizedPeak(float value) {
    return juce::jlimit(0.0f, 1.0f, (peakDb(value) + 48.0f) / 48.0f);
}
} // namespace

SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::SkellyLookAndFeel() {
    setColour(juce::Slider::textBoxTextColourId, pale);
    setColour(juce::Label::textColourId, pale);
    setColour(juce::Slider::textBoxOutlineColourId, edge);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff0c0c08));
    setColour(juce::Slider::textBoxHighlightColourId, juce::Colour(0xff30613d));
    setColour(juce::Slider::thumbColourId, hw::gold);
    setColour(juce::TextButton::textColourOffId, pale);
    setColour(juce::TextButton::textColourOnId, hw::gold);
    setColour(juce::TextButton::buttonColourId, panel);
    setColour(juce::TextButton::buttonOnColourId, hw::lacquer);
}
void SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::setSkin(
        skellcore::ui::SkullSkin selected) {
    activeSkin=selected;
    const auto accent=hardwareAccent(selected), lettering=hardwareText(selected);
    // The skull changes the chassis and the two enamel inserts ONLY.
    // These shared control colours are deliberately fixed for all skins.
    setColour(juce::Slider::textBoxTextColourId,lettering);
    setColour(juce::Slider::textBoxOutlineColourId,accent);
    setColour(juce::Slider::textBoxBackgroundColourId,juce::Colour(0xff060806));
    setColour(juce::Slider::textBoxHighlightColourId,accent.withAlpha(0.65f));
    setColour(juce::Slider::thumbColourId,accent);
    setColour(juce::Label::textColourId,lettering);
    setColour(juce::TextButton::textColourOffId,lettering);
    setColour(juce::TextButton::textColourOnId,lettering);
    setColour(juce::TextButton::buttonColourId,juce::Colour(0xff1b1e19));
    setColour(juce::TextButton::buttonOnColourId,accent.darker(0.70f));
    setColour(juce::ComboBox::textColourId,lettering);
    setColour(juce::ComboBox::arrowColourId,accent);
    setColour(juce::ComboBox::backgroundColourId,juce::Colour(0xff080a08));
    setColour(juce::PopupMenu::backgroundColourId,juce::Colour(0xff111410));
    setColour(juce::PopupMenu::textColourId,lettering);
    setColour(juce::PopupMenu::highlightedBackgroundColourId,juce::Colour(0xff294333));
    setColour(juce::PopupMenu::highlightedTextColourId,juce::Colour(0xfff4e6c4));
}

juce::Font SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::getComboBoxFont(
    juce::ComboBox& combo) {
   #if JUCE_LINUX
    constexpr const char* family="DejaVu Sans";
   #else
    constexpr const char* family="Segoe UI";
   #endif
    // Small engraved hardware-window text, not a giant preset banner.
    const float height=static_cast<float>(combo.getHeight());
    const float size=juce::jlimit(9.0f,12.0f,height*0.49f);
    return juce::Font(juce::FontOptions(size).withName(family).withStyle("Bold"));
}

juce::Font SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::getPopupMenuFont() {
    return juce::Font(juce::FontOptions(juce::jlimit(10.f,14.f,14.f*menuScale)));
}
void SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::drawComboBox(
    juce::Graphics& g,int width,int height,bool,int,int,int,int,juce::ComboBox&) {
    hw::glassWindow(g,{0.0f,0.0f,static_cast<float>(width),static_cast<float>(height)},4.0f);
    const auto accent=hardwareAccent(activeSkin);
    g.setColour(accent.withAlpha(0.78f));
    juce::Path arrow;
    const float cx=static_cast<float>(width)-13.0f,cy=static_cast<float>(height)*0.5f;
    arrow.startNewSubPath(cx-4.0f,cy-2.0f);
    arrow.lineTo(cx,cy+2.0f);
    arrow.lineTo(cx+4.0f,cy-2.0f);
    g.strokePath(arrow,juce::PathStrokeType(1.6f));
    // A restrained enamel reflection makes the recessed preset window read
    // as physical glass. The lens lighting stays fixed as controls change.
    if (width > 48 && height > 15) {
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.drawLine(7.0f, 4.0f, static_cast<float>(width)-27.0f, 4.0f, 0.85f);
        g.setColour(accent.withAlpha(0.42f));
        g.drawLine(8.0f, static_cast<float>(height)-4.1f,
                   static_cast<float>(width)-28.0f,
                   static_cast<float>(height)-4.1f, 1.45f);
    }
}

void SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::drawLabel(
    juce::Graphics& g, juce::Label& label) {
    // The parent ComboBox already paints the ONE complete engraved preset
    // window and arrow. JUCE adds a child Label to render its selected text.
    // Painting a SECOND glassWindow here created a miniature pill *inside*
    // the full-length preset bar, and made the clickable area misleading.
    // Draw text only: the parent handles pointer hits, border and arrow.
    if (auto* preset=dynamic_cast<juce::ComboBox*>(label.getParentComponent());
        preset && preset->getComponentID()=="skell-master-preset") {
        const bool unselected=preset->getSelectedId()==0;
        const bool modified=static_cast<bool>(preset->getProperties().getWithDefault(
            "skellMasterPresetModified",false));
        const auto base=preset->getProperties().getWithDefault("skellMasterPresetTitle",defaultPresetName).toString();
        const juce::String title=(unselected ? base : label.getText())+(modified ? juce::String(" *") : juce::String());
        g.setFont(getComboBoxFont(*preset));
        g.setColour(unselected
            ? juce::Colour(0xffe3d3ae) : hardwareText(activeSkin));
        g.drawFittedText(title,label.getLocalBounds().reduced(4,1),
                         juce::Justification::centred,1,0.82f);
        return;
    }
    const auto r=label.getLocalBounds().toFloat().reduced(0.65f);
    // Readout is a recessed glass lens with a manufactured metal rim.
    hw::glassWindow(g,r,4.5f);
    g.setColour(juce::Colours::black.withAlpha(0.58f));
    g.drawLine(r.getX()+3.1f,r.getY()+4.0f,
               r.getX()+3.1f,r.getBottom()-4.0f,1.1f);
    g.drawLine(r.getRight()-3.1f,r.getY()+4.0f,
               r.getRight()-3.1f,r.getBottom()-4.0f,1.1f);
    if(r.getWidth()>75.0f) {
        hw::screw(g,r.getX()+8.0f,r.getCentreY(),0.59f);
        hw::screw(g,r.getRight()-8.0f,r.getCentreY(),0.59f);
    }
    if (!label.isBeingEdited()) {
        auto* preset=dynamic_cast<juce::ComboBox*>(label.getParentComponent());
        const bool presetLens=preset && preset->getComponentID()=="skell-master-preset";
        const bool unselected=presetLens && preset->getSelectedId()==0;
        const bool modified=presetLens && static_cast<bool>(
            preset->getProperties().getWithDefault("skellMasterPresetModified",false));
        if(presetLens) {
            // ComboBox owns this child Label; draw text here (above the
            // backdrop), not in drawComboBox where the child obscures it.
            g.setFont(getComboBoxFont(*preset));
            g.setColour(unselected ? juce::Colour(0xffc8b899).withAlpha(0.83f)
                                   : hardwareText(activeSkin));
        } else {
            g.setFont(getLabelFont(label));
            g.setColour(findColour(juce::Label::textColourId));
        }
        const int inset=r.getWidth()>75.0f?13:4;
        const auto displayText = !presetLens ? label.getText()
            : unselected ? (modified ? juce::String("CUSTOM")
                                     : juce::String(defaultPresetName))
                         : label.getText() + (modified ? juce::String(" *") : juce::String());
        g.drawFittedText(displayText,
                         label.getLocalBounds().reduced(inset,2),
                         presetLens?juce::Justification::centred:label.getJustificationType(), 1);
    }
    // Glass cover is physically in FRONT of the live digits. Recessed
    // cavity/lower internal shadow keep them visibly BEHIND the lens.
    juce::Graphics::ScopedSaveState glassClip(g);
    g.reduceClipRegion(r.toNearestInt());
    const auto cavity=r.reduced(2.8f);
    juce::ColourGradient glaze(juce::Colours::white.withAlpha(0.17f),
                               cavity.getX()+3.0f,cavity.getY()+1.0f,
                               juce::Colours::white.withAlpha(0.0f),
                               cavity.getX()+cavity.getWidth()*0.67f,
                               cavity.getBottom()-1.0f,false);
    glaze.addColour(0.30,juce::Colours::white.withAlpha(0.045f));
    g.setGradientFill(glaze);
    g.fillRoundedRectangle(cavity,3.1f);
    g.setColour(juce::Colours::black.withAlpha(0.58f));
    g.drawLine(cavity.getX()+2.0f,cavity.getBottom()-1.1f,
               cavity.getRight()-2.0f,cavity.getBottom()-1.1f,1.2f);
    g.setColour(juce::Colours::white.withAlpha(0.19f));
    g.drawLine(cavity.getX()+3.0f,cavity.getY()+1.2f,
               cavity.getRight()*0.72f,cavity.getY()+1.2f,0.7f);
    g.setColour(juce::Colours::black.withAlpha(0.24f));
    g.drawRoundedRectangle(cavity,3.2f,1.25f);
}

juce::Font SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::getLabelFont(juce::Label& label) {
    const auto size = juce::jlimit(10.0f, 22.0f,
                    static_cast<float>(label.getHeight()) * 0.80f);
    // Use crisp, un-slashed numerals: Consolas/DejaVu Sans Mono render
    // their zero like an Ø, which is easy to mistake for another glyph
    // in a compact rack display. JUCE centres values in fixed-size plates.
   #if JUCE_LINUX
    constexpr const char* family = "DejaVu Sans";
   #else
    constexpr const char* family = "Segoe UI";
   #endif
    return juce::Font(juce::FontOptions(size).withName(family).withStyle("Bold"));
}

void SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::drawButtonBackground(
    juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hover, bool down) {
    const auto r=b.getLocalBounds().toFloat().reduced(1.0f);
    const bool active=b.getToggleState();
    if (b.getComponentID().startsWith("skell-monitor-")) {
        // At 620px the three controls are each only ~32px wide. One
        // clean etched face per button replaces the thick double bezel
        // which swallowed most of the readable PEAK/TRUE/CLEAR text.
        const float radius=juce::jmin(5.0f,r.getHeight()*0.24f);
        g.setColour(juce::Colour(0xff040805));
        g.fillRoundedRectangle(r.translated(0,1.0f),radius);
        g.setColour(active ? juce::Colour(0xff214332)
                           : juce::Colour(0xff171814));
        g.fillRoundedRectangle(r.reduced(1.0f),radius);
        g.setColour(active ? juce::Colour(0xffcdb87e)
                           : juce::Colour(0xff977d50));
        g.drawRoundedRectangle(r.reduced(0.55f),radius,1.25f);
        if (hover || down) {
            g.setColour(juce::Colours::white.withAlpha(down?0.12f:0.06f));
            g.fillRoundedRectangle(r.reduced(1.3f),radius);
        }
        return;
    }
    g.setColour(juce::Colour(0xff030403));
    g.fillRoundedRectangle(r.translated(0,2),9.0f);
    juce::ColourGradient bezel(juce::Colour(0xffd1b27b),r.getX(),r.getY(),
                               juce::Colour(0xff44331c),r.getX(),r.getBottom(),false);
    bezel.addColour(0.42,juce::Colour(0xff917347));
    g.setGradientFill(bezel);
    g.fillRoundedRectangle(r,9.0f);
    const auto inner=r.reduced(3.2f);
    juce::ColourGradient face(down?juce::Colour(0xff0c1f12):juce::Colour(0xff343023),
                              inner.getX(),inner.getY(),
                              active?juce::Colour(0xff15462b):juce::Colour(0xff100f0b),
                              inner.getX(),inner.getBottom(),false);
    face.addColour(0.30,active?juce::Colour(0xff265637):juce::Colour(0xff28251c));
    g.setGradientFill(face);
    g.fillRoundedRectangle(inner,6.8f);
    g.setColour(active?hardwareAccent(activeSkin):hardwareAccent(activeSkin).withAlpha(0.54f));
    g.drawRoundedRectangle(inner,6.8f,1.1f);
    g.setColour(juce::Colours::white.withAlpha(hover?0.22f:0.10f));
    g.drawLine(inner.getX()+8,inner.getY()+2,inner.getRight()-8,inner.getY()+2,0.9f);
    // Small pushbuttons use a clean milled bezel, not unreadable micro-rivets.
}

void SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::drawButtonText(
    juce::Graphics& g, juce::TextButton& b, bool, bool) {
    if (b.getComponentID().startsWith("skell-monitor-")) {
        const float size=juce::jlimit(7.8f,12.0f,
                                      static_cast<float>(b.getHeight())*.56f);
        font(g,size,true);
        g.setColour(b.getToggleState() ? juce::Colour(0xffe8efd9)
                                      : juce::Colour(0xffe5d1a5));
        g.drawFittedText(b.getButtonText(),
                         b.getLocalBounds().reduced(2,1),
                         juce::Justification::centred,1,0.82f);
        return;
    }
    const float size=juce::jlimit(9.0f,17.0f,
                                  static_cast<float>(b.getHeight())*0.43f);
    font(g,size,true);
    g.setColour(b.getToggleState() ? findColour(juce::TextButton::textColourOnId) : findColour(juce::TextButton::textColourOffId));
    // Compact 620px editor leaves only ~30px for the left mini-buttons.
    // A fixed 12px inset previously crushed their text into a tiny sliver.
    const int sidePad=b.getWidth()<45?2:b.getWidth()<95?6:12;
    g.drawFittedText(b.getButtonText(),b.getLocalBounds().reduced(sidePad,3),
                     juce::Justification::centred,1);
}

void SkellyMasterAudioProcessorEditor::SkellyLookAndFeel::drawRotarySlider(
    juce::Graphics& g, int x, int y, int width, int height,
    float position, float start, float end, juce::Slider& slider) {
    if (width < 16 || height < 16) return;
    const float cx=x+width*0.5f, cy=y+height*0.5f;
    const float r=std::min(static_cast<float>(width),
                           static_cast<float>(height))*0.431f;
    const float a0=start+0.04f, a1=end-0.04f;
    float p=std::isfinite(position)?juce::jlimit(0.0f,1.0f,position):0.5f;
    // The asymmetric output range has a centred physical zero.
    if (slider.getComponentID()=="utility-output") {
        const float v=static_cast<float>(slider.getValue());
        p=v<=0.0f?0.5f*juce::jlimit(0.0f,1.0f,(v+18.0f)/18.0f)
                  :0.5f+0.5f*juce::jlimit(0.0f,1.0f,v/12.0f);
    }
    const float angle=a0+p*(a1-a0);
    // Reference: nearly black radial-brushed face, a thin warm brass rim
    // and a slim ivory marker. The static metal never rotates with automation.
    const auto metalAccent=juce::Colour(0xffaa946d);
    const auto brass=juce::Colour(0xff171411);  // black with bronze undertone
    const auto bright=juce::Colour(0xffb49b72); // narrow brass-lit rim like reference
    const auto pointerIvory=juce::Colour(0xfff0e2b9);
    const auto shadow=juce::Colour(0xff080908);
    const float frame=r*0.90f;
    const float grip=r*0.835f;
    const float face=r*0.755f; // larger black disc; slimmer bronze edge, as reference

    // Fixed engraved degree scale, with dark cut grooves and light catches.
    // Unlike a flattened photograph, neither the ring nor its lighting rotates.
    for(int tick=0;tick<=32;++tick) {
        const float a=a0+(a1-a0)*static_cast<float>(tick)/32.0f;
        const float sn=std::sin(a),cs=-std::cos(a);
        const bool major=(tick%4)==0;
        const float inner=r*(major?0.936f:0.992f);
        const float outer=r*(major?1.15f:1.087f);
        g.setColour(shadow.withAlpha(0.78f));
        g.drawLine(cx+sn*inner+0.7f,cy+cs*inner+0.9f,
                   cx+sn*outer+0.7f,cy+cs*outer+0.9f,major?2.0f:1.25f);
        g.setColour(metalAccent.withAlpha(major?0.87f:0.46f));
        g.drawLine(cx+sn*inner,cy+cs*inner,cx+sn*outer,cy+cs*outer,
                   major?1.27f:0.76f);
    }

    // Real stacked physical layers: recessed chassis socket, machined brass
    // retaining collar, protruding cylindrical sidewall and a raised top.
    // All centres and light sources are fixed; the pointer alone rotates.
    const float lift=juce::jmax(1.3f,r*0.12f);
    g.setColour(shadow.withAlpha(0.50f));
    g.fillEllipse(cx-frame-4.4f,cy-frame+5.2f,2*(frame+4.4f),2*(frame+4.4f));
    g.setColour(juce::Colour(0xff020302));
    g.fillEllipse(cx-frame-2.3f,cy-frame-2.3f,2*(frame+2.3f),2*(frame+2.3f));

    // Stationary concave retaining ring: lit from top left, dark underneath.
    juce::ColourGradient machinedRim(bright.darker(0.14f),
                                     cx-frame*0.82f,cy-frame*0.95f,
                                     juce::Colour(0xff070707),
                                     cx+frame*0.85f,cy+frame*0.95f,false);
    machinedRim.addColour(0.22,brass.interpolatedWith(juce::Colour(0xff252525),0.58f));
    machinedRim.addColour(0.57,brass.darker(0.75f));
    g.setGradientFill(machinedRim);
    g.fillEllipse(cx-frame,cy-frame,2*frame,2*frame);
    g.setColour(juce::Colour(0xff0a0a08));
    g.fillEllipse(cx-frame+2.6f,cy-frame+2.6f,
                  2*(frame-2.6f),2*(frame-2.6f));
    g.setColour(bright.withAlpha(0.23f));
    g.drawEllipse(cx-frame+0.9f,cy-frame+0.9f,
                  2*(frame-0.9f),2*(frame-0.9f),0.85f);

    // Offset lower silhouette is the visible thickness of the grip barrel,
    // not a rotating texture or an independent off-axis knob centre.
    g.setColour(shadow.withAlpha(0.92f));
    g.fillEllipse(cx-grip-1.8f,cy-grip+lift+1.0f,
                  2*(grip+1.8f),2*(grip+1.8f));
    juce::ColourGradient sidewall(bright.darker(0.20f),
                                  cx-grip*0.85f,cy-grip*0.8f,
                                  juce::Colour(0xff060606),
                                  cx+grip,cy+grip,false);
    sidewall.addColour(0.29,brass.darker(0.53f));
    sidewall.addColour(0.70,brass.darker(0.88f));
    g.setGradientFill(sidewall);
    g.fillEllipse(cx-grip,cy-grip,2*grip,2*grip);
    g.setColour(bright.withAlpha(0.17f));
    g.drawEllipse(cx-grip+0.8f,cy-grip+0.8f,
                  2*(grip-0.8f),2*(grip-0.8f),0.85f);

    // Machining ridges have shadowed grooves and tiny illuminated flanks.
    // Their count scales with circumference to prevent a fuzzy gear effect.
    const int ridges=juce::jlimit(52,78,juce::roundToInt(2.0f*pi*grip/3.3f));
    for(int tooth=0;tooth<ridges;++tooth) {
        const float a=2.0f*pi*static_cast<float>(tooth)/static_cast<float>(ridges);
        const float sn=std::sin(a),cs=std::cos(a);
        const float d0=grip*0.845f,d1=grip*0.982f;
        const float exposure=juce::jmax(0.0f,-0.64f*sn-0.77f*cs);
        g.setColour(juce::Colour(0xff050605).withAlpha(0.73f));
        g.drawLine(cx+sn*d0,cy+cs*d0,cx+sn*d1,cy+cs*d1,1.20f);
        const float next=a+0.019f;
        g.setColour(juce::Colour(0xff777777).withAlpha(0.09f+0.20f*exposure));
        g.drawLine(cx+std::sin(next)*d0,cy+std::cos(next)*d0,
                   cx+std::sin(next)*d1,cy+std::cos(next)*d1,0.72f);
    }

    // Deep contact shadow and a stepped metal land separate cap from grip.
    g.setColour(shadow.withAlpha(0.90f));
    g.fillEllipse(cx-face-2.4f,cy-face-1.8f,
                  2*(face+2.4f),2*(face+2.4f));
    juce::ColourGradient capBezel(juce::Colour(0xffbb9c66),
                                  cx-face*0.95f,cy-face*0.95f,
                                  juce::Colour(0xff211a11),
                                  cx+face*0.82f,cy+face*0.92f,false);
    capBezel.addColour(0.29,juce::Colour(0xff705d3e));
    capBezel.addColour(0.72,juce::Colour(0xff342a1e));
    g.setGradientFill(capBezel);
    g.fillEllipse(cx-face-0.7f,cy-face-0.7f,
                  2*(face+0.7f),2*(face+0.7f));

    // The face is a stationary charcoal satin disc like the supplied
    // knob photo: a dark center, stronger graphite top/bottom radial grain.
    juce::ColourGradient crown(juce::Colour(0xff2c2b29),
                                cx-face*0.67f,cy-face*0.89f,
                                juce::Colour(0xff060606),
                                cx+face*0.70f,cy+face*0.89f,false);
    crown.addColour(0.19,juce::Colour(0xff202020));
    crown.addColour(0.48,juce::Colour(0xff0b0c0c));
    crown.addColour(0.78,juce::Colour(0xff171717));
    g.setGradientFill(crown);
    g.fillEllipse(cx-face+1.0f,cy-face+1.0f,
                  2*(face-1.0f),2*(face-1.0f));
    // Two feathered radial sheens based on the user's photo. The center
    // stays dark; thin adjacent rays build the brushed-metal reflection.
    for(int endIndex=0;endIndex<2;++endIndex) {
        const float direction=endIndex==0 ? 0.0f : pi;
        for(int ray=-15;ray<=15;++ray) {
            const float t=static_cast<float>(ray)/15.0f;
            const float a=direction+t*0.61f;
            const float alpha=(endIndex==0?0.19f:0.155f)
                              *std::pow(1.0f-std::abs(t),1.90f);
            juce::Path sheen;
            sheen.startNewSubPath(cx,cy);
            sheen.addCentredArc(cx,cy,face-2.0f,face-2.0f,0.0f,
                                a-0.021f,a+0.021f,false);
            sheen.closeSubPath();
            juce::ColourGradient radial(
                juce::Colour(0xffa3a09a).withAlpha(0.0f),cx,cy,
                juce::Colour(0xffa3a09a).withAlpha(alpha),
                cx,cy-face*0.92f,true);
            g.setGradientFill(radial);
            g.fillPath(sheen);
        }
    }
    juce::ColourGradient capLustre(
        juce::Colours::white.withAlpha(0.024f),
        cx+face*0.57f,cy-face*0.18f,
        juce::Colours::white.withAlpha(0.0f),
        cx-face*0.76f,cy+face*0.44f,false);
    g.setGradientFill(capLustre);
    g.fillEllipse(cx-face+2.0f,cy-face+2.0f,
                  2*(face-2.0f),2*(face-2.0f));
    for(int ring=0;ring<2;++ring) {
        const float rr=face*(0.47f+ring*0.29f);
        g.setColour((ring%2==0?juce::Colours::black:juce::Colours::white)
                    .withAlpha(ring%2==0?0.052f:0.010f));
        g.drawEllipse(cx-rr,cy-rr,rr*2,rr*2,0.48f);
    }
    // Small continuous machined arcs read as directional light, not decals.
    const auto arcAt=[&](float radius,float begin,float finish,
                         float lineWidth,juce::Colour colour) {
        juce::Path arc;
        arc.addCentredArc(cx,cy,radius,radius,0.0f,begin,finish,true);
        g.setColour(colour);
        g.strokePath(arc,juce::PathStrokeType(lineWidth));
    };
    arcAt(face-1.55f,-1.45f,-0.22f,1.15f,
          juce::Colour(0xff867b6a).withAlpha(0.29f));
    arcAt(face-2.2f,0.67f,2.54f,1.3f,
          juce::Colours::black.withAlpha(0.43f));
    arcAt(grip-0.9f,-1.47f,-0.17f,0.70f,
          juce::Colour(0xff746b60).withAlpha(0.21f));

    // The reference uses a slender ivory *line*, not the thick arrow tip.
    // Its angle is still exactly bound to the existing host-automated value.
    const float sn=std::sin(angle), cs=-std::cos(angle);
    const float d0=face*0.22f, d1=face*0.94f;
    const auto marker=juce::Line<float>(cx+sn*d0,cy+cs*d0,
                                       cx+sn*d1,cy+cs*d1);
    g.setColour(shadow.withAlpha(0.74f));
    g.drawLine(cx+sn*d0+0.7f,cy+cs*d0+1.0f,
               cx+sn*d1+0.7f,cy+cs*d1+1.0f,3.35f);
    g.setColour(juce::Colour(0xff9b8255));
    g.drawLine(marker,2.85f);
    g.setColour(pointerIvory);
    g.drawLine(marker,1.85f);
    // Two thin gold concentric edge catches match the supplied hardware
    // knob. This is the *knob only*: the graduation ticks are left intact.
    g.setColour(juce::Colour(0xffb9a17a).withAlpha(0.86f));
    g.drawEllipse(cx-face+0.2f,cy-face+0.2f,
                  2*(face-0.2f),2*(face-0.2f),1.08f);
    g.setColour(juce::Colour(0xff7d6745).withAlpha(0.78f));
    g.drawEllipse(cx-face+2.05f,cy-face+2.05f,
                  2*(face-2.05f),2*(face-2.05f),0.67f);

}

SkellyMasterAudioProcessorEditor::SkellyMasterAudioProcessorEditor(SkellyMasterAudioProcessor& p)
  : AudioProcessorEditor(&p), processor(p) {
    skin=loadSkin();
    lookAndFeel.setSkin(skin);
    setLookAndFeel(&lookAndFeel);
    skullHitTarget.setComponentID("skellcore-theme-skull");
    skullHitTarget.onClick=[this] { switchSkin(); };
    addAndMakeVisible(skullHitTarget);

    for (int i = 0; i < knobCount; ++i) {
        auto& s = knobs[static_cast<size_t>(i)];
        s.setComponentID(i==8 ? "utility-output" : i==9 ? "utility-ceiling" : i==10 ? "utility-clipper" : "primary");
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, i >= 8 ? 85 : 87, 27);
        s.setRotaryParameters(pi * 1.25f, pi * 2.75f, true);
        s.setMouseDragSensitivity(190);
        s.setVelocityBasedMode(false);
        s.setDoubleClickReturnValue(true, 0.0);
        s.setNumDecimalPlacesToDisplay(0);
        const bool db = i == 0 || i == 4 || i == 5 || i == 8 || i == 9;
        s.setTextValueSuffix(i==9 ? "" : db ? " dB" : " %");
        const juce::String sub = i < 8 ? subtitles[i] : (i == 8 ? "OUTPUT TRIM" : i == 9 ? "PEAK CEILING" : "CLIP DRIVE");
         s.setTooltip(i==9
            ? "TRUE-PEAK CEILING: 0 = -1.0 dBTP target; -3 = -3 dBTP, +3 = -0.1 dBTP. Deuce Match uses the 257-tap reconstruction guard with a 0.5/0.45/0.4 dB margin at 44.1/48/96 kHz and 32-sample lookahead; legacy factories retain sample-peak limiting. Drag, type, or double-click to reset."
            : i==2 ? "GLUE: factory range unchanged through 30%; stronger settings in new sessions use adaptive recovery and partial automatic makeup, capped at +3 dB combined with legacy Dynamics."
            : i==3 ? "WIDTH: 0% unchanged; 100% full adaptive multiband stereo separation. Center, bass and anti-phase protection. Legacy Width automation remains separate."
            : i==6 ? "SAUCE: factory tone unchanged through 20%; higher amounts add oversampled parallel even/odd harmonic color and dynamic headroom protection in new sessions. Older projects retain their original response."
            : i==10 ? "CLIP: 35% matches the supplied Soft Clip Pro 11% saturator/-1.2dB clip reference. Clipper sits BEFORE the limiter in new sessions. 4x standard oversampling (2x and 8x optional); stronger settings add saturation and a lower knee. Older states retain their original path."
            : juce::String(labels[i]) + " - " + sub +
              " | drag to adjust, double-click to reset, right-click for menu");
        addAndMakeVisible(s);
        attachments[static_cast<size_t>(i)] =
            std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                processor.parameters, panelId(i), s);
        // Explicit user knob/text changes must mark the selected factory
        // as modified *immediately*. The APVTS SliderAttachment callback
        // may still be queued when this message-thread hook fires; the
        // regular 30Hz timer remains the source of truth for host automation
        // and project restores. Never infer DSP state from UI on audio.
        s.onValueChange=[this,i] {
            refreshPresetDisplay();
            const int factory=processor.getFactoryPresetId();
            const float expected=panelValue(i,factory>=1 && factory<=13
                ? factoryValues[factory-1][i] : 0.0f);
            // APVTS attachments may synchronously initialize slider ranges
            // before the editor's neutral state has settled. A neutral ID0
            // does not represent an edited factory; the 30Hz timer handles
            // later custom neutral adjustments. Only existing *selected*
            // factories need immediate star feedback from this callback.
            if(cachedPresetName.isEmpty() && factory>=1 && factory<=6 &&
                std::abs(knobs[static_cast<size_t>(i)].getValue()-expected)>.01) {
                auto& properties=presetSelector.getProperties();
                if(!static_cast<bool>(properties.getWithDefault(
                        "skellMasterPresetModified",false))) {
                    properties.set("skellMasterPresetModified",true);
                    presetSelector.setSelectedId(0,juce::dontSendNotification);
                    presetSelector.repaint();
                    for(int c=0;c<presetSelector.getNumChildComponents();++c)
                        if(auto* child=presetSelector.getChildComponent(c))
                            child->repaint();
                }
            }
        };
    }
    bypass.setClickingTogglesState(true);
    bypass.setTooltip("Toggle the latency-aligned mastering bypass");
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "bypass", bypass);
    addAndMakeVisible(bypass);
    reset.setTooltip("Restore the default values of all mastering controls");
    reset.onClick = [this] { resetToDefaults(); };
    addAndMakeVisible(reset);

    // The small GR-module rectangle is now a working factory-preset selector.
    // Each selection writes actual APVTS parameters through host gestures.
    presetSelector.setComponentID("skell-master-preset");
    // Keep the whole 170x26 engraved bar (including the arrow) a single
    // ComboBox mouse target, even inside the FL Studio plugin wrapper.
    // The internal Label should not steal clicks or open an editor.
    presetSelector.setEditableText(false);
    presetSelector.setWantsKeyboardFocus(true);
    presetSelector.addItem(defaultPresetName,1);
    presetSelector.addItem("WARM MASTER",11);
    presetSelector.addItem("PUNCH MASTER",12);
    presetSelector.addItem("LOUD MASTER",13);
    presetSelector.addItem("SKELL MASTER",5);
    presetSelector.addItem("SKELL MASTER NO CLIP",10);
    displayedFactory=processor.getFactoryPresetId();
    presetSelector.setSelectedId(menuForFactory(processor.getFactoryPresetId()),
                                 juce::dontSendNotification);
    // ID 0 remains the old neutral state, not a changed factory ID.
    presetSelector.setTextWhenNothingSelected({});
    presetSelector.setJustificationType(juce::Justification::centred);
    presetSelector.setTooltip("Choose a factory or saved preset, save the current sound, or load from a file.");
    presetSelector.openMenu=[this]{ showPresetMenu(); };
    presetSelector.onChange=[this] {
        applyFactoryPreset(presetSelector.getSelectedId());
        refreshPresetDisplay();
    };
    addAndMakeVisible(presetSelector);
    for(int i=0;i<3;++i) {
        auto& button=qualityButtons[static_cast<size_t>(i)];
        const int factor=2<<i;
        button.setComponentID("skell-monitor-quality-"+juce::String(factor));
        button.onClick=[this,factor]{
            processor.requestOversampling(factor);
            refreshQualityDisplay();
        };
        addAndMakeVisible(button);
    }
    refreshQualityDisplay();
    fiveBandButton.setComponentID("skell-monitor-magic-toggle");
    fiveBandButton.setClickingTogglesState(true);
    fiveBandButton.setTooltip("SKELL MAGIC: optional five-band enhancement for Sauce and Drive above 20%. The new Dimensional Width is independent. Original factory sound remains protected.");
    fiveBandButton.setToggleState(processor.usesFiveBandEnhancement(),juce::dontSendNotification);
    fiveBandButton.onClick=[this]{
        processor.setFiveBandEnhancementEnabled(fiveBandButton.getToggleState());
        fiveBandButton.setButtonText(fiveBandButton.getToggleState()?"MAGIC ON":"MAGIC OFF");
        refreshPresetDisplay();
    };
    addChildComponent(fiveBandButton);
    const char* pageTips[]={"Stereo Dimension: output mid/side vectorscope",
        "Magic Analyzer: gold = latency-aligned input, green = output; five-band spectrum and enhancement switch",
        "Master Intelligence: momentary/short-term LUFS, gain reduction and correlation",
        "Signal Lens: live stereo waveform"};
    for(int i=0;i<4;++i) {
        auto& button=pageButtons[static_cast<size_t>(i)];
        button.setComponentID("skell-monitor-page-"+juce::String(i));
        button.setTooltip(pageTips[i]);
        button.onClick=[this,i]{ selectMonitorPage(i); };
        addAndMakeVisible(button);
    }
    double windowPower=0.;
    for(size_t i=0;i<monitorWindow.size();++i) {
        monitorWindow[i]=.5f-.5f*std::cos(2.f*pi*static_cast<float>(i)/static_cast<float>(monitorWindow.size()-1));
        windowPower+=static_cast<double>(monitorWindow[i])*monitorWindow[i];
    }
    monitorSpectrumNorm=1./(static_cast<double>(monitorWindow.size())*windowPower);
    selectMonitorPage(processor.getMonitorPage());
    for (int i=0;i<presetSelector.getNumChildComponents();++i)
        if (auto* label=dynamic_cast<juce::Label*>(
                presetSelector.getChildComponent(i)))
            label->setInterceptsMouseClicks(false,false);

    // These are genuine monitoring controls; none changes an exported mix.
    monitorButtons[0].setComponentID("skell-monitor-peak");
    monitorButtons[1].setComponentID("skell-monitor-true");
    monitorButtons[2].setComponentID("skell-monitor-clear");
    monitorButtons[0].setTooltip("PEAK: maximum sample peak since CLEAR, in dBFS. Needles show RMS.");
    monitorButtons[1].setTooltip("TRUE: maximum reconstructed output peak since CLEAR, in dBTP.");
    monitorButtons[2].setTooltip("CLEAR: reset displayed sample-peak and true-peak holds; audio stays untouched.");
    monitorButtons[0].setClickingTogglesState(true);
    monitorButtons[1].setClickingTogglesState(true);
    monitorButtons[0].setRadioGroupId(2301);
    monitorButtons[1].setRadioGroupId(2301);
    monitorButtons[1].setToggleState(true,juce::dontSendNotification);
    monitorButtons[0].onClick=[this] { monitorTruePeak=false; repaint(); };
    monitorButtons[1].onClick=[this] { monitorTruePeak=true; repaint(); };
    monitorButtons[2].onClick=[this] { clearMeterHolds(); };
    for(auto& button : monitorButtons)
        addAndMakeVisible(button);

    setResizable(true, true);
    setResizeLimits(620, 393, 1800, 1140);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(designW) / designH);
    setSize(702, 445);
    refreshPresetDisplay();
    editorReady=true;
    syncHostedVisibility();
}

void SkellyMasterAudioProcessorEditor::suspendVisuals() {
    stopTimer();
    if(monitorSession!=0) {
        processor.endMonitoring(monitorSession);
        monitorSession=0;
    }
    monitorValid=false;
    monitorIdleTicks=0;
}

void SkellyMasterAudioProcessorEditor::syncHostedVisibility() {
    if(closing || !editorReady) return;
    if(getPeer()!=nullptr) sawNativePeer=true;
    // Offscreen test/Quick4 editors have never had a native peer. They
    // deliberately retain their timer for deterministic detached captures.
    if(sawNativePeer && (!isShowing() || getPeer()==nullptr)) {
        suspendVisuals();
        // Parent-only hide/show doesn't always notify child components.
        // Poll only visibility while hidden; never run analysis or preset I/O.
        startTimerHz(4);
        return;
    }
    if(monitorSession==0) monitorSession=processor.beginMonitoring();
    if(getTimerInterval()!=33)startTimerHz(30);
}
void SkellyMasterAudioProcessorEditor::visibilityChanged() { syncHostedVisibility(); }
void SkellyMasterAudioProcessorEditor::parentHierarchyChanged() { syncHostedVisibility(); }

SkellyMasterAudioProcessorEditor::~SkellyMasterAudioProcessorEditor() {
    // Mark shutdown before cancelling anything: JUCE cancellation may
    // synchronously deliver a callback while SafePointer still resolves.
    closing=true;
    editorReady=false;
    suspendVisuals();
    presetSelector.openMenu={};
    presetSelector.onChange={};
    for(auto& knob:knobs) { knob.onValueChange={}; knob.onDragStart={}; knob.onDragEnd={}; }
    skullHitTarget.onClick={};
    bypass.onClick={};reset.onClick={};fiveBandButton.onClick={};
    for(auto& button:qualityButtons) button.onClick={};
    for(auto& button:monitorButtons) button.onClick={};
    for(auto& button:pageButtons) button.onClick={};
    if(presetMenuOpen) {
        presetMenuOpen=false;
        juce::PopupMenu::dismissAllActiveMenus();
    }
    presetChooserOpen=false;
    presetChooser.reset();
    for (auto& attachment : attachments) attachment.reset();
    bypassAttachment.reset();
    setLookAndFeel(nullptr);
}

skellcore::ui::SkullSkin SkellyMasterAudioProcessorEditor::loadSkin() {
    const auto file=juce::File::getSpecialLocation(
        juce::File::userApplicationDataDirectory)
        .getChildFile("SkellAudio").getChildFile("skellcore-skull-skin-v1.txt");
    return file.existsAsFile()
        ? skellcore::ui::skinFromIndex(file.loadFileAsString().trim().getIntValue())
        : skellcore::ui::SkullSkin::Ossuary;
}

void SkellyMasterAudioProcessorEditor::saveSkin(skellcore::ui::SkullSkin selected) {
    const auto file=juce::File::getSpecialLocation(
        juce::File::userApplicationDataDirectory)
        .getChildFile("SkellAudio").getChildFile("skellcore-skull-skin-v1.txt");
    if(file.getParentDirectory().createDirectory().wasOk())
        file.replaceWithText(juce::String(static_cast<int>(selected))+"\n");
}

void SkellyMasterAudioProcessorEditor::switchSkin() {
    // Purely UI/message-thread, never DSP. No new audio parameter or preset.
    skin=skellcore::ui::nextSkin(skin);
    lookAndFeel.setSkin(skin);
    saveSkin(skin);
    staticBackdrop=juce::Image(); // forces a correctly recoloured cached image
    repaint();
}

void SkellyMasterAudioProcessorEditor::resetToDefaults() {
    // RESET explicitly returns to the complete v8 DEFAULT, including the
    // non-automatable processing modes. Otherwise switching to LEGACY CLIP
    // and pressing RESET leaves a hidden legacy algorithm active when the
    // next CLIP knob edit is made. Simply loading an old host state does NOT
    // call RESET and retains that project's original sound.
    processor.setReferenceClipEnabled(true);
    processor.setChainOrderedClipEnabled(true);
    processor.setRefinedControlCurvesEnabled(true);
    processor.setReferenceCalibrationEnabled(true);
    processor.setEnhancedSauceEnabled(true);
    processor.setAnalogSauceEnabled(true);
    processor.setDepthWidthEnabled(true);
    processor.setEfficientDepthEnabled(true);
    processor.setAdaptiveCompressionEnabled(true);
    processor.setCompressionMakeupEnabled(true);
    processor.setImmersiveWidthEnabled(true);
    processor.setDimensionalWidthEnabled(true);
    processor.setFiveBandEnhancementEnabled(false);
    processor.clearUserPresetIdentity();
    presetSelector.setSelectedId(0,juce::dontSendNotification);
    processor.setFactoryPresetId(0);
    displayedFactory=0;
    for (const char* id : ids)
        if (auto* param = processor.parameters.getParameter(id)) {
            param->beginChangeGesture();
            param->setValueNotifyingHost(param->getDefaultValue());
            param->endChangeGesture();
        }
    for(const char* id : {"width", "spatialWidth"}) if (auto* param = processor.parameters.getParameter(id)) {
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->getDefaultValue());
        param->endChangeGesture();
    }
    if (auto* param = processor.parameters.getParameter("bypass")) {
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->getDefaultValue());
        param->endChangeGesture();
    }
    if (auto* param = processor.parameters.getParameter("deuceMatch")) {
        param->beginChangeGesture();
        param->setValueNotifyingHost(param->getDefaultValue());
        param->endChangeGesture();
    }
    refreshPresetDisplay();
}

void SkellyMasterAudioProcessorEditor::applyFactoryPreset(int presetId) {
    if(presetId<1 || presetId>13) return;
    if(presetId==5 || presetId>=10) processor.setReferenceCalibrationEnabled(true);
    processor.setEnhancedSauceEnabled(true);
    processor.setAnalogSauceEnabled(true);
    processor.setDepthWidthEnabled(true);
    processor.setEfficientDepthEnabled(true);
    processor.setAdaptiveCompressionEnabled(true);
    processor.setCompressionMakeupEnabled(true);
    processor.setImmersiveWidthEnabled(true);
    processor.setDimensionalWidthEnabled(true);
    processor.setFiveBandEnhancementEnabled(false);
    processor.clearUserPresetIdentity();
    if(presetId>=6) {
        // Fresh opt-in factory sounds use the 4x clip-before-L2 topology.
        // Never rewrite an older saved project merely by loading it.
        processor.setReferenceClipEnabled(true);
        processor.setChainOrderedClipEnabled(true);
    }
    if(presetId>=7)
        processor.setRefinedControlCurvesEnabled(true);
    // Ordered exactly as ids[]: Input, Drive, Glue, Dynamics, Lows, Highs,
    // Sauce, Transients, Output, Ceiling offset, Clip. The original four
    // presets keep their exact values; only SKELL MASTER enables Deuce Match.
    // That saved/automatable mode activates the tested 4x five-band color
    // stage, +2dB/5kHz post-limiter bell, and final 4x true-peak safety guard.
    // This is a measured first-pass sound hypothesis, not an exact null match;
    // the private full-length master WAVs remain out of GitHub.
    // Values above are shared with the read-only customization indicator.
    for(int i=0;i<knobCount;++i) {
        if(auto* p=processor.parameters.getParameter(ids[i])) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(factoryValues[presetId-1][i]));
            p->endChangeGesture();
        }
    }
    for(const char* id : {"width", "spatialWidth"}) if(auto* p=processor.parameters.getParameter(id)) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->getDefaultValue());
        p->endChangeGesture();
    }
    if(auto* p=processor.parameters.getParameter("deuceMatch")) {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1((presetId==5 || presetId==6 || presetId>=10) ? 1.0f : 0.0f));
        p->endChangeGesture();
    }
    processor.setFactoryPresetId(presetId);
    displayedFactory=presetId;
    refreshPresetDisplay();
}

void SkellyMasterAudioProcessorEditor::refreshPresetDisplay() {
    if(closing)return;
    const int factory=processor.getFactoryPresetId();
    const bool hasFactory=factory>=1 && factory<=13;
    bool modified=processor.usesFiveBandEnhancement() || (factory!=0 && menuForFactory(factory)==0) || ((factory==5 || factory>=10) && !processor.usesReferenceCalibration());
    for(int i=0;i<knobCount;++i) {
        const auto* raw=processor.parameters.getRawParameterValue(ids[i]);
        const float expected=hasFactory ? factoryValues[factory-1][i] : 0.0f;
        if(!raw || std::abs(raw->load(std::memory_order_relaxed)-expected)>0.01f) {
            modified=true;
            break;
        }
    }
    const auto* width=processor.parameters.getRawParameterValue("width");
    if(!width || std::abs(width->load(std::memory_order_relaxed)-100.0f)>0.01f) modified=true;
    const auto* spatial=processor.parameters.getRawParameterValue("spatialWidth");
    if(!spatial || std::abs(spatial->load(std::memory_order_relaxed))>0.01f) modified=true;
    const auto* deuce=processor.parameters.getRawParameterValue("deuceMatch");
    if(!deuce || (deuce->load(std::memory_order_relaxed)>=0.5f)!=(factory==5 || factory==6 || factory>=10))
        modified=true;
    if(factory>=6 && (!processor.usesReferenceClip() ||
                      !processor.usesChainOrderedClip()))
        modified=true;
    if(factory>=7 && !processor.usesRefinedControlCurves())
        modified=true;
    processor.tryGetUserPresetStatus(cachedPresetName,cachedPresetModified);
    const auto& userName=cachedPresetName;
    if(userName.isNotEmpty()) modified=cachedPresetModified;
    juce::String factoryTitle=factory==0 ? defaultPresetName : "CUSTOM";
    for(int index=0;index<presetSelector.getNumItems();++index)
        if(presetSelector.getItemId(index)==factory) {
            factoryTitle=presetSelector.getItemText(index);
            break;
        }
    const auto title=userName.isNotEmpty() ? userName : factoryTitle;
    auto& properties=presetSelector.getProperties();
    const bool titleChanged=properties.getWithDefault("skellMasterPresetTitle",{}).toString()!=title;
    if(titleChanged) properties.set("skellMasterPresetTitle",title);
    const bool previous=static_cast<bool>(properties.getWithDefault(
        "skellMasterPresetModified",false));
    if(previous!=modified || titleChanged) {
        properties.set("skellMasterPresetModified",modified);
        // Clearing the selection after an edit lets the same factory be chosen
        // again. ComboBox otherwise suppresses onChange for its selected item.
        presetSelector.setSelectedId(modified || userName.isNotEmpty() ? 0 : menuForFactory(factory),
                                     juce::dontSendNotification);
        presetSelector.repaint();
        for(int i=0;i<presetSelector.getNumChildComponents();++i)
            if(auto* child=presetSelector.getChildComponent(i)) child->repaint();
    }

}

void SkellyMasterAudioProcessorEditor::clearMeterHolds() {
    meterValues.fill(0.0f);
    peakHoldValues.fill(0.0f);
    peakHoldTicks.fill(0);
    displayedTruePeak=displayedSamplePeak=0.0f;
    lastPaintedTruePeak=lastPaintedSamplePeak=0.0f;
    processor.consumeTruePeak(); processor.consumePeakLeft(); processor.consumePeakRight();
    repaint();
}

void SkellyMasterAudioProcessorEditor::refreshQualityDisplay() {
    const int requested=processor.getRequestedOversampling();
    const int active=processor.getActiveOversampling();
    if(requested==lastQualityRequested && active==lastQualityActive)return;
    lastQualityRequested=requested;lastQualityActive=active;
    const bool pending=active!=0 && active!=requested;
    for(int i=0;i<3;++i) {
        const int factor=2<<i;
        auto& button=qualityButtons[static_cast<size_t>(i)];
        const auto label=juce::String(factor)+"x"+(pending && requested==factor?"*":"");
        if(button.getButtonText()!=label) button.setButtonText(label);
        if(button.getToggleState()!=(factor==requested))
            button.setToggleState(factor==requested,juce::dontSendNotification);
        const auto tip=juce::String(factor)+"x oversampling. Active: "+juce::String(active)+"x. Requested: "+juce::String(requested)+"x. Applies at next host audio prepare.";
        if(button.getTooltip()!=tip) button.setTooltip(tip);
    }
}
void SkellyMasterAudioProcessorEditor::timerCallback() {
    if(closing)return;
    if(getPeer()!=nullptr)sawNativePeer=true;
    if(sawNativePeer && (!isShowing() || getPeer()==nullptr)) {
        if(monitorSession!=0)syncHostedVisibility();
        return;
    }
    if(monitorSession==0)syncHostedVisibility();
    refreshQualityDisplay();
    if(fiveBandButton.getToggleState()!=processor.usesFiveBandEnhancement())
        fiveBandButton.setToggleState(processor.usesFiveBandEnhancement(),juce::dontSendNotification);
    const juce::String magicLabel=processor.usesFiveBandEnhancement()?"MAGIC ON":"MAGIC OFF";
    if(fiveBandButton.getButtonText()!=magicLabel)fiveBandButton.setButtonText(magicLabel);
    refreshMonitorSnapshot();
    // A host may restore state while the editor is already open. Keep the
    // non-automatable factory label synchronized without reapplying DSP values.
    const int restoredPreset=processor.getFactoryPresetId();
    // ComboBox delivers onChange asynchronously. Do not replace a pending
    // user selection just because the processor still holds the previous ID.
    if(restoredPreset!=displayedFactory && !presetMenuOpen && !presetSelector.isPopupActive()) {
        displayedFactory=restoredPreset;
        presetSelector.setSelectedId(menuForFactory(restoredPreset),juce::dontSendNotification);
    }
    refreshPresetDisplay();
    const std::array<float, 2> peaks {processor.consumePeakLeft(), processor.consumePeakRight()};
    const std::array<float, 2> rms {processor.consumeRmsLeft(),processor.consumeRmsRight()};
    for (size_t channel = 0; channel < meterValues.size(); ++channel) {
        meterValues[channel] += (rms[channel]-meterValues[channel])*(rms[channel]>meterValues[channel] ? .32f : .18f);
        if (peaks[channel] > peakHoldValues[channel]) {
            peakHoldValues[channel] = peaks[channel];
            peakHoldTicks[channel] = 45; // 1.5 second hold at 30 Hz
        } else if (peakHoldTicks[channel] > 0) {
            --peakHoldTicks[channel];
        } else {
            peakHoldValues[channel] *= 0.975f; // gentle peak cursor fall
        }
    }
    const float gr=processor.consumeMaxReduction();
    displayedReduction+=(gr-displayedReduction)*(gr>displayedReduction ? .26f : .12f);
    if(displayedReduction<.015f) displayedReduction=0.f;
    displayedTruePeak = juce::jmax(processor.consumeTruePeak(), displayedTruePeak);
    displayedSamplePeak=juce::jmax(displayedSamplePeak,juce::jmax(peaks[0],peaks[1]));
    const bool bypassed = bypass.getToggleState();

    // Meter graphics are relatively expensive at a compact size. While the
    // DAW is stopped, the timer should not repaint the whole bridge 30x/s.
    const bool metersChanged = [&] {
        if (std::abs(displayedReduction - lastPaintedReduction) >= 0.025f
            || (lastPaintedReduction > 0.015f && displayedReduction <= 0.015f))
            return true;
        for (size_t i=0;i<meterValues.size();++i)
            if (std::abs(meterValues[i]-lastPaintedMeterValues[i]) >= 0.0001f
                || std::abs(peakHoldValues[i]-lastPaintedPeakHoldValues[i]) >= 0.0001f)
                return true;
        return false;
    }();

    const float sx = static_cast<float>(getWidth()) / designW;
    const float sy = static_cast<float>(getHeight()) / designH;
    const auto dirty = [this, sx, sy](int x, int y, int w, int h) {
        repaint(juce::roundToInt(x * sx), juce::roundToInt(y * sy),
                juce::roundToInt(w * sx) + 2, juce::roundToInt(h * sy) + 2);
    };
    if (metersChanged) {
        // Accumulate sub-threshold movement between paints rather than
        // freezing GR text or the VU cursor at a stale low value.
        lastPaintedMeterValues = meterValues;
        lastPaintedPeakHoldValues = peakHoldValues;
        lastPaintedReduction = displayedReduction;
        dirty(270, 105, 901, 177);
    }
    // The live glass display changes only on meaningful metering movement.
    if(std::abs(displayedTruePeak-lastPaintedTruePeak) >= 0.002f || std::abs(displayedSamplePeak-lastPaintedSamplePeak)>=.002f) {
        lastPaintedTruePeak=displayedTruePeak; lastPaintedSamplePeak=displayedSamplePeak;
        dirty(64,245,185,35);
    }
    if (bypassed != lastDisplayedBypass) {
        lastDisplayedBypass = bypassed;
        dirty(173, 251, 83, 22);
    }
}

void SkellyMasterAudioProcessorEditor::drawScrew(juce::Graphics& g,float x,float y) const {
    hw::screw(g,x,y,0.86f);
}

void SkellyMasterAudioProcessorEditor::drawMeter(
    juce::Graphics& g, juce::Rectangle<float> r, float value,
    float heldValue, const juce::String& name, bool staticOnly) const {
    juce::Graphics::ScopedSaveState save(g);
    g.addTransform(juce::AffineTransform::scale(
        r.getWidth()/310.0f,r.getHeight()/156.0f).translated(r.getX(),r.getY()));
    if(staticOnly) {
    hw::plate(g,{0,0,310,156},false,0x52b4u,9.0f,0.24f);
    for(float xx : {11.5f,298.5f})
        for(float yy : {12.0f,144.0f}) hw::screw(g,xx,yy,0.89f);
    g.setColour(juce::Colour(0xff040404));
    g.fillRoundedRectangle(16,23,278,120,29.0f);
    font(g,14,true);g.setColour(hw::parchment);
    text(g,name,40,5,230,18);

    // Needle-free meter face: static lens, scale and skull cached at 2x.
    // Unlike the previous JPEG, this has NO baked needle or ghost shadow.
    // Real signal/peak-hold needles are the only moving pieces.
    static const juce::Image cleanFace=[] {
        juce::Image image(juce::Image::ARGB,620,312,true);
        juce::Graphics f(image);
        f.addTransform(juce::AffineTransform::scale(2.0f));
        juce::ColourGradient paper(juce::Colour(0xfff9f9f4),155,27,
                                   juce::Colour(0xffc7c5be),155,143,false);
        paper.addColour(0.42,juce::Colour(0xfff4f3ec));
        paper.addColour(0.81,juce::Colour(0xffe4e1d9));
        f.setGradientFill(paper);
        f.fillRoundedRectangle(19.0f,26.0f,272.0f,113.0f,27.0f);
        // Subtle deterministic paper patina, independent of meter refresh.
        for(int i=0;i<500;++i) {
            const auto seed=hw::noise(static_cast<uint32_t>(i*2677+0x789bu));
            const float px=24.0f+(seed%12037u)/12037.0f*261.0f;
            const float py=29.0f+((seed>>12)%12011u)/12011.0f*105.0f;
            if(px>21.0f && px<288.0f) {
                f.setColour(juce::Colour(0xff6c6256).withAlpha(0.04f));
                f.fillEllipse(px,py,0.4f,0.4f);
            }
        }
        constexpr float cx=155.0f,cy=141.0f,rad=111.0f;
        const auto angle=[](float p) { return (-157.0f+134.0f*p)*pi/180.0f; };
        juce::Path scaleArc;
        for(int i=0;i<=100;++i) {
            const float a=angle(i/100.0f);
            const float px=cx+std::cos(a)*rad, py=cy+std::sin(a)*rad;
            if(i==0) scaleArc.startNewSubPath(px,py);
            else scaleArc.lineTo(px,py);
        }
        f.setColour(juce::Colour(0xff3c362d));
        f.strokePath(scaleArc,juce::PathStrokeType(1.45f));
        for(int tick=0;tick<=30;++tick) {
            const float a=angle(tick/30.0f);
            const float ux=std::cos(a),uy=std::sin(a);
            const float outer=rad+1.5f;
            const float inner=rad-(tick%5==0?11.5f:5.6f);
            f.setColour(juce::Colour(0xff41382d));
            f.drawLine(cx+ux*inner,cy+uy*inner,
                       cx+ux*outer,cy+uy*outer,
                       tick%5==0?1.25f:0.65f);
        }
        // Fixed red OVERLOAD scale is a printed *zone*. The moving red
        // indicator is rendered separately from live audio below.
        juce::Path danger;
        for(int i=0;i<=36;++i) {
            const float a=angle((47.0f/48.0f)+i*((1.0f/48.0f)/36.0f));
            const float px=cx+std::cos(a)*rad,py=cy+std::sin(a)*rad;
            if(i==0)danger.startNewSubPath(px,py);
            else danger.lineTo(px,py);
        }
        f.setColour(juce::Colour(0xffb1281a));
        f.strokePath(danger,juce::PathStrokeType(3.4f,
                                               juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
        font(f,11,true);
        f.setColour(juce::Colour(0xff28241f));
        text(f,"-48",25,94,36,14);
        text(f,"-36",45,71,41,15);
        text(f,"-24",100,48,40,15);
        text(f,"-12",171,48,40,15);
        text(f,"-6",225,72,31,15);
        text(f,"0",266,93,19,15);
        skelly::ui::drawStarSkull(f,{142,80,26,23},0.75f,
                                  juce::Colour(0xff392e22));
        font(f,8,true);f.setColour(juce::Colour(0xff342b1f));
        text(f,"SKELLY",126,105,58,11);
        f.setColour(juce::Colour(0xff29251e).withAlpha(0.55f));
        f.drawRoundedRectangle(juce::Rectangle<float>(19,26,272,113),27.0f,1.8f);
        return image;
    }();
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    g.drawImage(cleanFace,19.0f,24.0f,272.0f,119.0f,
                38,48,544,238);
    juce::ColourGradient reflection(juce::Colours::white.withAlpha(0.15f),
                                     155.0f,27.0f,
                                     juce::Colours::white.withAlpha(0.0f),
                                     155.0f,73.0f,false);
    g.setGradientFill(reflection);
    g.fillRoundedRectangle(24.0f,28.0f,262.0f,42.0f,18.0f);

    return;
    }
    constexpr float pivotX=155.0f,pivotY=141.0f,radius=111.0f;
    const float normalized=normalizedPeak(value);
    const float a=(-157.0f+134.0f*normalized)*pi/180.0f;
    const float ux=std::cos(a),uy=std::sin(a),nx=-uy,ny=ux;
    const float tipX=pivotX+ux*radius*0.965f;
    const float tipY=pivotY+uy*radius*0.965f;
    {
        juce::Graphics::ScopedSaveState needleClip(g);
        g.reduceClipRegion(juce::Rectangle<int>(20,30,271,106));
    // Red arc *illumination* and peak marker follow audio as it approaches 0.
    if(normalized>(47.0f/48.0f)) {
        juce::Path activeDanger;
        const int steps=juce::jmax(2,juce::roundToInt((normalized-(47.0f/48.0f))*96.0f));
        for(int i=0;i<=steps;++i) {
            const float t=(47.0f/48.0f)+(normalized-(47.0f/48.0f))*i/static_cast<float>(steps);
            const float aa=(-157.0f+134.0f*t)*pi/180.0f;
            const float px=pivotX+std::cos(aa)*(radius+1.5f);
            const float py=pivotY+std::sin(aa)*(radius+1.5f);
            if(i==0)activeDanger.startNewSubPath(px,py);
            else activeDanger.lineTo(px,py);
        }
        g.setColour(juce::Colour(0xffff493a).withAlpha(0.92f));
        g.strokePath(activeDanger,juce::PathStrokeType(3.0f));
    }
    // A single tapered, centered mechanical needle that reacts to the
    // actual output channel. No photo pointer remains underneath it.
    juce::Path needle;
    needle.startNewSubPath(pivotX+nx*2.4f,pivotY+ny*2.4f);
    needle.lineTo(tipX+nx*0.28f,tipY+ny*0.28f);
    needle.lineTo(tipX-nx*0.28f,tipY-ny*0.28f);
    needle.lineTo(pivotX-nx*2.4f,pivotY-ny*2.4f);
    needle.closeSubPath();
    g.setColour(juce::Colours::black.withAlpha(0.42f));
    g.fillPath(needle,juce::AffineTransform::translation(1.2f,1.5f));
    g.setColour(normalized>(47.0f/48.0f) ? juce::Colour(0xff9d2218)
                                  : juce::Colour(0xff342618));
    g.fillPath(needle);
    g.setColour(normalized>(47.0f/48.0f) ? juce::Colour(0xffff5743)
                                  : hw::brass);
    g.drawLine(pivotX+nx*.32f,pivotY+ny*.32f,
               tipX+nx*.18f,tipY+ny*.18f,0.65f);
    if(heldValue>0.0001f) {
        const float ah=(-157.0f+134.0f*normalizedPeak(heldValue))*pi/180.0f;
        const float hx=pivotX+std::cos(ah)*radius;
        const float hy=pivotY+std::sin(ah)*radius;
        g.setColour(normalizedPeak(heldValue)>(47.0f/48.0f)
            ? juce::Colour(0xffff5134) : hw::gold);
        g.fillEllipse(hx-2.3f,hy-2.3f,4.6f,4.6f);
    }

    }
    // Pivot and live INTEGER dBFS readout hide the needle origin.
    g.setColour(juce::Colours::black.withAlpha(0.74f));
    g.fillRoundedRectangle(101,126,108,24,6.0f);
    juce::ColourGradient bronze(hw::brass,103,126,
                                juce::Colour(0xff42321d),207,149,false);
    g.setGradientFill(bronze);
    g.fillRoundedRectangle(106,127,98,22,5.0f);
    g.setColour(juce::Colour(0xff17160f));
    g.fillRoundedRectangle(109,129,92,18,4.0f);
    font(g,12,true);g.setColour(readoutWhite);
    text(g,juce::String(peakDb(value),1)+" RMS",
         108,128,94,19);
    hw::screw(g,107,137,0.53f);
    hw::screw(g,203,137,0.53f);
    // Glass curvature sits IN FRONT of the mechanical needle and scale.
    // It never draws a second permanent needle or fake audio indication.
    juce::ColourGradient lensLight(
        juce::Colours::white.withAlpha(0.13f),34.0f,30.0f,
        juce::Colours::white.withAlpha(0.0f),115.0f,77.0f,false);
    g.setGradientFill(lensLight);
    g.fillRoundedRectangle(27.0f,31.0f,246.0f,26.0f,13.0f);
    g.setColour(juce::Colours::white.withAlpha(0.20f));
    g.drawLine(42.0f,29.5f,268.0f,29.5f,0.8f);
    g.setColour(juce::Colours::black.withAlpha(0.44f));
    g.drawRoundedRectangle(juce::Rectangle<float>(18.3f,23.2f,273.4f,119.7f),
                           27.0f,2.3f);
}

void SkellyMasterAudioProcessorEditor::selectMonitorPage(int page) {
    if(closing)return;
    monitorPage=juce::jlimit(0,3,page);
    processor.setMonitorPage(monitorPage);
    for(int i=0;i<4;++i)pageButtons[static_cast<size_t>(i)].setToggleState(i==monitorPage,juce::dontSendNotification);
    fiveBandButton.setVisible(monitorPage==1);
    if(monitorValid) {
        if(monitorPage==1)computeMonitorSpectrum();
        else if(monitorPage==0 || monitorPage==2)
            monitorCorrelation=static_cast<float>(skelly::MonitorCapture::correlation(*monitorFrame));
    }
    repaint();
}

void SkellyMasterAudioProcessorEditor::refreshMonitorSnapshot() {
    if(closing || monitorSession==0)return;
    const bool received=processor.consumeMonitorSnapshot(*monitorFrame);
    if(received && monitorFrame->epoch==monitorSession) {
        monitorValid=true;monitorIdleTicks=0;
        if(monitorPage==1)computeMonitorSpectrum();
        else if(monitorPage==0 || monitorPage==2)
            monitorCorrelation=static_cast<float>(skelly::MonitorCapture::correlation(*monitorFrame));
    } else {
        if(monitorIdleTicks<12)++monitorIdleTicks;
        if(monitorIdleTicks==12 && monitorValid)monitorValid=false;
        else if(!received)return;
    }
    const float sx=getWidth()/1200.f,sy=getHeight()/760.f;
    repaint(juce::roundToInt(973*sx),juce::roundToInt(145*sy),
            juce::roundToInt(179*sx)+2,juce::roundToInt(65*sy)+2);
}

void SkellyMasterAudioProcessorEditor::computeMonitorSpectrum() {
    using Samples=std::array<float,skelly::MonitorCapture::frames>;
    constexpr size_t n=skelly::MonitorCapture::frames;
    // Bin assignment depends only on host rate, never on the audio or page.
    // Preserve the exact former band edges and FFT power normalization.
    if(monitorSpectrumRate!=monitorFrame->rate) {
        monitorSpectrumRate=monitorFrame->rate;
        for(size_t i=0;i<n/2;++i) {
            const double hz=monitorSpectrumRate*i/n;
            monitorBandByBin[i]=hz<20. || hz>20000. ? -1 :
                hz<90.?0:hz<500.?1:hz<2600.?2:hz<9300.?3:4;
        }
    }
    const auto measure=[this](const Samples& l,const Samples& r,
                             std::array<float,5>& destination) {
        constexpr size_t n=skelly::MonitorCapture::frames;
        std::array<double,5> power{};
        for(const auto* channel:{&l,&r}) {
            // The input half is completely overwritten below.
            std::fill(monitorFFTData.begin()+n,monitorFFTData.end(),0.f);
            for(size_t i=0;i<n;++i)monitorFFTData[i]=(*channel)[i]*monitorWindow[i];
            monitorFFT.performFrequencyOnlyForwardTransform(monitorFFTData.data(),true);
            for(size_t i=1;i<n/2;++i) {
                const int band=monitorBandByBin[i];
                if(band<0)continue;
                const double x=monitorFFTData[i];
                power[static_cast<size_t>(band)]+=x*x*monitorSpectrumNorm;
            }
        }
        for(size_t i=0;i<5;++i)destination[i]=static_cast<float>(std::clamp((10.*std::log10(std::max(1.e-12,power[i]))+60.)/60.,0.,1.));
    };
    measure(monitorFrame->inL,monitorFrame->inR,inputSpectrum);
    measure(monitorFrame->outL,monitorFrame->outR,outputSpectrum);
}

void SkellyMasterAudioProcessorEditor::drawMonitor(juce::Graphics& g, bool staticOnly) const {
    if(staticOnly) {
        hw::plate(g,{953,108,216,170},false,0x300ad5u,9.0f,0.34f);
        for(float xx:{965.f,1157.f})for(float yy:{120.f,265.f})hw::screw(g,xx,yy,0.85f);
        hw::glassWindow(g,{975,146,175,64},7.f);
        font(g,11,true);g.setColour(hw::parchment);
        text(g,"PRESET",975,209,175,17,juce::Justification::centred);
        g.setColour(hardwareAccent(skin).withAlpha(.57f));
        g.fillRoundedRectangle(1036.f,226.f,53.f,.9f,.45f);
        return;
    }
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(980,149,165,57);
    const auto glow=juce::Colour(0xffa6eab0);
    const auto grid=juce::Colour(0xff4b8052);
    const auto label=juce::Colour(0xffc0c9ab);
    if(monitorPage==0) {
        const float cx=1062.f,cy=177.f,rad=24.f;
        g.setColour(grid.withAlpha(.55f));
        g.drawEllipse(cx-rad,cy-rad,2*rad,2*rad,.75f);
        g.drawLine(cx-rad,cy,cx+rad,cy,.6f);
        g.drawLine(cx,cy-rad,cx,cy+rad,.6f);
        g.drawLine(cx-rad*.707f,cy-rad*.707f,cx+rad*.707f,cy+rad*.707f,.5f);
        g.drawLine(cx-rad*.707f,cy+rad*.707f,cx+rad*.707f,cy-rad*.707f,.5f);
        if(monitorValid) {
            juce::Path trace;
            bool first=true;
            for(size_t i=skelly::MonitorCapture::frames-512;i<skelly::MonitorCapture::frames;i+=2) {
                const float l=monitorFrame->outL[i],r=monitorFrame->outR[i];
                const float x=cx+rad*std::clamp((l-r)*.5f,-1.f,1.f);
                const float y=cy-rad*std::clamp((l+r)*.5f,-1.f,1.f);
                if(first){trace.startNewSubPath(x,y);first=false;}else trace.lineTo(x,y);
            }
            g.setColour(glow.withAlpha(.8f));g.strokePath(trace,juce::PathStrokeType(.8f));
        }
        font(g,10,true);g.setColour(label);
        text(g,"M",986,152,38,14);
        text(g,"S",1105,152,37,14);
        text(g,monitorValid?juce::String(monitorCorrelation,2):"--",1092,187,51,15);
    } else if(monitorPage==1) {
        const char* bands[]={"SUB","LOW","MID","HI","AIR"};
        for(size_t i=0;i<5;++i) {
            const float x=985.f+static_cast<float>(i)*32.f;
            g.setColour(grid.withAlpha(.30f));g.fillRoundedRectangle(x,152.f,28.f,28.f,2.f);
            if(monitorValid) {
                const float out=28.f*outputSpectrum[i],in=28.f*inputSpectrum[i];
                g.setColour(glow.withAlpha(.88f));g.fillRoundedRectangle(x+13.f,180.f-out,10.f,out,1.f);
                g.setColour(hw::gold.withAlpha(.85f));g.fillRoundedRectangle(x+3.f,180.f-in,8.f,in,1.f);
            }
            font(g,9,true);g.setColour(label);text(g,bands[i],static_cast<int>(x),180,28,10);
        }
    } else if(monitorPage==2) {
        font(g,11,true);g.setColour(label);
        text(g,"M LUFS",982,151,69,15,juce::Justification::centredLeft);
        text(g,"S LUFS",1066,151,77,15,juce::Justification::centredLeft);
        g.setColour(glow);font(g,15,true);
        text(g,monitorValid?juce::String(processor.getMomentaryLufs(),1):"--",982,165,75,19);
        text(g,monitorValid?juce::String(processor.getShortTermLufs(),1):"--",1066,165,77,19);
        font(g,10,true);g.setColour(label);
        text(g,"GR "+juce::String(displayedReduction,1)+" dB",983,187,80,15);
        text(g,monitorValid?"COR "+juce::String(monitorCorrelation,2):"COR --",1065,187,78,15);
    } else {
        for(float y:{163.f,192.f}) {
            g.setColour(grid.withAlpha(.4f));g.drawHorizontalLine(static_cast<int>(y),984.f,1140.f);
        }
        if(monitorValid)for(int channel=0;channel<2;++channel) {
            const auto& samples=channel==0?monitorFrame->outL:monitorFrame->outR;
            const float centre=channel==0?163.f:192.f;
            g.setColour(channel==0?glow:hw::gold);
            for(int col=0;col<153;++col) {
                const size_t begin=skelly::MonitorCapture::frames-1224+static_cast<size_t>(col)*8;
                const auto bounds=std::minmax_element(samples.begin()+begin,samples.begin()+begin+8);
                const float top=centre-11.f*std::clamp(*bounds.second,-1.f,1.f);
                const float bottom=centre-11.f*std::clamp(*bounds.first,-1.f,1.f);
                g.drawVerticalLine(985+col,top,std::max(top+.6f,bottom));
            }
        }
    }
}

void SkellyMasterAudioProcessorEditor::paintStatic(juce::Graphics& g) {
    g.setColour(juce::Colour(0xff030503));
    g.fillRect(0,0,designW,designH);
    // Darker, torn iron chassis and rubbed brass edge. Only its painted
    // background receives a theme wash; physical trim stays unchanged.
    hw::plate(g,{3,3,1194,754},false,0x310570u,14.0f,1.62f,
              skin==skellcore::ui::SkullSkin::Ossuary);
    if (skin!=skellcore::ui::SkullSkin::Ossuary)
        themeInset(g,{3,3,1194,754},skin,false);
    g.setColour(hw::brass.withAlpha(0.26f));
    g.drawRoundedRectangle(juce::Rectangle<float>(8,8,1184,744),12.0f,1.0f);

    // Nameplate and skulls are separate transparent photographic resources,
    // drawn once into the existing editor faceplate cache, never per meter tick.
    hw::plate(g,{405,7,391,73},true,0x001ab3u,10.0f,1.19f);
   #if SKELLY_MASTER_HEADER_ASSETS
    static const juce::Image photoHeader = juce::ImageFileFormat::loadFrom(
        BinaryData::header_nameplate_green_blank_png,
        static_cast<size_t>(BinaryData::header_nameplate_green_blank_pngSize));
    g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
    if (photoHeader.isValid())
        g.drawImage(photoHeader,405.0f,7.0f,391.0f,73.0f,
                    0,0,photoHeader.getWidth(),photoHeader.getHeight());
    else
   #endif
    {
        for(float x : {417.0f,784.0f})
            for(float y : {21.0f,66.0f}) hw::screw(g,x,y,0.83f);
    }
    // The first of precisely two skin-coloured inserts: header nameplate.
    // Tint after the photographic enamel but BEFORE the unchanged lettering.
    themeInset(g,{405,7,391,73},skin,true);
    // Mastering hardware uses the new machined medallion consistently.
    // One selectable left logo, no old star-eyes and no right skull.
    skelly::ui::drawMachinedSkull(g,{57,10,82,72},0.98f,hw::gold);
    font(g,31,true);g.setColour(hw::gold);
    text(g,"SKELLY",145,15,185,38,juce::Justification::centredLeft);
    font(g,16,true);g.setColour(hw::parchment);
    text(g,"AUDIO LABS",149,55,172,23,juce::Justification::centredLeft);
    hw::divider(g,342,17,342,78);
    font(g,36,true);g.setColour(hw::gold);
    text(g,"SKELLY MASTER",428,11,347,43);
    font(g,14,true);g.setColour(hw::parchment);
    text(g,"STEREO MASTERING SUITE  /  M-01",422,53,359,22);
    hw::divider(g,861,18,861,76);
    // BYPASS and RESET are real interactive controls in the header.
    // No baked labels or permanent graphics beneath their hitboxes.
    // The skull on the right was removed; left skull alone changes skin.

    // Engraved meter bridge with a separate stamped status panel.
    hw::plate(g,{37,94,1126,200},false,0x33c8a7u,12.0f,1.22f,
              skin==skellcore::ui::SkullSkin::Ossuary);
    if (skin!=skellcore::ui::SkullSkin::Ossuary)
        themeInset(g,{37,94,1126,200},skin,false);
    hw::plate(g,{48,109,213,176},false,0x641b4fu,9.0f,0.82f);
    for(float x : {60.0f,249.0f})
        for(float y : {121.0f,273.0f}) hw::screw(g,x,y,0.88f);
    font(g,18,true);g.setColour(hw::gold);
    text(g,"OVERSAMPLING",61,123,189,19);
    font(g,11,true);g.setColour(hw::parchment);
    text(g,"ECO     /     STANDARD     /     HIGH",61,172,189,14);
    hw::divider(g,63,191,247,191);
    font(g,13,true);g.setColour(hw::gold);
    text(g,"OUTPUT MONITOR",65,193,178,18);
    // The dedicated monitor is passive: no audio processing changes.
    // Leave a visible clearance around the lower panel mounting screws.
    hw::glassWindow(g,{70,247,169,30},5.0f);

    // Modular lower rack: same genuine APVTS controls as previous build.
    hw::plate(g,{37,298,1126,356},false,0x8b113au,12.0f,1.57f,
              skin==skellcore::ui::SkullSkin::Ossuary);
    if (skin!=skellcore::ui::SkullSkin::Ossuary)
        themeInset(g,{37,298,1126,356},skin,false);
    for(float x : {51.0f,1149.0f})
        for(float y : {310.0f,641.0f}) hw::screw(g,x,y,0.90f);
    hw::divider(g,64,480,1138,480);
    for(int col=1;col<4;++col) {
        const float x=34.0f+col*283.0f;
        hw::divider(g,x,321,x,463);
        hw::divider(g,x,492,x,637);
    }
    for(int i=0;i<8;++i) {
        const int row=i/4,col=i%4;
        const float cellX=34.0f+283.0f*col;
        const float rowY=row?485.0f:315.0f;
        font(g,19,true);g.setColour(hw::gold);
        text(g,labels[i],cellX+13,rowY+123,178,24);
        font(g,14,true);g.setColour(hw::parchment);
        text(g,subtitles[i],cellX+9,rowY+148,194,16);
    }

    // Emerald (not red) heavy lacquer utility deck.
    hw::plate(g,{13,673,1174,80},true,0x731ac4u,9.0f,1.34f);
    // Second and final skin-coloured enamel insert: lower utility panel.
    themeInset(g,{13,673,1174,80},skin,true);
    for(float x : {29.0f,1172.0f})
        for(float y : {685.0f,741.0f}) hw::screw(g,x,y,0.90f);
    hw::divider(g,267,685,267,744);
    hw::divider(g,553,685,553,744);
    hw::divider(g,850,685,850,744);
    hw::divider(g,1121,685,1121,744);
    // Restore the approved utility geometry exactly. The vacated left
    // compartment is a quiet engraved identification plate, not a control.
    font(g,16,true);g.setColour(hw::gold);
    text(g,"MASTER BUS",48,689,205,23,juce::Justification::centred);
    font(g,12,true);g.setColour(hw::parchment.withAlpha(.76f));
    text(g,"STEREO PROCESSOR",48,718,205,17,juce::Justification::centred);
    font(g,14,true);g.setColour(hw::gold);
    text(g,"CLIP",294,710,85,21,juce::Justification::centredLeft);
    font(g,15,true);g.setColour(hw::gold);
    text(g,"OUTPUT",566,710,84,21,juce::Justification::centredLeft);
    text(g,"CEILING",852,710,88,21,juce::Justification::centredLeft);
    font(g,16,true);g.setColour(hw::gold);
    text(g,"M-01",1125,705,41,24);

    // Cache all expensive meter hardware and inactive GR glass once.
    drawMeter(g,{275,112,325,159},0.f,0.f,"OUTPUT L / RMS",true);
    drawMeter(g,{612,112,325,159},0.f,0.f,"OUTPUT R / RMS",true);
    drawMonitor(g,true);
    // Clean uninterrupted rack edges: removable side handles intentionally
    // omitted at the user's request. Keep the two corner mounting screws.
    for(float x : {25.0f,1176.0f})
       hw::screw(g,x,24.0f,0.75f);
}

void SkellyMasterAudioProcessorEditor::paint(juce::Graphics& g) {
    juce::Graphics::ScopedSaveState save(g);
    g.addTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / designW,
                                                static_cast<float>(getHeight()) / designH));

    // Scale decorative cache to the actual display resolution, not a fixed
    // 2400x1520 allocation per instance. Quantize to 128px steps to avoid
    // repeated reallocations while the user drags a resize corner.
    // The compact default now uses about 77% less backdrop memory while
    // preserving >1.5 source pixels per displayed pixel.
    const int desiredW = juce::roundToInt(static_cast<float>(getWidth()) * 1.5f);
    const int rasterW = juce::jlimit(960, 2400, ((desiredW + 127) / 128) * 128);
    const int rasterH = juce::roundToInt(static_cast<float>(rasterW) * designH / designW);
    if (staticBackdrop.isNull() || staticBackdrop.getWidth() != rasterW
        || staticBackdrop.getHeight() != rasterH) {
        juce::Image updated(juce::Image::ARGB, rasterW, rasterH, true);
        {
            juce::Graphics cached(updated);
            cached.addTransform(juce::AffineTransform::scale(
                static_cast<float>(rasterW) / designW,
                static_cast<float>(rasterH) / designH));
            paintStatic(cached);
        }
        staticBackdrop = std::move(updated);
    }
    g.drawImage(staticBackdrop, 0, 0, designW, designH,
                0, 0, rasterW, rasterH);

    drawMeter(g,{275,112,325,159},meterValues[0],peakHoldValues[0],"OUTPUT L / RMS");
    drawMeter(g,{612,112,325,159},meterValues[1],peakHoldValues[1],"OUTPUT R / RMS");
    drawMonitor(g);

    // Readout is separate from artwork and continuously uses actual DSP data.
    // -80 dB is a visual noise-floor marker rather than fabricated activity.
    const float observed=monitorTruePeak ? displayedTruePeak
        : displayedSamplePeak;
    const float db=juce::Decibels::gainToDecibels(
        juce::jmax(observed,0.0001f),-80.0f);
    font(g,13,true);g.setColour(readoutWhite);
    text(g,juce::String(monitorTruePeak ? "TP " : "SP ")
            + juce::String(db,1) + (monitorTruePeak ? " dBTP" : " dBFS"),
         73,252,163,20,juce::Justification::centred);
}

void SkellyMasterAudioProcessorEditor::resized() {
    const float sx = static_cast<float>(getWidth())/designW;
    const float sy = static_cast<float>(getHeight())/designH;
    const auto place = [sx,sy](juce::Component& c, int x, int y, int w, int h) {
        c.setBounds(juce::roundToInt(x*sx),juce::roundToInt(y*sy),
                    juce::roundToInt(w*sx),juce::roundToInt(h*sy));
    };
    // JUCE text-entry boxes are sized in pixels, unlike the painted vector
    // labels: resize them explicitly to prevent overlap at 65% of old default.
    const int entryW = juce::jlimit(50, 160, juce::roundToInt(95.0f*sx));
    const int entryH = juce::jlimit(18, 46, juce::roundToInt(27.0f*sy));
    if (entryW != lastTextBoxWidth || entryH != lastTextBoxHeight) {
        for (auto& slider : knobs)
            slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, entryW, entryH);
        lastTextBoxWidth = entryW;
        lastTextBoxHeight = entryH;
    }
    for (int i=0;i<8;++i) {
        const int row=i/4, col=i%4;
        const int cellX=34+col*283;
        const int rowY=row==0?315:485;
        place(knobs[static_cast<size_t>(i)],cellX+15,rowY+5,247,118);
    }
    lookAndFeel.setMenuScale(sx);
    for(int i=0;i<3;++i) place(qualityButtons[static_cast<size_t>(i)],63+i*62,143,60,29);
    place(bypass,887,29,125,38);
    place(reset,1024,29,126,38);
    for(int i=0;i<4;++i)place(pageButtons[static_cast<size_t>(i)],975+i*44,121,43,23);
    place(fiveBandButton,985,190,155,19);
    place(presetSelector,976,228,170,26);
    place(knobs[10],371,685,178,68);
    // Every compact button occupies the full available monitor row;
    // fixed 2px insets at min size preserve legibility and hit targets.
    for(int i=0;i<3;++i)
        place(monitorButtons[static_cast<size_t>(i)],63+i*62,215,60,30);
    place(knobs[8],647,685,199,68);
    place(knobs[9],929,685,181,68);
    place(skullHitTarget,57,10,82,72);
}

void SkellyMasterAudioProcessorEditor::showPresetChooser(bool save) {
    if(closing || presetChooserOpen) return;
    auto directory=SkellyMasterAudioProcessor::userPresetDirectory();
    if(directory.createDirectory().failed()) {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Presets","Cannot create the user preset folder.");
        return;
    }
    // Host-supplied preset names are display strings, not trusted paths.
    const auto name=juce::File::createLegalFileName(processor.getUserPresetName()).trim().substring(0,128);
    const auto start=save ? directory.getChildFile((name.isNotEmpty() && name!="." && name!=".." ? name : juce::String("My Master"))+".skellmasterpreset") : directory;
    // JUCE's Windows native chooser destructor pumps messages while joining
    // a native-dialog thread. Use the asynchronous JUCE chooser instead:
    // no OS dialog worker to wait for when a DAW destroys the editor.
    presetChooser=std::make_unique<juce::FileChooser>(save?"Save Skell Master preset":"Load Skell Master preset",start,"*.skellmasterpreset",false);
    const auto safe=juce::Component::SafePointer<SkellyMasterAudioProcessorEditor>(this);
    const int flags=save ? juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::warnAboutOverwriting
                         : juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles;
    presetChooserOpen=true;
    presetChooser->launchAsync(flags,[safe,save](const juce::FileChooser& chooser) {
        if(safe==nullptr || safe->closing) return;
        safe->presetChooserOpen=false;
        if(chooser.getResult()==juce::File()) return;
        const auto file=chooser.getResult();
        if(save) {
            // Do not silently append an extension to an existing different
            // file name: the chooser must have confirmed the actual target.
            const auto result=safe->processor.saveUserPreset(file);
            if(result.failed()) juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Save preset",result.getErrorMessage());
            safe->refreshPresetDisplay();
        } else safe->loadPresetFile(file);
    });
}
void SkellyMasterAudioProcessorEditor::loadPresetFile(const juce::File& file) {
    const auto result=processor.loadUserPreset(file);
    if(result.failed()) {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Load preset",result.getErrorMessage());
        return;
    }
    displayedFactory=processor.getFactoryPresetId();
    presetSelector.setSelectedId(0,juce::dontSendNotification);
    refreshPresetDisplay(); refreshQualityDisplay();
}
void SkellyMasterAudioProcessorEditor::showPresetMenu() {
    if(closing || presetMenuOpen) return;
    if(presetChooserOpen) { presetSelector.hidePopup(); return; }
    constexpr int saveId=1000, browseId=1001, firstUserId=2000;
    auto files=SkellyMasterAudioProcessor::userPresetDirectory().findChildFiles(
        juce::File::findFiles,false,"*.skellmasterpreset");
    files.sort();
    const int count=juce::jmin(256,files.size());
    const auto userName=processor.getUserPresetName();
    juce::PopupMenu menu, load;
    for(int index=0;index<presetSelector.getNumItems();++index) {
        const int id=presetSelector.getItemId(index);
        menu.addItem(id,presetSelector.getItemText(index),true,
                     userName.isEmpty() && processor.getFactoryPresetId()==id);
    }
    menu.addSeparator();
    menu.addItem(saveId,"Save Preset...");
    load.addItem(browseId,"Browse for Preset...");
    load.addSeparator();
    load.addSectionHeader("SAVED PRESETS");
    if(count==0) load.addItem(999,"No saved presets",false);
    for(int n=0;n<count;++n) {
        const auto name=files[n].getFileNameWithoutExtension();
        load.addItem(firstUserId+n,name,true,name==userName);
    }
    menu.addSubMenu("Load Preset",load);
    menu.setLookAndFeel(&lookAndFeel);
    presetMenuOpen=true;
    const auto safe=juce::Component::SafePointer<SkellyMasterAudioProcessorEditor>(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetSelector)
                           .withMinimumWidth(juce::jmax(126,juce::roundToInt(getWidth()*190.f/1200.f)))
                           .withStandardItemHeight(juce::jmax(17,juce::roundToInt(getWidth()*23.f/1200.f))),
        [safe,files,count,saveId,browseId,firstUserId](int id) {
            if(safe==nullptr || safe->closing) return;
            safe->presetMenuOpen=false;
            safe->presetSelector.hidePopup();
            if(menuForFactory(id)!=0) {
                // Selecting even the current factory explicitly restores it.
                safe->applyFactoryPreset(id);
                safe->presetSelector.setSelectedId(id,juce::dontSendNotification);
                safe->refreshPresetDisplay();
            } else if(id==saveId) safe->showPresetChooser(true);
            else if(id==browseId) safe->showPresetChooser(false);
            else if(id>=firstUserId && id<firstUserId+count)
                safe->loadPresetFile(files[id-firstUserId]);
        });
}

// SPDX-License-Identifier: AGPL-3.0-only
#include "InstrumentStyle.h"
#include <cmath>

namespace marbls::ui {
InstrumentStyle::InstrumentStyle(){
    setColour(juce::Label::textColourId,ink::text);
    setColour(juce::Slider::textBoxTextColourId,ink::text);
    setColour(juce::Slider::textBoxBackgroundColourId,juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);
    setColour(juce::Slider::rotarySliderFillColourId,ink::mint);
    setColour(juce::Slider::trackColourId,ink::mint);
    setColour(juce::Slider::thumbColourId,ink::mint);
    setColour(juce::ComboBox::textColourId,ink::text);
    setColour(juce::ComboBox::backgroundColourId,ink::background);
    setColour(juce::ComboBox::outlineColourId,ink::line);
    setColour(juce::PopupMenu::backgroundColourId,ink::panel);
    setColour(juce::PopupMenu::textColourId,ink::text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId,ink::raised);
    setColour(juce::PopupMenu::highlightedTextColourId,ink::mint);
    setColour(juce::TextButton::buttonColourId,ink::raised);
    setColour(juce::TextButton::buttonOnColourId,ink::mint);
    setColour(juce::TextButton::textColourOffId,ink::text);
    setColour(juce::TextButton::textColourOnId,ink::background);
    setColour(juce::TextEditor::backgroundColourId,ink::background);
    setColour(juce::TextEditor::textColourId,ink::text);
    setColour(juce::TextEditor::highlightColourId,ink::mint.withAlpha(.3f));
    setColour(juce::TextEditor::focusedOutlineColourId,ink::mint);
    setColour(juce::ScrollBar::thumbColourId,ink::line);
    setColour(juce::TooltipWindow::backgroundColourId,ink::raised);
    setColour(juce::TooltipWindow::textColourId,ink::text);
    setColour(juce::TooltipWindow::outlineColourId,ink::line);
}
juce::Font InstrumentStyle::getComboBoxFont(juce::ComboBox&){return juce::Font(juce::FontOptions(13));}
juce::Font InstrumentStyle::getTextButtonFont(juce::TextButton&,int){return juce::Font(juce::FontOptions(13,juce::Font::bold));}
juce::Label* InstrumentStyle::createSliderTextBox(juce::Slider& slider){
    auto* label=LookAndFeel_V4::createSliderTextBox(slider);
    label->setColour(juce::Label::textColourId,ink::text);
    label->setColour(juce::Label::outlineColourId,juce::Colours::transparentBlack);
    label->setColour(juce::Label::backgroundColourId,juce::Colours::transparentBlack);
    label->setFont(juce::Font(juce::FontOptions(12)));return label;
}
void InstrumentStyle::drawRotarySlider(juce::Graphics& g,int x,int y,int width,int height,float position,float start,float end,juce::Slider& slider){
    const bool memory=slider.getComponentID()=="param-105";
    const auto area=juce::Rectangle<float>(float(x),float(y),float(width),float(height))
        .reduced(memory?std::min(width,height)*.12f:4.f);
    const auto centre=area.getCentre();const float radius=std::min(area.getWidth(),area.getHeight())*.5f;
    if(radius<4)return;
    const auto accent=slider.findColour(juce::Slider::rotarySliderFillColourId);
    const float alpha=slider.isEnabled()?1.f:.38f,angle=start+position*(end-start);
    auto point=[&](float a,float r){return centre+juce::Point<float>(std::sin(a)*r,-std::cos(a)*r);};
    for(int i=0;i<=24;++i){const float a=start+(end-start)*i/24.f;
        g.setColour((i<=position*24?accent:ink::line).withAlpha(alpha*(i%3? .65f:1.f)));
        g.drawLine({point(a,radius-1),point(a,radius-(i%3?3.f:5.f))},1);
    }
    juce::Path track,value;track.addCentredArc(centre.x,centre.y,radius-8,radius-8,0,start,end,true);
    value.addCentredArc(centre.x,centre.y,radius-8,radius-8,0,start,angle,true);
    g.setColour(ink::background);g.strokePath(track,juce::PathStrokeType(3));
    g.setColour(accent.withAlpha(alpha));g.strokePath(value,juce::PathStrokeType(3,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    const float face=radius-14;
    g.setColour(juce::Colours::black.withAlpha(.28f));g.fillEllipse(centre.x-face,centre.y-face+3,face*2,face*2);
    g.setGradientFill(juce::ColourGradient(ink::raised.brighter(.2f),centre.x,centre.y-face,ink::background,centre.x,centre.y+face,false));
    g.fillEllipse(centre.x-face,centre.y-face,face*2,face*2);
    g.setColour(ink::line.withAlpha(alpha));g.drawEllipse(centre.x-face,centre.y-face,face*2,face*2,1);
    g.setColour(accent.withAlpha(alpha));g.drawLine({point(angle,face*.38f),point(angle,face-4)},2.5f);
}
void InstrumentStyle::drawButtonBackground(juce::Graphics& g,juce::Button& button,const juce::Colour& colour,bool over,bool down){
    auto bounds=button.getLocalBounds().toFloat().reduced(.5f);
    auto fill=button.getToggleState()?button.findColour(juce::TextButton::buttonOnColourId):colour;
    if(over)fill=fill.brighter(.12f);if(down)fill=fill.darker(.12f);
    g.setColour(fill.withMultipliedAlpha(button.isEnabled()?1.f:.4f));g.fillRoundedRectangle(bounds,7);
    g.setColour(button.hasKeyboardFocus(true)?ink::text:ink::line.withAlpha(.7f));
    g.drawRoundedRectangle(bounds,7,button.hasKeyboardFocus(true)?1.5f:1.f);
}
void InstrumentStyle::drawButtonText(juce::Graphics& g,juce::TextButton& button,bool,bool){
    g.setFont(getTextButtonFont(button,button.getHeight()));
    g.setColour(button.findColour(button.getToggleState()?juce::TextButton::textColourOnId:juce::TextButton::textColourOffId).withMultipliedAlpha(button.isEnabled()?1.f:.45f));
    if(button.getComponentID()=="preset-selector"){
        const auto x=float(button.getWidth()-17),y=button.getHeight()*.5f;
        juce::Path arrow;arrow.startNewSubPath(x-4,y-2);arrow.lineTo(x,y+2);arrow.lineTo(x+4,y-2);
        g.strokePath(arrow,juce::PathStrokeType(1.6f));
        g.drawText(button.getButtonText(),button.getLocalBounds().reduced(14,0).withTrimmedRight(15),juce::Justification::centredLeft);
    }else g.drawText(button.getButtonText(),button.getLocalBounds().reduced(6,0),juce::Justification::centred);
}
void InstrumentStyle::drawComboBox(juce::Graphics& g,int width,int height,bool,int,int,int,int,juce::ComboBox& box){
    auto bounds=juce::Rectangle<float>(.5f,.5f,float(width)-1,float(height)-1);
    g.setColour(ink::background.withAlpha(box.isEnabled()?.85f:.4f));g.fillRoundedRectangle(bounds,6);
    g.setColour(box.hasKeyboardFocus(true)?ink::mint:ink::line);g.drawRoundedRectangle(bounds,6,1);
    juce::Path arrow;arrow.startNewSubPath(float(width)-17,float(height)*.44f);arrow.lineTo(float(width)-13,float(height)*.58f);arrow.lineTo(float(width)-9,float(height)*.44f);
    g.setColour(box.isEnabled()?ink::muted:ink::line);g.strokePath(arrow,juce::PathStrokeType(1.5f));
}
void InstrumentPanel::paint(juce::Graphics& g){
    auto b=getLocalBounds().toFloat().reduced(.5f);
    g.setGradientFill(juce::ColourGradient(ink::panel,0,0,ink::panel.darker(.13f),0,float(getHeight()),false));g.fillRoundedRectangle(b,12);
    g.setColour(ink::line.withAlpha(.65f));g.drawRoundedRectangle(b,12,1);
    g.setColour(accent);g.fillRoundedRectangle(14,14,3,14,1.5f);
    g.setFont(juce::Font(juce::FontOptions(13,juce::Font::bold)).withExtraKerningFactor(.08f));
    g.drawText(title,24,9,getWidth()-38,24,juce::Justification::left);
    g.setColour(ink::muted);g.setFont(juce::Font(juce::FontOptions(12)));g.drawText(subtitle,14,33,getWidth()-28,18,juce::Justification::left);
}
GeometryView::GeometryView(Design d):design(d){setInterceptsMouseClicks(false,false);setAccessible(false);}
void GeometryView::resized(){
    flower.clear();rim.clear();auto c=getLocalBounds().toFloat().getCentre();const float r=std::min(getWidth(),getHeight())*.22f;
    if(design==Design::memory){
        const float radius=std::min(getWidth(),getHeight())*.5f-6.f;
        for(auto& path:strands)path.clear();
        for(auto& path:nodes)path.clear();
        if(radius<=0)return;
        rim.addEllipse(c.x-radius,c.y-radius,2*radius,2*radius);
        const auto point=[&](float degrees,float scale){
            const float angle=juce::degreesToRadians(degrees);
            return c+juce::Point<float>(std::sin(angle),-std::cos(angle))*(scale*radius);
        };
        // Four facets per lane, interleaved at 30 degree intervals.
        for(unsigned lane=0;lane<3;++lane){
            auto& path=strands[lane];
            for(int quadrant=0;quadrant<4;++quadrant){
                const float a=90.f*quadrant+30.f*lane;
                const auto tip=point(a,.95f);
                path.startNewSubPath(tip);
                path.lineTo(point(a+45,.79f));
                path.lineTo(point(a+90,.95f));
                path.lineTo(point(a+45,.93f));
                path.closeSubPath();
                nodes[lane].addEllipse(tip.x-2,tip.y-2,4,4);
            }
        }
        return;
    }
    flower.addEllipse(c.x-r,c.y-r,r*2,r*2);
    for(int i=0;i<6;++i){const float a=juce::MathConstants<float>::twoPi*i/6;auto p=c+juce::Point<float>(std::cos(a)*r,std::sin(a)*r);flower.addEllipse(p.x-r,p.y-r,r*2,r*2);}
    rim.addEllipse(c.x-r*2.1f,c.y-r*2.1f,r*4.2f,r*4.2f);
    for(int i=0;i<6;++i){const float a=juce::MathConstants<float>::twoPi*i/6;auto p=c+juce::Point<float>(std::cos(a)*r*2,std::sin(a)*r*2);if(i==0)rim.startNewSubPath(p);else rim.lineTo(p);}rim.closeSubPath();
}
void GeometryView::setActivity(const std::array<float,3>& values,bool animate){
    bool changed=false;for(unsigned i=0;i<3;++i){const float target=animate?std::clamp(values[i],0.f,1.f):0;
        const float next=animate?activity[i]+(target-activity[i])*.18f:0;
        const float settled=std::abs(next-target)<.002f?target:next;changed|=settled!=activity[i];activity[i]=settled;}
    if(changed)repaint();
}
void GeometryView::paint(juce::Graphics& g){
    auto c=getLocalBounds().toFloat().getCentre();
    if(design==Design::memory){
        g.setColour(ink::gold.withAlpha(.36f));
        g.strokePath(rim,juce::PathStrokeType(.8f));
        for(unsigned i=0;i<3;++i){
            const float energy=std::sqrt(activity[i]);
            const auto turn=juce::AffineTransform::rotation((i==1?-.22f:.22f)*energy,c.x,c.y);
            g.setColour(ink::lanes[i].withAlpha(.42f+.44f*energy));
            g.strokePath(strands[i],juce::PathStrokeType(.8f+.4f*energy),turn);
            g.setColour(ink::lanes[i].withAlpha(.64f+.36f*energy));
            g.fillPath(nodes[i],turn);
        }
        return;
    }
    g.setGradientFill(juce::ColourGradient(ink::mint.withAlpha(.3f+activity[1]*.35f),0,0,ink::violet.withAlpha(.3f+activity[2]*.35f),float(getWidth()),float(getHeight()),false));
    g.strokePath(flower,juce::PathStrokeType(1));g.setColour(ink::gold.withAlpha(.22f+activity[0]*.3f));g.strokePath(rim,juce::PathStrokeType(.8f));
    g.setColour(ink::gold.withAlpha(.6f));g.fillEllipse(c.x-2,c.y-2,4,4);
}
}

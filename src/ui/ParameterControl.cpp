// SPDX-License-Identifier: AGPL-3.0-only
#include "ParameterControl.h"
namespace marbls::ui {
ParameterControl::ParameterControl(const plugin::Parameter& p):descriptor(p){
    const auto dejaVu=juce::String::fromUTF8("Déjà Vu");
    label.setText(p.id==0x105?dejaVu:juce::String(p.title.data(),p.title.size()),juce::dontSendNotification);
    label.setFont(juce::Font(juce::FontOptions(13)));label.setJustificationType(juce::Justification::centred);label.setInterceptsMouseClicks(false,false);addAndMakeVisible(label);
    auto name=label.getText();if(p.id>=0x300)name="Lane "+juce::String(1+(p.id-0x300)/0x20)+" "+name;
    if(p.choiceCount){for(unsigned i=0;i<p.choiceCount;++i)choice.addItem(juce::String(p.choices[i].data(),p.choices[i].size()),i+1);addAndMakeVisible(choice);}
    else{
        slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);slider.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f,true);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow,false,84,22);slider.setRange(p.minimum,p.maximum);
        slider.setDoubleClickReturnValue(true,p.defaultValue);slider.setScrollWheelEnabled(false);slider.setMouseDragSensitivity(240);
        const bool percent=(p.minimum>=0 && p.maximum==1) || p.unit=="fraction";
        const auto unit=percent?juce::String(" %"):p.unit=="semitones"?juce::String(" st"):(p.unit=="dB" || p.unit=="ms")?" "+juce::String(p.unit.data(),p.unit.size()):juce::String{};
        slider.textFromValueFunction=[percent,unit](double value){return juce::String(value*(percent?100:1),percent?1:2)+unit;};
        slider.valueFromTextFunction=[percent](const juce::String& text){return text.trim().getDoubleValue()/(percent?100:1);};
        slider.updateText();
        addAndMakeVisible(slider);
    }
    const auto accent=p.id>=0x300?ink::lanes[(p.id-0x300)/0x20]:p.id==0x105?ink::gold:p.id>=0x109 && p.id<=0x10f?ink::violet:ink::mint;
    slider.setColour(juce::Slider::rotarySliderFillColourId,accent);slider.setColour(juce::Slider::trackColourId,accent);
    slider.setColour(juce::Slider::thumbColourId,accent);
    widget()->setName(name);widget()->setComponentID("param-"+juce::String::toHexString(int(p.id)));widget()->setWantsKeyboardFocus(true);
    help=name+". Drag to explore; double-click a dial to restore its default. Shift-drag for fine adjustment.";
    switch(p.id){
        case 0x100:help="Rate: divide or multiply the host clock. This is a relative rate, not BPM.";break;
        case 0x101:help="Clock Range: shift the generator into a slower or faster range.";break;
        case 0x102:help="Rhythm Model: try a different relationship between the three lane rhythms.";break;
        case 0x103:help="Rhythm Bias: reshape the balance of events. Its effect depends on the Rhythm Model.";break;
        case 0x104:help="Jitter: move from steady timing toward unpredictable timing.";break;
        case 0x105:help=dejaVu+": fresh decisions on the left, repetition toward the center, shuffle on the right. Enable a memory group to hear it.";break;
        case 0x106:help="Loop Length: how many random decisions are remembered, not a count of bars or audio events.";break;
        case 0x107:case 0x108:help="Off bypasses this group's "+dejaVu+". On follows the dial. Locked fixes this group at center behavior.";break;
        case 0x109:help="Spread: reshape the distribution of variation. Full Spread does not mean uniform slice selection.";break;
        case 0x10a:help="X Bias: shift the distribution toward lower or higher variation values.";break;
        case 0x10b:help="Steps: move through smoothing, sample-and-hold and weighted scale quantization.";break;
        case 0x10c:help="X Range: choose the control-voltage range used to map variation to sound.";break;
        case 0x10d:help="Diversity: change the relationships between X1, X2 and X3.";break;
        case 0x10e:help="Scale: the notes used by the generator's weighted quantization.";break;
        case 0x10f:help="X Clock: choose what updates variation. Each lane's audio still follows its own rhythm gate.";break;
        case 0x200:help="Trigger Source: Host follows transport; MIDI uses notes 36, 38 and 42 for lanes 1, 2 and 3.";break;
        case 0x201:help="Restart Mode: repeat the working pattern or begin fresh on a transport restart.";break;
        case 0x202:help="Output: overall level with a five-ms ramp and a -1 dB sample-peak ceiling.";break;
        case 0x203:case 0x204:help=name+": soften slice edges. Short events automatically shorten the fade.";break;
        default:break;
    }
    if(p.id>=0x300){const auto offset=(p.id-0x300)%0x20;
        const std::array<const char*,14> descriptions{"Enable or mute this lane.","Set this lane's volume.","Place this lane in the stereo field.","Choose the base slice position.","Let X move the slice position.","Repitch the sample in semitones; playback speed changes too.","Let X vary the pitch around Transpose.","Choose how much of each slice plays.","Let X vary the playback length.","Choose the base playback direction.","Let X vary the playback direction.","Limit overlapping voices from 1 to 8. New triggers are skipped at capacity; lowering the limit lets existing voices finish.","Host playback: Rhythm follows the generator, Beat uses a fixed interval, Random chooses a new gap independently for this lane. Each voice reads current X.","Quarter-note beats at host tempo: 1/8, 1/4, 1/2, 1, 2 or 4. Beat starts on the host grid; Random chooses among all six intervals."};
        help=name+": "+descriptions[offset];if(offset<11)help+=" This lane uses X"+juce::String(1+(p.id-0x300)/0x20)+".";
    }
    slider.setTooltip(help);choice.setTooltip(help);widget()->setDescription(help);setValue(p.defaultValue);
}
juce::Component* ParameterControl::widget(){return descriptor.choiceCount?static_cast<juce::Component*>(&choice):static_cast<juce::Component*>(&slider);}
void ParameterControl::setValue(double value){
    if(descriptor.choiceCount){for(unsigned i=0;i<descriptor.choiceCount;++i)if(value==descriptor.choiceValues[i])choice.setSelectedId(i+1,juce::dontSendNotification);}
    else slider.setValue(value,juce::dontSendNotification);
}
void ParameterControl::setCompact(bool value){
    compact=value;
    if(!descriptor.choiceCount){slider.setSliderStyle(compact?juce::Slider::LinearHorizontal:juce::Slider::RotaryVerticalDrag);
        slider.setTextBoxStyle(compact?juce::Slider::TextBoxRight:juce::Slider::TextBoxBelow,false,compact?66:84,22);}
    resized();
}
void ParameterControl::resized(){
    if(descriptor.id>=0x300 && (descriptor.id-0x300)%0x20==0){label.setVisible(false);widget()->setBounds(getLocalBounds());return;}
    if(compact && descriptor.choiceCount){label.setBounds(0,0,96,getHeight());widget()->setBounds(98,0,std::max(40,getWidth()-98),getHeight());return;}
    const int widgetTop=22+(descriptor.id==0x105?dejaVuLabelLift:0);
    label.setBounds(0,0,getWidth(),20);
    widget()->setBounds(0,widgetTop,getWidth(),descriptor.choiceCount?28:std::max(24,getHeight()-widgetTop));
}
void ParameterControl::focusOfChildComponentChanged(FocusChangeType){
    if(!hasKeyboardFocus(true) || !isVisible())return;
    if(auto* viewport=findParentComponentOfClass<juce::Viewport>())if(auto* canvas=viewport->getViewedComponent()){
        const auto bounds=canvas->getLocalArea(this,getLocalBounds()),visible=viewport->getViewArea();
        if(bounds.getY()<visible.getY())viewport->setViewPosition(0,bounds.getY());
        else if(bounds.getBottom()>visible.getBottom())viewport->setViewPosition(0,bounds.getBottom()-visible.getHeight());
    }
}
}

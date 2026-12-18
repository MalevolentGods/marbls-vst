// SPDX-License-Identifier: AGPL-3.0-only
#include "WaveformView.h"
#include "InstrumentStyle.h"
#include <algorithm>
#include <cmath>
namespace marbls::ui {
std::uint64_t WaveformView::sourceFrame(float position) const{
    auto plot=getLocalBounds().toFloat().reduced(16,26);
    if(!std::isfinite(position) || plot.getWidth()<=0)return 0;
    return std::uint64_t(std::llround(std::clamp(double((position-plot.getX())/plot.getWidth()),0.,1.)*sample.identity.frames));
}
void WaveformView::mouseDown(const juce::MouseEvent& e){
    drag=Drag::None;if(!sample.generation || sample.generation!=runtime.generation || !runtime.slices.count || !e.mods.isLeftButtonDown())return;
    auto plot=getLocalBounds().toFloat().reduced(16,26);auto x=[&](std::uint64_t f){return plot.getX()+float(double(f)/sample.identity.frames)*plot.getWidth();};
    dragGeneration=sample.generation;dragRegion=runtime.region;dragFrame=sourceFrame(e.position.x);
    if(e.position.y<plot.getY()){
        if(std::abs(e.position.x-x(runtime.region.start))<=10)drag=Drag::Start;
        else if(std::abs(e.position.x-x(runtime.region.end))<=10)drag=Drag::End;
    }else if(plot.contains(e.position)){
        for(unsigned i=1;i<runtime.slices.count;++i)if(std::abs(e.position.x-x(runtime.slices.boundaries[i]))<=5){drag=Drag::Boundary;boundary=i;break;}
        if(drag==Drag::None)for(unsigned i=0;i<runtime.slices.count;++i)if(dragFrame>=runtime.slices.boundaries[i] && dragFrame<runtime.slices.boundaries[i+1]){selected=i;if(sliceSelected)sliceSelected(i);break;}
    }
    repaint();
}
void WaveformView::mouseDrag(const juce::MouseEvent& e){if(drag!=Drag::None){dragFrame=sourceFrame(e.position.x);repaint();}}
void WaveformView::mouseUp(const juce::MouseEvent& e){
    if(dragGeneration==sample.generation && dragGeneration==runtime.generation){dragFrame=sourceFrame(e.position.x);
        if(drag==Drag::Start){dragRegion.start=std::min(dragFrame,dragRegion.end-1);if(regionChanged)regionChanged(dragRegion);}
        else if(drag==Drag::End){dragRegion.end=std::clamp(dragFrame,dragRegion.start+1,sample.identity.frames);if(regionChanged)regionChanged(dragRegion);}
        else if(drag==Drag::Boundary && boundaryChanged)boundaryChanged(boundary,dragFrame);
    }drag=Drag::None;repaint();
}
void WaveformView::mouseDoubleClick(const juce::MouseEvent&){if(audition)audition(selected);}
void WaveformView::paint(juce::Graphics& g){
    auto bounds=getLocalBounds().toFloat();g.setColour(ink::panel.darker(.15f));g.fillRoundedRectangle(bounds,10);
    auto plot=bounds.reduced(16,26);g.setColour(ink::line);g.drawHorizontalLine(int(plot.getCentreY()),plot.getX(),plot.getRight());
    if(!sample.identity.frames || !sample.pointCount){g.setColour(ink::muted);g.setFont(juce::Font(juce::FontOptions(16)));
        g.drawText(sample.availability==sample::MediaAvailability::Missing || sample.availability==sample::MediaAvailability::Changed?"Use Media to relink the sample or replace the recording":"Import a recording or drop one file here",plot,juce::Justification::centred);return;}
    auto x=[&](double frame){return plot.getX()+float(frame/sample.identity.frames)*plot.getWidth();};
    const bool current=sample.generation==runtime.generation;
    auto region=current?runtime.region:state::Region{0,sample.identity.frames};
    if(dragGeneration==sample.generation){if(drag==Drag::Start)region.start=std::min(dragFrame,dragRegion.end-1);
        if(drag==Drag::End)region.end=std::clamp(dragFrame,dragRegion.start+1,sample.identity.frames);}
    g.setColour(ink::mint.withAlpha(.08f));g.fillRect(x(region.start),plot.getY(),x(region.end)-x(region.start),plot.getHeight());
    g.setColour(ink::violet);
    for(unsigned i=0;i<std::min<unsigned>(sample.pointCount,sample.points.size());++i){
        const auto p=sample.points[i];const auto left=x(i*sample.framesPerPoint),right=x(std::min<std::uint64_t>((i+1)*sample.framesPerPoint,sample.identity.frames));
        auto top=plot.getCentreY()-std::clamp(p.maximum,-1.f,1.f)*plot.getHeight()*.42f;
        auto bottom=plot.getCentreY()-std::clamp(p.minimum,-1.f,1.f)*plot.getHeight()*.42f;
        g.fillRect(left,top,std::max(.5f,right-left),std::max(1.f,bottom-top));
    }
    auto slices=runtime.slices;
    if(!current){slices.count=unsigned(std::min<std::uint64_t>(16,sample.identity.frames));for(unsigned i=0;i<=slices.count;++i)slices.boundaries[i]=sample.identity.frames*i/slices.count;}
    if(current && selected<slices.count){g.setColour(ink::mint.withAlpha(.12f));g.fillRect(x(slices.boundaries[selected]),plot.getY(),x(slices.boundaries[selected+1])-x(slices.boundaries[selected]),plot.getHeight());}
    for(unsigned i=0;i<=std::min(slices.count,64u);++i){auto at=x(slices.boundaries[i]);g.setColour(juce::Colour(0xff64738a).withAlpha(.6f));g.drawVerticalLine(int(at),plot.getY(),plot.getBottom());
        if(i<slices.count){g.setColour(ink::muted);g.setFont(juce::Font(juce::FontOptions(10)));g.drawText(juce::String(i+1),int(at)+4,int(plot.getY())-18,30,15,juce::Justification::left);}}
    const auto& colours=ink::lanes;
    for(unsigned i=0;i<std::min<unsigned>(runtime.playheadCount,runtime.playheads.size());++i){auto p=runtime.playheads[i];if(p.generation!=sample.generation || p.lane>=3)continue;
        g.setColour(colours[p.lane]);g.drawLine(x(p.sourceFrame),plot.getY(),x(p.sourceFrame),plot.getBottom(),2);}
    g.setColour(ink::mint);
    for(auto frame:{region.start,region.end}){auto at=x(frame);g.fillRect(at-4,plot.getY()-16,8.f,14.f);g.drawLine(at,plot.getY(),at,plot.getBottom(),1.5f);}
    if(drag==Drag::Boundary && dragGeneration==sample.generation){auto frame=std::clamp(dragFrame,slices.boundaries[boundary-1]+1,slices.boundaries[boundary+1]-1);g.drawLine(x(frame),plot.getY(),x(frame),plot.getBottom(),2);}
    g.setColour(ink::muted);g.setFont(juce::Font(juce::FontOptions(11)));g.drawText("0:00",16,getHeight()-21,70,16,juce::Justification::left);
    g.drawText(juce::String(double(sample.identity.frames)/sample.identity.rate,3)+" s",getWidth()-100,getHeight()-21,84,16,juce::Justification::right);
}
}

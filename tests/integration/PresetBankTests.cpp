// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternFixture.h"
#include "control/BeatScheduler.h"
#include "plugin/Vst3Processor.h"
#include "ui/PluginEditor.h"
#include "ui/AbletonLibrary.h"
using namespace marbls;
using Op=sample::MediaOperation;
namespace {
struct Host {
    Steinberg::IPtr<plugin::Vst3Processor> processor=Steinberg::owned(new plugin::Vst3Processor);
    test::Vst3Harness host{processor};
    std::shared_ptr<plugin::PluginSession> service=test::session(host.component());
    std::uint64_t position{};
    Host(){host.prepare(48000,65536,Steinberg::Vst::kSample64);}
    void process(unsigned frames=0){
        auto ctx=test::context(position,48000,frames!=0);
        host.data().processContext=&ctx;
        REQUIRE(host.process(frames)==Steinberg::kResultOk);
        host.data().processContext=nullptr;
        position+=frames;
        REQUIRE(!service->editorTelemetry().fault);
    }
    void run(Op op,std::string_view name,sample::ImportStage expected=sample::ImportStage::Ready){
        auto id=service->requestMedia(op,name);
        REQUIRE(id);
        for(int i=0;i<10000;++i){
            auto status=service->importStatus();
            REQUIRE(status.request==id);
            if(status.stage>=sample::ImportStage::Ready){
                if(status.stage!=expected)std::cerr<<status.status.message<<'\n';
                REQUIRE(status.stage==expected);
                process();return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        REQUIRE(false);
    }
    void restore(const state::PatchState& patch){
        auto bytes=test::encoded(patch);
        Steinberg::MemoryStream stream(bytes.data(),bytes.size());
        REQUIRE(host.component().setState(&stream)==Steinberg::kResultOk);
        process();
    }
};
}
int main(int argc,char** argv){
    if(argc==2)return test::run("headless library preference with actual plugin session", [&]{
        juce::File home(argv[1]);
        ui::AbletonLibrary config{ui::AbletonLibrary::preferenceFile()};
        REQUIRE(juce::SystemStats::getEnvironmentVariable("CFFIXED_USER_HOME",{})==home.getFullPathName());
        REQUIRE(config.preference.isAChildOf(home) && !config.preference.exists());
        REQUIRE(!home.getChildFile("Original").exists() && !home.getChildFile("Project").exists());
        auto folder=home.getChildFile("Original");
        auto moved=home.getChildFile("Moved");
        REQUIRE(folder.createDirectory().wasOk() && config.choose(folder));
        auto recording=folder.getChildFile("Samples/MARBLS/source.wav");
        test::OwnedWave wave;
        REQUIRE(juce::File(wave.path).copyFileTo(recording));
        Host h;
        h.run(Op::Replace,recording.getFullPathName().toStdString());
        auto original=test::saved(h.host);
        REQUIRE(original.media.rootHint.view()==folder.getFullPathName().toStdString());
        REQUIRE(folder.moveFileTo(moved) && config.choose(moved));
        Host second;
        second.restore(original);
        auto loaded=test::saved(second.host);
        REQUIRE(second.service->preview().availability==sample::MediaAvailability::Playable);
        REQUIRE(second.service->preview().libraryReference);
        REQUIRE(loaded.media.rootHint.view()==moved.getFullPathName().toStdString());
        REQUIRE(loaded.sample==original.sample && loaded.controls==original.controls);
        auto project=home.getChildFile("Project");
        REQUIRE(project.createDirectory().wasOk());
        second.run(Op::Collect,project.getFullPathName().toStdString());
        auto collected=test::saved(second.host);
        REQUIRE(collected.media.kind==state::ReferenceKind::ProjectRelative);
        REQUIRE(!second.service->preview().libraryReference);
        REQUIRE(config.choose({}) && moved.moveFileTo(home.getChildFile("Removed")));
        Host third;
        third.restore(collected);
        REQUIRE(third.service->preview().availability==sample::MediaAvailability::Playable);
        REQUIRE(test::saved(third.host).sample==original.sample);
    });
    juce::ScopedJuceInitialiser_GUI gui;
    int failures=0;
    failures+=test::run("Meltdown demo, edited import, recall and reselection",[]{
        Host h;
        h.run(Op::Factory,"Meltdown");
        auto demo=test::saved(h.host);
        REQUIRE(demo.slices.count==64);
        h.process(48000);
        REQUIRE(test::energy(h.host,48000)>0);
        Host restored;
        restored.restore(demo);
        REQUIRE(restored.service->preview().identity==demo.sample);
        REQUIRE(restored.service->preview().presetName.view()=="Meltdown");
        REQUIRE(h.service->setSliceCount(32).status==state::AcceptStatus::Accepted);
        REQUIRE(h.service->edit(0x305,7).status==state::AcceptStatus::Accepted);
        h.process();
        h.run(Op::Replace,"/nonexistent/MARBLS-test.wav",sample::ImportStage::Failed);
        REQUIRE(h.service->preview().identity==demo.sample);
        test::OwnedWave wav;
        h.run(Op::Replace,wav.path);
        auto imported=test::saved(h.host);
        REQUIRE(imported.slices.count==32 && imported.controls.values[*plugin::parameterIndex(0x305)]==7);
        Host reopened;
        reopened.restore(imported);
        REQUIRE(test::saved(reopened.host).slices==imported.slices);
        REQUIRE(reopened.service->setRegion({100,80000}).status==state::AcceptStatus::Accepted);
        reopened.process();
        reopened.run(Op::Factory,"Meltdown");
        auto applied=test::saved(reopened.host);
        REQUIRE(applied.sample==imported.sample && applied.region.start==100 && applied.region.end==80000);
        REQUIRE(applied.slices.count==64 && applied.controls==demo.controls);
    });
    failures+=test::run("audible bank on demos and a single user recording",[]{
        REQUIRE(state::factoryPresets().size()==12);
        test::OwnedWave external;
        for(bool demo:{true,false}){
            for(auto& preset:state::factoryPresets()){
                Host h;
                auto seed=test::saved(h.host);
                constexpr unsigned value=0x235711;
                control::MarblesEngine engine;engine.init(value);
                seed.working.engine=seed.working.initialRestart=test::coreArchive(engine);
                seed.working.seedSequence=(std::uint64_t(value)<<1)|1;
                seed.working.latestSeed=value;
                seed.working.beat.random=seed.working.initialBeat=control::BeatScheduler::seeds(value);
                h.restore(seed);
                if(!demo)h.run(Op::Replace,external.path);
                h.run(Op::Factory,preset.name);
                auto data=test::saved(h.host);
                REQUIRE(data.slices.requested==preset.settings.slices);
                REQUIRE(data.controls==preset.settings.controls);
                REQUIRE(data.media.location.view()==(demo?state::demoLocations[unsigned(preset.settings.demo)]:std::string_view(external.path)));
                double peak=0,energy=0;
                std::ofstream pcm;
                if(auto* dir=std::getenv("MARBLS_RENDER_DIR");demo && dir)
                    pcm.open(std::filesystem::path(dir)/(std::string(preset.name)+".f32"),std::ios::binary);
                for(int i=0;i<4;++i){
                    h.process(48000);
                    energy+=test::energy(h.host,48000);
                    for(int n=0;n<48000;++n)for(int c=0;c<2;++c){
                        auto v=h.host.sample64(c,n);
                        peak=std::max(peak,std::abs(v));
                        if(pcm.is_open()){
                            auto x=float(v);pcm.write(reinterpret_cast<const char*>(&x),sizeof(x));
                        }
                    }
                }
                std::cout<<preset.name<<(demo?" demo":" user")<<" peak="<<peak<<" rms="<<std::sqrt(energy/384000)<<'\n';
                REQUIRE(energy>0.001 && peak<=std::pow(10.,-.05)+1.e-6);
            }
        }
    });
    failures+=test::run("settings are portable across sources and complete files restore cuts",[]{
        Host h;
        h.run(Op::Factory,"Stammer");
        REQUIRE(h.service->moveBoundary(1,1234).status==state::AcceptStatus::Accepted);
        h.process();
        test::OwnedWave file;
        auto settings=file.path+".marbls-settings",complete=file.path+".marbls";
        h.run(Op::SaveSettings,settings);
        REQUIRE(std::filesystem::file_size(settings)<4096);
        h.run(Op::SavePortable,complete);
        Host other;
        other.run(Op::Replace,file.path);
        const auto original=other.service->preview().identity;
        other.run(Op::LoadSettings,settings);
        auto reused=test::saved(other.host);
        REQUIRE(reused.sample==original && reused.controls==test::saved(h.host).controls);
        REQUIRE(reused.slices.count==24 && reused.slices.boundaries[1]!=1234);
        other.run(Op::LoadPortable,complete);
        REQUIRE(test::saved(other.host).slices.boundaries[1]==1234);
        REQUIRE(other.service->preview().identity==h.service->preview().identity);
        other.run(Op::Factory,"Aurora");
        REQUIRE(other.service->preview().identity==h.service->preview().identity);
        Host empty;
        empty.run(Op::LoadSettings,settings);
        REQUIRE(empty.service->preview().identity==h.service->preview().identity);
        std::ofstream(settings,std::ios::binary|std::ios::trunc)<<"broken";
        empty.run(Op::LoadSettings,settings,sample::ImportStage::Failed);
        REQUIRE(empty.service->preview().identity==h.service->preview().identity);
        std::filesystem::remove(settings);std::filesystem::remove(complete);
    });
    failures+=test::run("preset scan keeps arrow keys away from parameter gestures",[]{
        Host h;
        unsigned edits=0;
        ui::EditorGestures gestures;
        gestures.begin=gestures.end=[](plugin::ParamId){return true;};
        gestures.perform=[&](plugin::ParamId,double){++edits;return true;};
        ui::PluginEditor editor(h.service,gestures);
        editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        editor.setVisible(true);
        auto* selector=dynamic_cast<ui::PresetButton*>(editor.findChildWithID("preset-selector"));
        auto* peer=editor.getPeer();
        REQUIRE(selector && selector->onClick && peer);
        for(auto id:{0x202,0x100}){
            auto* slider=editor.controlComponent(id);
            REQUIRE(slider);
            slider->grabKeyboardFocus();
            REQUIRE(slider->hasKeyboardFocus(false));
            REQUIRE(peer->handleKeyPress(juce::KeyPress::downKey,0));
            REQUIRE(edits==1);
            edits=0;
            // No message dispatch or poll between activation and the early keys.
            selector->onClick();
            REQUIRE(peer->handleKeyPress(juce::KeyPress::downKey,0));
            REQUIRE(edits==0);
            REQUIRE(selector->isEnabled() && selector->hasKeyboardFocus(false));
            for(auto key:{juce::KeyPress::upKey,juce::KeyPress::leftKey,juce::KeyPress::rightKey,
                          juce::KeyPress::returnKey,juce::KeyPress::escapeKey})
                REQUIRE(peer->handleKeyPress(key,0));
            REQUIRE(edits==0);
            REQUIRE(!peer->handleKeyPress(juce::KeyPress::downKey,0));
        }
        selector->onClick();
        editor.controlComponent(0x202)->grabKeyboardFocus();
        REQUIRE(!selector->hasKeyboardFocus(false));
        REQUIRE(!selector->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
        selector->onClick();
        selector->onClick();
        REQUIRE(selector->hasKeyboardFocus(false));
        for(int i=0;i<1000;++i){
            editor.poll();
            if(juce::Component::getCurrentlyModalComponent() || editor.statusText().contains("without a display"))break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if(!juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()){
            REQUIRE(editor.statusText().contains("without a display"));
            REQUIRE(edits==0);
            return;
        }
        REQUIRE(juce::Component::getCurrentlyModalComponent());
        REQUIRE(peer->handleKeyPress(juce::KeyPress::downKey,0));
        REQUIRE(peer->handleKeyPress(juce::KeyPress::escapeKey,0));
        REQUIRE(!juce::Component::getCurrentlyModalComponent());
        REQUIRE(edits==0);
    });
    failures+=test::run("header fits compact and regular editors",[]{
        Host h;
        ui::PluginEditor editor(h.service);
        h.run(Op::Factory,"Aurora");
        editor.poll();
        auto* button=dynamic_cast<juce::TextButton*>(editor.findChildWithID("preset-selector"));
        REQUIRE(button && button->getButtonText().contains("Aurora"));
        for(int w:{640,1000}){
            editor.setSize(w,w==640?400:760);
            if(auto* dir=std::getenv("MARBLS_RENDER_DIR")){
                auto out=juce::File(dir).getChildFile("aurora-"+juce::String(w)+".png").createOutputStream();
                REQUIRE(out && out->setPosition(0) && out->truncate().wasOk());
                juce::PNGImageFormat png;
                REQUIRE(png.writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()),*out));
            }
            REQUIRE(button->isVisible() && button->getWidth()>=140);
            REQUIRE(button->getX()>=160 && button->getRight()<=w-256);
        }
    });
    failures+=test::run("Ableton library is opt-in, local and independent of the User presets",[]{
        juce::TemporaryFile temp;
        auto folder=temp.getFile();
        auto standard=folder.getChildFile("Ableton/User Library");
        auto custom=folder.getChildFile(juce::String::fromUTF8("音楽 Library"));
        REQUIRE(standard.createDirectory().wasOk() && custom.createDirectory().wasOk());
        ui::AbletonLibrary location{folder.getChildFile("preferences/library.txt")};
        auto library=ui::UserLibrary::scan(folder.getChildFile("User"));
        library.discover(location.read(),standard);
        REQUIRE(!library.connected && library.detectedRoot==standard);
        REQUIRE(!standard.getChildFile("Presets").exists());
        REQUIRE(location.choose(custom));
        REQUIRE(location.read()==custom && custom.getChildFile("Samples/MARBLS").isDirectory());
        auto file=custom.getChildFile("Presets/MARBLS/Bass.marbls");
        REQUIRE(file.create().wasOk());
        library.discover(location.read(),standard);
        REQUIRE(library.connected && library.files.empty() && library.abletonFiles.size()==1);
        REQUIRE(library.abletonFiles.front()==file);
        REQUIRE(!location.choose(folder.getChildFile("Not present")) && location.read()==custom);
        auto offline=folder.getChildFile("Offline");
        REQUIRE(custom.moveFileTo(offline));
        library.discover(location.read(),standard);
        REQUIRE(!library.connected && !custom.exists() && library.abletonFiles.empty());
        REQUIRE(location.choose({}) && location.read()==juce::File{});
        REQUIRE(offline.getChildFile("Presets/MARBLS/Bass.marbls").existsAsFile());
        REQUIRE(folder.deleteRecursively());
    });
    failures+=test::run("library discovers regular files and rejects unsafe names",[]{
        juce::TemporaryFile temp;
        auto root=temp.getFile();
        REQUIRE(ui::UserLibrary::scan(root).files.empty());
        for(auto n:{"New.marbls","Settings.marbls-settings","Old.mmucs","Unrelated.wav",".tmp-111"})
            REQUIRE(root.getChildFile(n).create().wasOk());
        auto library=ui::UserLibrary::scan(root);
        REQUIRE(library.error.isEmpty() && library.files.size()==3);
        REQUIRE(library.files.front().getFileName()=="New.marbls");
        for(auto n:{"../escape","/abs",".hidden","a:b","a/b",""})REQUIRE(!ui::UserLibrary::validName(n));
        REQUIRE(ui::UserLibrary::validName("Vocal 02"));
        auto menu=library.menuFor("Meltdown");
        juce::PopupMenu::MenuItemIterator items(menu);
        for(const auto& preset:state::factoryPresets()){
            REQUIRE(items.next());
            const auto& row=items.getItem();
            REQUIRE(row.text.endsWith(juce::String(std::string(preset.name))));
            REQUIRE(row.isTicked==(preset.name=="Meltdown"));
        }
        REQUIRE(items.next() && items.getItem().isSeparator);
        REQUIRE(items.next() && items.getItem().text=="User" && items.getItem().subMenu);
        juce::PopupMenu::MenuItemIterator users(*items.getItem().subMenu);
        for(auto name:{"New   ·   With audio","Old   ·   With audio","Settings   ·   Settings"})
            REQUIRE(users.next() && users.getItem().text==juce::String::fromUTF8(name));
        REQUIRE(users.next() && users.getItem().isSeparator);
        REQUIRE(users.next() && users.getItem().text==juce::String::fromUTF8("Show User folder…"));
        REQUIRE(items.next() && items.getItem().text==juce::String::fromUTF8("Save preset…"));
        REQUIRE(items.next() && items.getItem().text=="Ableton User Library" && items.getItem().subMenu);
        REQUIRE(root.deleteRecursively());
    });
    failures+=test::run("Capture and output survive rapid selection on a short region",[]{
        Host h;
        test::OwnedWave file;
        h.run(Op::Replace,file.path);
        REQUIRE(h.service->setRegion({123,132}).status==state::AcceptStatus::Accepted);
        REQUIRE(h.service->edit(0x202,-26).status==state::AcceptStatus::Accepted);
        h.process();
        REQUIRE(h.service->capturePattern().status==state::AcceptStatus::Accepted);
        h.process();
        auto prior=test::saved(h.host);
        REQUIRE(prior.captured.present);
        for(auto& p:state::factoryPresets())REQUIRE(h.service->requestMedia(Op::Factory,p.name));
        h.run(Op::Factory,"Meltdown");
        auto result=test::saved(h.host);
        REQUIRE(result.slices.count==9 && result.slices.requested==64);
        REQUIRE(result.captured==prior.captured && result.controls.values[*plugin::parameterIndex(0x202)]==-26);
        h.run(Op::Factory,"Unknown preset",sample::ImportStage::Failed);
        REQUIRE(h.service->preview().presetName.view()=="Meltdown");
        REQUIRE(h.service->resetToCapture().status==state::AcceptStatus::Accepted);
        h.process();
        REQUIRE(test::saved(h.host).controls==prior.controls);
    });
    failures+=test::run("demo browsing swaps sources and missing media never becomes a demo",[]{
        Host h;
        h.run(Op::Factory,"Aurora");
        auto original=test::saved(h.host);
        h.run(Op::Factory,"Ghost Choir");
        REQUIRE(h.service->preview().identity!=original.sample);
        original.media.referencedFile[0]^=1;
        Host missing;
        missing.restore(original);
        REQUIRE(missing.service->preview().availability==sample::MediaAvailability::Changed);
        missing.run(Op::Factory,"Meltdown");
        REQUIRE(missing.service->preview().availability==sample::MediaAvailability::Changed);
        REQUIRE(test::saved(missing.host).media==original.media);
    });
    return failures?1:0;
}

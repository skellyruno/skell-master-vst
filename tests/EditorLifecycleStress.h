#pragma once
// Skell host lifecycle release gate. Must be linked to the GUI VST3 format,
// run on the UI message thread and under an external process timeout.
// This test owns a real native peer, not a detached screenshot component.
#include <JuceHeader.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

namespace skelly::qa {
inline void stressHostedEditor(juce::AudioPluginInstance& plugin,double rate,int blockSize,int cycles) {
    using Clock=std::chrono::steady_clock;
    std::atomic<bool> stop{false},bad{false},playing{true},pausedAck{false};
    std::atomic<unsigned> blocks{0};
    const auto latency=plugin.getLatencySamples();
    struct Worker {
        std::atomic<bool>& stop;
        std::thread thread;
        ~Worker(){stop.store(true,std::memory_order_release);if(thread.joinable())thread.join();}
    } worker{stop,std::thread([&]{
        juce::AudioBuffer<float> audio(juce::jmax(2,plugin.getTotalNumOutputChannels()),blockSize);
        juce::MidiBuffer midi;
        double phase=0.;
        auto next=Clock::now();
        while(!stop.load(std::memory_order_acquire)) {
            if(!playing.load(std::memory_order_acquire)) {
                // Model a stopped host: no processBlock calls, but the
                // processor remains prepared and the GUI can still run.
                pausedAck.store(true,std::memory_order_release);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                next=Clock::now();
                continue;
            }
            pausedAck.store(false,std::memory_order_release);
            for(int i=0;i<blockSize;++i) {
                const float x=.22f*static_cast<float>(std::sin(phase));
                const float s=.08f*static_cast<float>(std::cos(phase*3.7));
                audio.setSample(0,i,x+s);audio.setSample(1,i,x-s);
                phase+=6.283185307179586*220./rate;
                if(phase>6.283185307179586)phase-=6.283185307179586;
            }
            midi.clear();
            plugin.processBlock(audio,midi);
            for(int c=0;c<audio.getNumChannels();++c)
                for(int i=0;i<blockSize;++i)
                    if(!std::isfinite(audio.getSample(c,i)))bad.store(true,std::memory_order_relaxed);
            blocks.fetch_add(1,std::memory_order_relaxed);
            next+=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(blockSize/rate));
            std::this_thread::sleep_until(next);
        }
    })};
    const auto pump=[](int ms){juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);};
    const auto setPlaying=[&](bool value) {
        playing.store(value,std::memory_order_release);
        const auto deadline=Clock::now()+std::chrono::seconds(2);
        while(pausedAck.load(std::memory_order_acquire)==value) {
            if(Clock::now()>=deadline)
                throw std::runtime_error("audio worker did not acknowledge transport state");
            pump(10);
        }
    };
    const auto requireProgress=[&](unsigned before,const char* context) {
        const auto deadline=Clock::now()+std::chrono::seconds(2);
        while(blocks.load(std::memory_order_relaxed)<=before) {
            if(Clock::now()>=deadline)throw std::runtime_error(context);
            pump(10);
        }
    };
    double maxCloseMs=0.;
    unsigned playingVisible=0,playingHidden=0,stoppedVisible=0,stoppedHidden=0;
    for(int i=0;i<cycles;++i) {
        // Four cases: close with active or stopped processing, and with
        // visible or hidden host parent. Preserve native parent lifetime.
        const bool active=(i%4)<2;
        const bool hidden=(i%2)!=0;
        setPlaying(active);
        const auto atOpen=blocks.load(std::memory_order_relaxed);
        auto* editor=plugin.createEditorIfNeeded();
        if(editor==nullptr)throw std::runtime_error("hosted editor creation failed");
        // The DAW owns the parent HWND/X11 window, and it must outlive
        // IPlugView::removed(). Destroying the host peer before deleting
        // the VST3 view violates that contract (observed X11 BadWindow).
        juce::Component parent;
        parent.setSize(juce::jmax(64,editor->getWidth()),juce::jmax(64,editor->getHeight()));
        auto destroy=[&] {
            editor->setVisible(false);
            plugin.editorBeingDeleted(editor);
            delete editor; // detach/release VST3 view while parent peer lives
            parent.setVisible(false);
            parent.removeFromDesktop();
        };
        try {
            parent.addToDesktop(juce::ComponentPeer::windowHasTitleBar|juce::ComponentPeer::windowHasCloseButton);
            parent.setVisible(true);
            editor->setTopLeftPosition(0,0);
            parent.addAndMakeVisible(editor);
            if(editor->getPeer()==nullptr)throw std::runtime_error("native host peer missing");
            pump(120);
            if(active)requireProgress(atOpen,"audio stopped while opening editor");
            else if(blocks.load(std::memory_order_relaxed)!=atOpen)
                throw std::runtime_error("stopped transport unexpectedly processed audio");
            const auto atHide=blocks.load(std::memory_order_relaxed);
            parent.setVisible(false);pump(90);
            if(active)requireProgress(atHide,"audio stopped while editor hidden");
            if(!hidden) {
                parent.setVisible(true);pump(90);
            }
        } catch(...) {destroy();throw;}
        const auto before=blocks.load(std::memory_order_relaxed);
        const auto start=Clock::now();
        destroy();
        const auto elapsed=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        maxCloseMs=std::max(maxCloseMs,elapsed);
        if(elapsed>1500.)throw std::runtime_error("editor teardown exceeded 1500ms");
        pump(60);
        if(active) {
            requireProgress(before,"audio stopped progressing after editor close");
            if(hidden)++playingHidden;else ++playingVisible;
        } else {
            if(blocks.load(std::memory_order_relaxed)!=before)
                throw std::runtime_error("editor close unexpectedly restarted stopped transport");
            if(hidden)++stoppedHidden;else ++stoppedVisible;
            setPlaying(true);
            requireProgress(before,"audio failed to restart after stopped editor close");
        }
        if(bad.load(std::memory_order_relaxed))throw std::runtime_error("non-finite audio during editor lifecycle");
        if(plugin.getLatencySamples()!=latency)throw std::runtime_error("editor changed host latency");
    }
    stop.store(true,std::memory_order_release);
    worker.thread.join();
    if(cycles>=4 && (!playingVisible || !playingHidden || !stoppedVisible || !stoppedHidden))
        throw std::runtime_error("editor lifecycle matrix incomplete");
    std::cout<<"EDITOR_LIFECYCLE PASS cycles="<<cycles<<" blocks="<<blocks.load()
             <<" playing_visible="<<playingVisible<<" playing_hidden="<<playingHidden
             <<" stopped_visible="<<stoppedVisible<<" stopped_hidden="<<stoppedHidden
             <<" max_close_ms="<<maxCloseMs<<std::endl;
}
}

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
    std::atomic<bool> stop{false},bad{false};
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
    double maxCloseMs=0.;
    for(int i=0;i<cycles;++i) {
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
            parent.setVisible(false);pump(30);
            parent.setVisible(true);pump(60);
        } catch(...) {destroy();throw;}
        const auto before=blocks.load(std::memory_order_relaxed);
        const auto start=Clock::now();
        destroy();
        const auto elapsed=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        maxCloseMs=std::max(maxCloseMs,elapsed);
        if(elapsed>1500.)throw std::runtime_error("editor teardown exceeded 1500ms");
        pump(60);
        if(blocks.load(std::memory_order_relaxed)<=before)throw std::runtime_error("audio stopped progressing after editor close");
        if(bad.load(std::memory_order_relaxed))throw std::runtime_error("non-finite audio during editor lifecycle");
        if(plugin.getLatencySamples()!=latency)throw std::runtime_error("editor changed host latency");
    }
    stop.store(true,std::memory_order_release);
    worker.thread.join();
    std::cout<<"EDITOR_LIFECYCLE PASS cycles="<<cycles<<" blocks="<<blocks.load()<<" max_close_ms="<<maxCloseMs<<std::endl;
}
}

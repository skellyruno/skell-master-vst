#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace skelly {
// Single audio producer, single editor consumer. Fixed-capacity mailbox:
// producer never overwrites a published frame while the editor reads it.
// Analysis is observational and cannot modify an audio buffer.
class MonitorCapture {
public:
    static constexpr std::size_t frames=4096;
    struct Snapshot {
        std::array<float,frames> inL{},inR{},outL{},outR{};
        double rate=48000.;
        std::uint32_t epoch=0;
    };
    void resetProducer() noexcept { used=0; }
    void push(const float* il,const float* ir,const float* ol,const float* or_,
              std::size_t count,double rate,std::uint32_t epoch) noexcept {
        if(working.rate!=rate || working.epoch!=epoch) {
            used=0;working.rate=rate;working.epoch=epoch;
        }
        while(count) {
            const auto n=std::min(count,frames-used);
            std::copy_n(il,n,working.inL.data()+used);
            std::copy_n(ir,n,working.inR.data()+used);
            std::copy_n(ol,n,working.outL.data()+used);
            std::copy_n(or_,n,working.outR.data()+used);
            used+=n;count-=n;il+=n;ir+=n;ol+=n;or_+=n;
            if(used==frames) {
                if(!ready.load(std::memory_order_acquire)) {
                    published=working;
                    ready.store(true,std::memory_order_release);
                }
                used=0;
            }
        }
    }
    bool consume(Snapshot& destination) noexcept {
        if(!ready.load(std::memory_order_acquire))return false;
        destination=published;
        ready.store(false,std::memory_order_release);
        return true;
    }
    static double correlation(const Snapshot& frame) noexcept {
        double l2=0.,r2=0.,lr=0.;
        for(std::size_t i=0;i<frames;++i) {
            const double l=frame.outL[i],r=frame.outR[i];
            l2+=l*l;r2+=r*r;lr+=l*r;
        }
        if(l2<1.e-12 || r2<1.e-12)return 0.;
        return std::clamp(lr/std::sqrt(l2*r2),-1.,1.);
    }
private:
    static_assert(std::atomic<bool>::is_always_lock_free,"Audio mailbox must be lock-free");
    Snapshot working{},published{};
    std::size_t used=0;
    std::atomic<bool> ready{false};
};
}

#pragma once
#include <algorithm>
#include <cmath>
namespace skelly {
// Side-only spatial expansion, no synthetic mono widening or added latency.
// Parallel high-pass residuals preserve dry center and protect low bass.
class DimensionalWidth {
public:
    void prepare(double rate) noexcept {
        rate=std::isfinite(rate)?std::clamp(rate,8000.,768000.):48000.;
        const auto pole=[rate](double hz){return -std::expm1(-6.283185307179586*hz/rate);};
        bass=pole(250.); air=pole(2600.);
        const double t=std::tan(3.141592653589793*1250./rate);
        ap=(t-1.)/(t+1.);
        energy=-std::expm1(-1./(.045*rate));
        attack=-std::expm1(-1./(.006*rate)); release=-std::expm1(-1./(.090*rate));
        reset();
    }
    void reset() noexcept { low1=low2=highLow=phaseState=mp=sp=fast=slow=0.; }
    void process(double& l,double& r,double amount,bool natural=false) noexcept {
        if(!std::isfinite(amount)||amount<=1.e-8) return;
        const double m=.5*(l+r),s=.5*(l-r);
        follow(mp,m*m,energy);follow(sp,s*s,energy);
        follow(fast,m*m,attack);follow(slow,m*m,release);
        follow(low1,s,bass);const double h=s-low1;
        follow(low2,h,bass);const double detail=h-low2;
        follow(highLow,detail,air);
        const double phase=ap*detail+phaseState;
        phaseState=detail-ap*phase;
        if(std::abs(phaseState)<1.e-28)phaseState=0.;
        const double guard=std::clamp((mp-sp)/(mp+sp+1.e-16)/.8,0.,1.);
        const double transient=1.-.18*std::clamp((fast-slow)/(slow+1.e-8),0.,2.);
        const double x=std::clamp(amount,0.,1.);
        // V26 uses direct side residual without an added phase-rotated branch.
        const double naturalGuard=std::clamp((mp-sp)/(.45*mp+sp+1.e-16),0.,1.);
        const double delta=natural ? x*naturalGuard*transient*(1.10*detail+.15*(detail-highLow))
            : x*(.7+.3*x)*guard*transient*(1.40*detail+.40*(detail-highLow)+.23*phase);
        l+=delta;r-=delta;
    }
private:
    static void follow(double& v,double x,double a) noexcept {v+=a*(x-v);if(std::abs(v)<1.e-28)v=0.;}
    double bass=0.,air=0.,ap=0.,energy=0.,attack=0.,release=0.;
    double low1=0.,low2=0.,highLow=0.,phaseState=0.,mp=0.,sp=0.,fast=0.,slow=0.;
};
}

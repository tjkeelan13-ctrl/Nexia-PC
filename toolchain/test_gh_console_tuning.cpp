#include "gh_console_tuning_policy.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace ghtune;
    assert(Parse("quality")==Preset::Quality && Parse("Quality")==Preset::Game && Parse("invalid")==Preset::Game);
    assert(Resolve(Preset::Game,"source",true,1920,1080).w==0);
    assert(Resolve(Preset::Automatic,"",true,1920,1080).w==0);
    assert(Resolve(Preset::Automatic,"source",false,1920,1080).w==0);
    assert(Resolve(Preset::Automatic,"goldsrc",true,1280,720).h==720);
    assert(Resolve(Preset::Automatic,"source",true,3840,2160).w==1920);
    assert(Resolve(Preset::Balanced,"source",false,1920,1080).h==900);
    assert(Resolve(Preset::Quality,"source",false,1920,900).w==1600);
    assert(Resolve(Preset::Performance,"source",false,1920,1080).w==1280);
    assert(Resolve(Preset::Quality,"source",true,1024,768).w==0);
    assert(ExplicitSize(L" -game valve -W 1280") && ExplicitSize(L"-height 900") && ExplicitSize(L"\"-WIDTH\" 1280"));
    assert(!ExplicitSize(L" -windowed -high -game hl2"));
    Calibration c;
    c.Begin(1000);
    for (unsigned i=1;i<=100;++i) c.Tick({500,-1000,960,-1280,1000+20*i,true},1000+20*i);
    assert(c.stage==Stage::Ready && c.peak.move==1000 && c.peak.look==1600);
    auto d=c.Recommendation();
    assert(d.move>c.peak.move && d.look>c.peak.look && d.move<d.look);
    c.Begin(3100); c.Tick({0,0,0,0,3110,true},3110);
    for (unsigned t=3120;t<3460;t+=10) c.Tick({0,0,0,0,3110,true},t);
    assert(c.stage==Stage::Rest);
    c.Tick({0,0,0,0,3110,true},3480); assert(c.stage==Stage::Interrupted);
    c.Begin(3600); c.Tick({0,0,0,0,3610,false},3610); assert(c.stage==Stage::Interrupted);
    c.Begin(4000); c.Tick({0,0,-32000,0,4016,true},4016); assert(c.stage==Stage::Moved);
    c.Begin(4200);
    for (unsigned i=1;i<=26;++i) c.Tick({0,0,0,0,4200+100*i,true},4200+100*i);
    assert(c.stage==Stage::Ready && c.Recommendation().move==655 && c.Recommendation().look==655);
    puts("Graphics mode selection, override priority, physical stick drift and stale-sample rejection passed");
}

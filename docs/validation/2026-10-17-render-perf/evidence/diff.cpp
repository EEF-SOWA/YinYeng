
#include "DSP/YinYengDSP.h"
#include "DSP/HarmonicEngine.h"
#include <cstdio>
#include <cstdint>
#include <cmath>
#include <vector>
#include <limits>
using namespace yinyeng;
static uint64_t s=0x9E3779B97F4A7C15ull;
static float rnd(){ s^=s<<13; s^=s>>7; s^=s<<17; return (float)((s>>11)*(1.0/9007199254740992.0))*2.f-1.f; }
static float sig(size_t n, double sr){
  size_t seg=(n/7919)%9; double t=n/sr;
  switch(seg){
    case 0: return 0.6f*std::sin(2*M_PI*997*t);
    case 1: return 0.f;                                   // silence
    case 2: return 0.3f;                                  // held DC -> collapsed spans
    case 3: return 1.4f*std::sin(2*M_PI*10000*t);         // hot HF
    case 4: return 0.05f*rnd();                           // quiet noise
    case 5: return (n%37<18)?0.9f:-0.9f;                  // square, held samples
    case 6: return (n%101==0)?std::numeric_limits<float>::quiet_NaN():0.5f*std::sin(2*M_PI*60*t);
    case 7: return 2.5f*rnd();                            // overdriven noise
    default: return 0.4f*std::sin(2*M_PI*440*t)+0.4f*std::sin(2*M_PI*6100*t);
  }
}
int main(int argc,char**argv){
  FILE*f=fopen(argv[1],"wb");
  const double rates[]={48000,96000,192000,44100*4};
  for(double sr:rates){
    Processor p; p.prepare(sr,1024, sr>100000? sr/4: sr); p.setStereoComponentTolerance(1.045f);
    std::vector<float> L(1024),R(1024); size_t n=0; int blk=0;
    for(int b=0;b<700;++b){
      Parameters q; int ph=b%14;
      q.yin = (ph<3)?0.f:(ph<6? (ph-3)/3.f : 1.f-((ph%5)/5.f));
      q.yang= (ph%4==0)?0.f:((ph*0.13f)-std::floor(ph*0.13f));
      q.inputDb=(float)((b%5)*3-3); q.mix=(b%3)?1.f:0.6f; q.autoGain=(b%2); q.analogFinish=(b%6==0);
      q.antialias = (b%9)!=4; q.bypass=(b==333);
      p.setParameters(q);
      size_t bs = (size_t)(1+ (b*131)%1024);
      for(size_t i=0;i<bs;++i){ L[i]=sig(n+i,sr); R[i]=0.7f*sig(n+i+13,sr)+0.01f*rnd(); }
      bool mono = (b%11)==7;
      if(mono) p.processStereo(L.data(),L.data(),bs); else p.processStereo(L.data(),R.data(),bs);
      fwrite(L.data(),4,bs,f); if(!mono) fwrite(R.data(),4,bs,f);
      n+=bs; ++blk;
      if(b==500) p.reset();
    }
  }
  // Direct engine: ADAA2 toggling, antialias toggling, macro zero crossings.
  for(int variant=0;variant<2;++variant){
    HarmonicEngine e; e.prepare(variant?96000:48000); size_t n=0;
    for(int b=0;b<400;++b){
      e.setAdaa2Enabled((b%7)!=3); e.setAntialiasing((b%13)!=5);
      for(int i=0;i<257;++i,++n){
        float y=(b%10<2)?0.f:0.5f+0.5f*std::sin(n*0.001f), g=(b%8==1)?0.f:0.8f;
        e.setMacros(y,g); e.setLinkedEnvelopeMagnitude((b%5==0)?-1.f:std::abs(sig(n,48000)));
        float o=e.process(sig(n,48000)); fwrite(&o,4,1,f);
      }
      if(b==200) e.reset();
    }
  }
  fclose(f); return 0;
}

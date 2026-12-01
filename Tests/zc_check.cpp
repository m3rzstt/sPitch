// Pulse-spacing frequency check: harmonic test voice, output glottal pulses are located (local maxima) and their
// mean spacing over ~1.8 s gives the exact average output F0.
#include "../Source/VocalEngine.h"
#include <cstdio>
using namespace sp;
int main(){
  const double sr=48000, PI=3.14159265358979;
  for (double f : {104.0, 135.0, 330.0, 450.0, 705.0}) {
    VocalEngine e; e.prepare(sr,1); EngineParams p; p.retuneMs=0; p.humanize=0; p.vibrato=0; e.setParams(p);
    std::vector<float> x((size_t)(sr*3)), w(x.size()), d(x.size());
    double ph=0; for(size_t i=0;i<x.size();++i){ ph+=2*PI*f/sr; double s=0; for(int h=1;h<=20;++h) s+=std::sin(h*ph)/h; x[i]=0.2f*(float)s; }
    const float* ip[1]={x.data()}; float* wp[1]={w.data()}; float* dp[1]={d.data()}; e.process(ip,wp,dp,(int)x.size());
    const double m=69+12*std::log2(f/440.0), tgt=std::round(m), tf=440*std::pow(2.0,(tgt-69)/12), per=sr/tf;
    double first=-1,last=-1; int n=0; long lastIdx=-100000;
    for(size_t i=(size_t)sr+2; i<(size_t)(sr*2.8); ++i)
      if(w[i]>w[i-1] && w[i]>=w[i+1] && w[i]>0.5f*0.2f*2.0f && (long)i-lastIdx>0.7*per){
        double a=w[i-1],b=w[i],c=w[i+1]; double sh=0.5*(a-c)/(a-2*b+c); double tt=(double)i+sh; if(first<0) first=tt; last=tt; ++n; lastIdx=(long)i; }
    const double fo=sr*(n-1)/(last-first);
    std::printf("in %.1f Hz -> pulses %d, mean pulse rate %.3f Hz, nearest note %.3f Hz, error %.2f ct\n", f, n, fo, tf, 1200*std::log2(fo/tf));
  }
}

// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Leo Kuroshita (@kurogedelic)
// Offline render of a 16-step pattern through Open303 (MIT). Writes out/test.wav and prints CPU cost.
#include "rosic_Open303.h"
#include <cstdio>
#include <cstdint>
#include <vector>
#include <chrono>
using namespace rosic;
int main(){
  const int SR=44100; const double bpm=130; const int bars=4;
  Open303 s; s.setSampleRate(SR); s.setWaveform(1.0); s.setCutoff(500); s.setResonance(70);
  s.setEnvMod(60); s.setDecay(300); s.setAccent(50); s.setVolume(-6);
  struct St{int note;bool acc,slide,rest;};
  St pat[16]={{36,0,0,0},{36,0,0,0},{48,1,0,0},{0,0,0,1},{36,0,0,0},{39,0,1,0},{43,1,1,0},{0,0,0,1},
              {36,0,0,0},{36,0,0,0},{51,1,0,0},{48,0,1,0},{36,0,0,0},{0,0,0,1},{43,0,0,0},{46,1,1,0}};
  int spStep=(int)(SR*60.0/bpm/4);
  std::vector<int16_t> pcm; int held=-1;
  auto t0=std::chrono::steady_clock::now();
  for(int b=0;b<bars;b++) for(int i=0;i<16;i++){
    St&p=pat[i];
    int n=spStep;
    if(!p.rest){ s.noteOn(p.note, p.acc?127:64, 0); }
    // legato: release previous note only after the new one started (slide)
    if(held>=0 && !p.rest) s.noteOn(held,0,0);
    if(!p.rest) held=p.note;
    int gate = p.slide? n : (int)(n*0.6);
    for(int k=0;k<n;k++){
      if(k==gate && held>=0 && !pat[(i+1)%16].slide){ s.noteOn(held,0,0); held=-1; }
      double y=s.getSample(); if(y>1)y=1; if(y<-1)y=-1; pcm.push_back((int16_t)(y*30000));
    }
  }
  double sec=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  double audio=pcm.size()/(double)SR;
  printf("rendered %.2fs audio in %.3fs  (x%.1f realtime, %.1f%% of one core)\n",audio,sec,audio/sec,100*sec/audio);
  FILE*f=fopen("out/test.wav","wb"); uint32_t dl=pcm.size()*2, rl=36+dl, sr=SR, br=SR*2; uint16_t fm=1,ch=1,ba=2,bp=16; uint32_t fl=16;
  fwrite("RIFF",1,4,f);fwrite(&rl,4,1,f);fwrite("WAVEfmt ",1,8,f);fwrite(&fl,4,1,f);fwrite(&fm,2,1,f);fwrite(&ch,2,1,f);
  fwrite(&sr,4,1,f);fwrite(&br,4,1,f);fwrite(&ba,2,1,f);fwrite(&bp,2,1,f);fwrite("data",1,4,f);fwrite(&dl,4,1,f);
  fwrite(pcm.data(),2,pcm.size(),f);fclose(f);
}

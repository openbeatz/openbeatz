// Renders single notes (F1..C7, 5 velocities, 8 s, mono) for comparing against reference recordings
// with compare_reference.py. Build: c++ -std=c++17 -O2 -I .. render_notes.cpp -o render_notes
// Run: ./render_notes <preset> <out_dir>   (files O_<note>_<layer>.wav, layer 1 = hardest)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "EPianoEngine.h"
#include <pmmintrin.h>
#include <cstdio>
#include <vector>
#include <string>
using namespace openbeat::epiano;
static void wav(const std::string& path, std::vector<float>& L){FILE*f=fopen(path.c_str(),"wb");uint32_t n=L.size(),d=n*2;auto u32=[&](uint32_t v){fwrite(&v,4,1,f);};auto u16=[&](uint16_t v){fwrite(&v,2,1,f);};fwrite("RIFF",1,4,f);u32(36+d);fwrite("WAVEfmt ",1,8,f);u32(16);u16(1);u16(1);u32(48000);u32(96000);u16(2);u16(16);fwrite("data",1,4,f);u32(d);for(uint32_t i=0;i<n;i++){int16_t l=lround(std::clamp(L[i],-1.f,1.f)*32767);fwrite(&l,2,1,f);}fclose(f);}
int main(int argc,char**argv){_MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
 int preset=argc>1?atoi(argv[1]):3; std::string out=argc>2?argv[2]:".";
 const int notes[]={29,35,40,45,50,55,59,62,65,71,76,81,86,91,96};
 const int vels[]={127,110,84,60,30}; // layer 1..5
 for(int note:notes) for(int li=0;li<5;li++){
  Engine e; e.prepare(48000); e.loadPreset(preset); e.setParam(Chorus,0); e.setParam(TremDepth,0); e.setParam(Spread,0);
  int len=48000*8; std::vector<float>L(len),R(len); e.noteOn(note,vels[li]);
  for(int p=0;p<len;p+=480) e.render(&L[p],&R[p],480);
  for(int i=0;i<len;i++) L[i]=0.5f*(L[i]+R[i]);
  char nm[64]; snprintf(nm,64,"/O_%03d_%d.wav",note,li+1); wav(out+nm,L);
 }}

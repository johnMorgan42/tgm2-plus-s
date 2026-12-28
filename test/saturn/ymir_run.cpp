// run disc.cue bios.bin backup.bin script out_dir frames [cart]
// script lines: "frame port buttons-hex hold" ; "frame shot name" ; "frame poke address value" ; "frame reg number value" (hex, adds a
//   write to the game's sound chip) ; saves shots as ppm and the sound as audio.raw. Prints when done.
// environment (addresses in hex, from sh-elf-nm): QH=_snd_head QQ=_snd_queue logs the sound chip writes to writes.txt, for
//   test/sound/opl4.c ; SHOW="addresses" prints variables ; FLICK=1 reports pictures that differ for one refresh ;
//   DUMP=file saves high work RAM, sound RAM as file.snd and low work RAM as file.low
//   WATCH="addresses" prints a variable whenever it changes ; ASSIST=n clears lines and raises the level by n every 100 frames
#include <fstream>
#include <ymir/sys/saturn.hpp>
#include <ymir/media/loader/loader.hpp>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <map>
#include <set>
using namespace ymir;
int main(int c,char**v){
  auto s=std::make_unique<Saturn>(); std::ifstream b(v[2],std::ios::binary); std::vector<uint8> ipl(std::istreambuf_iterator<char>(b),{}); ipl.resize(sys::kIPLSize);
  s->LoadIPL(std::span<uint8,sys::kIPLSize>(ipl)); std::error_code e; s->LoadInternalBackupMemoryImage(v[3],false,e); if(e) fprintf(stderr,"backup: %s\n",e.message().c_str());
  s->configuration.swRenderer.threadedVDP1=false; s->configuration.audio.threadedSCSP=false;
  if(c>7) s->InsertCartridge<cart::DRAM32MbitCartridge>();
  if(getenv("CACHE")) s->EnableSH2CacheEmulation(true);
  media::Disc d; if(!media::LoadDisc(v[1],d,true,[](media::MessageType,std::string m){})) {puts("no disc");return 1;} s->LoadDisc(std::move(d));
  struct P{int f,to;uint16 m;}; std::vector<P> ps[2]; std::map<int,std::string> shots; std::map<int,std::vector<std::pair<uint32,uint32>>> pokes; std::map<int,std::vector<uint32>> regs; std::ifstream sc(v[4]); std::string l;
  while(std::getline(sc,l)){std::istringstream i(l);int f;std::string a;if(!(i>>f>>a))continue; if(a=="shot"){i>>a;shots[f]=a;} else if(a=="reg"){std::string x,y;i>>x>>y;regs[f].push_back((uint32)strtoul(x.c_str(),0,16)<<8|strtoul(y.c_str(),0,16));} else if(a=="poke"){std::string x,y;i>>x>>y;pokes[f].push_back({(uint32)strtoul(x.c_str(),0,16),(uint32)strtoul(y.c_str(),0,16)});} else {std::string m;int h;i>>m>>h;ps[atoi(a.c_str())-1].push_back({f,f+h,(uint16)strtol(m.c_str(),0,16)});}}
  static int fr=0; static std::vector<uint32> img; static uint32 W,H;
  s->VDP.SetSoftwareRenderCallback({nullptr,[](uint32*fb,uint32 w,uint32 h,void*){img.assign(fb,fb+w*h);W=w;H=h;}});
  struct Ctx{std::vector<P>*p;}; static Ctx ctx[2]={{&ps[0]},{&ps[1]}};
  auto rep=[](peripheral::PeripheralReport&r,void*u){uint16 m=0;for(auto&p:*((Ctx*)u)->p)if(fr>=p.f&&fr<p.to)m|=p.m; r.report.controlPad.buttons=(peripheral::Button)(uint16)~m;};
  auto&p1=s->SMPC.GetPeripheralPort1();auto&p2=s->SMPC.GetPeripheralPort2(); p1.SetPeripheralReportCallback({&ctx[0],rep});p2.SetPeripheralReportCallback({&ctx[1],rep}); p1.ConnectControlPad(); if(!getenv("ONEPAD")) p2.ConnectControlPad();
  static std::vector<int16_t> au; s->SCSP.SetSampleCallback({nullptr,[](sint16 l,sint16 r,void*){au.push_back(l);au.push_back(r);}});
  uint32 qh=getenv("QH")?strtoul(getenv("QH"),0,16)&0xFFFFF:0,qq=getenv("QQ")?strtoul(getenv("QQ"),0,16)&0xFFFFF:0,qt=0; FILE*ql=qh?fopen((std::string(v[5])+"/writes.txt").c_str(),"w"):0;
  s->Reset(true); int n=atoi(v[6]);
  for(fr=0;fr<n;fr++){ for(uint32 r:regs[fr]){auto*m=&s->mem.WRAMHigh[0]; uint32 h=m[qh]<<24|m[qh+1]<<16|m[qh+2]<<8|m[qh+3]; uint32 a=qq+(h&1023)*2; m[a]=r>>8;m[a+1]=r; h++; for(int k=0;k<4;k++)m[qh+k]=h>>(24-8*k);} for(auto&q:pokes[fr])for(int k=0;k<4;k++)s->mem.WRAMHigh[(q.first+k)&0xFFFFF]=q.second>>(24-8*k); s->RunFrame(); if(ql){auto*m=&s->mem.WRAMHigh[0]; uint32 h=m[qh]<<24|m[qh+1]<<16|m[qh+2]<<8|m[qh+3]; if(h<qt||h-qt>1024)qt=h>1024?h-1024:0; if(fr<60)qt=h>5000000?0:h; for(;qt<h;qt++){uint32 a=qq+(qt&1023)*2; fprintf(ql,"%zu %x %x\n",au.size()/2,m[a],m[a+1]);}} if(getenv("ASSIST")&&fr%100==0){ static const uint32 fld[2]={0x18608,0x18c38},lev[2]={0x4bba,0x4f6e}; for(int k=0;k<2;k++){ auto*q=&s->mem.WRAMHigh[0x60000]; if(q[fld[k]+1]!=1||q[fld[k]+73]!=1)continue; for(int y=1;y<21;y++)for(int c=1;c<11;c++){auto*z=q+fld[k]+y*72+c*6; for(int b=0;b<6;b++)z[b]=0; if(y<4)z[1]=0x12;} int y=q[lev[k]]<<8|q[lev[k]+1]; if(y>0&&y<990){y+=atoi(getenv("ASSIST"));q[lev[k]]=y>>8;q[lev[k]+1]=y;} } } if(getenv("WATCH")){ static std::vector<uint32> old; std::istringstream i(getenv("WATCH")); std::string a; size_t j=0; while(i>>a){uint32 x=strtoul(a.c_str(),0,16)&0xFFFFF; auto*m=&s->mem.WRAMHigh[x]; uint32 q=m[0]<<24|m[1]<<16|m[2]<<8|m[3]; if(old.size()<=j)old.push_back(q+1); if(old[j]!=q){printf("%d %s=%x\n",fr,a.c_str(),q);old[j]=q;} j++;} } if(getenv("FLICK")&&W){ static std::vector<uint32> h[2]; if(h[1].size()==img.size()&&h[0].size()==img.size()){ int a=0,b=0; for(size_t i=0;i<img.size();i++){a+=(img[i]&0xFFFFFF)!=(h[1][i]&0xFFFFFF)&&(h[1][i]&0xFFFFFF)!=(h[0][i]&0xFFFFFF); b+=(img[i]&0xFFFFFF)!=(h[0][i]&0xFFFFFF)&&(h[1][i]&0xFFFFFF)!=(h[0][i]&0xFFFFFF);} int same=a-0; if(a>400&&b*4<a){ printf("flicker at %d: %d changed, %d stayed so\n",fr-1,a,b); static int k=0; if(k++<6) for(int j=0;j<3;j++){ FILE*o=fopen((std::string(v[5])+"/f"+std::to_string(fr-2+j)+".ppm").c_str(),"wb"); fprintf(o,"P6 %u %u 255\n",W,H); for(uint32 p:(j<2?h[j]:std::vector<uint32>(img.begin(),img.end()))){fputc(p&255,o);fputc(p>>8&255,o);fputc(p>>16&255,o);} fclose(o);} } } h[0].swap(h[1]); h[1].assign(img.begin(),img.end()); } auto it=shots.find(fr); if(it!=shots.end()&&W){ FILE*o=fopen((std::string(v[5])+"/"+it->second+".ppm").c_str(),"wb"); fprintf(o,"P6 %u %u 255\n",W,H); for(uint32 p:img){fputc(p&255,o);fputc(p>>8&255,o);fputc(p>>16&255,o);} fclose(o);} }
  {FILE*o=fopen((std::string(v[5])+"/audio.raw").c_str(),"wb");fwrite(au.data(),2,au.size(),o);fclose(o);} if(ql)fclose(ql);
  if(getenv("DUMP")){std::ofstream w(std::string(getenv("DUMP"))+".snd",std::ios::binary); s->SCSP.DumpWRAM(w);FILE*o=fopen(getenv("DUMP"),"wb");fwrite(&s->mem.WRAMHigh[0],1,0x100000,o);fclose(o); o=fopen((std::string(getenv("DUMP"))+".low").c_str(),"wb");fwrite(&s->mem.WRAMLow[0],1,0x100000,o);fclose(o);}
  if(getenv("SHOW")){std::istringstream i(getenv("SHOW")); std::string a; while(i>>a){uint32 x=strtoul(a.c_str(),0,16)&0xFFFFF; auto*m=&s->mem.WRAMHigh[x]; printf("%s=%u ",a.c_str(),m[0]<<24|m[1]<<16|m[2]<<8|m[3]);} puts("");}
  printf("ran %d frames %ux%u slave %d\n",fr,W,H,(int)s->slaveSH2Enabled); return 0; }

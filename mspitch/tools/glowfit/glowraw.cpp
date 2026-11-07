// raw f32 stereo interleaved: stdin -> stdout through mspitch::Enhancer. args: sr lift depth knee air b0 b1 b2 b3 xl xm xa speed warmth
#include "mspitch/dsp/Enhancer.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
int main(int c,char**v){using namespace mspitch;Enhancer::Settings s;s.autoGain=false;double sr=atof(v[1]);s.liftDb=atof(v[2]);s.depthDb=atof(v[3]);s.knee=atof(v[4]);s.airMult=atof(v[5]);
 s.band={atof(v[6]),atof(v[7]),atof(v[8]),atof(v[9])};s.xLowHz=atof(v[10]);s.xMidHz=atof(v[11]);s.xAirHz=atof(v[12]);s.speed=atoi(v[13]);s.warmth=c>14?atof(v[14]):0;s.attackMs=c>15?atof(v[15]):0;s.releaseMs=c>16?atof(v[16]):0;double og=c>17?atof(v[17]):0;s.outputDb=og;auto A=[&](int k,double d){return c>k?atof(v[k]):d;};s.busRatio=A(28,1);s.busThrDb=A(29,-30);s.busKneeDb=A(30,6);s.busAttackMs=A(31,5);s.busReleaseMs=A(32,100);s.busRmsMs=A(33,10);s.emphDb=A(34,0);s.emphHz=A(35,2000);s.detEmphDb=A(36,0);if(c>26)s.softLiftDb=atof(v[26]);if(c>27)s.softDepthDb=atof(v[27]);for(int b=0;b<4;b++){if(c>18+b)s.bandTime[b]=atof(v[18+b]);if(c>22+b)s.bandDepthDb[b]=atof(v[22+b]);}
 Enhancer e;e.prepare(sr);e.set(s);std::vector<float> buf;float x[1024];size_t n;while((n=fread(x,4,1024,stdin))>0)buf.insert(buf.end(),x,x+n);
 size_t fr=buf.size()/2;std::vector<float>l(fr),r(fr);for(size_t i=0;i<fr;i++){l[i]=buf[2*i];r[i]=buf[2*i+1];}
 for(size_t i=0;i<fr;i+=512){float*ch[2]={l.data()+i,r.data()+i};e.process(ch,2,(int)std::min<size_t>(512,fr-i));}
 for(size_t i=0;i<fr;i++){buf[2*i]=l[i];buf[2*i+1]=r[i];}fwrite(buf.data(),4,buf.size(),stdout);}

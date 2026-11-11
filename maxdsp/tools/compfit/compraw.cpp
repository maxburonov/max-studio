// raw f32 stereo stdin -> stdout through maxdsp::CompModel. args: sr inputDb thr ratio knee atk rel slowA slowR progRel rmsMs scHz h2 h3 colourGr lowSh highSh makeup [memAmount memThr memAtk memRel memMax [inSat inSatAsym]]
#include "maxdsp/CompModel.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
int main(int c,char**v){using namespace maxdsp;CompModel::Params p;double sr=atof(v[1]);int i=2;auto a=[&]{return atof(v[i++]);};
 p.inputDb=a();p.thresholdDb=a();p.ratio=a();p.kneeDb=a();p.attackMs=a();p.releaseMs=a();p.slowAttackMs=a();p.slowReleaseMs=a();p.programRelease=a();p.rmsMs=a();p.scHz=a();
 p.h2=a();p.h3=a();p.colourGrDb=a();p.lowShelfDb=a();p.highShelfDb=a();p.makeupDb=a();
 if(c>=24){p.memAmount=a();p.memThresholdDb=a();p.memAttackMs=a();p.memReleaseMs=a();p.memMaxDb=a();}
 if(c>=26){p.inSat=a();p.inSatAsym=a();}
 CompModel m;m.prepare(sr);m.set(p);std::vector<float> buf;float x[1024];size_t n;while((n=fread(x,4,1024,stdin))>0)buf.insert(buf.end(),x,x+n);
 size_t fr=buf.size()/2;std::vector<float>l(fr),r(fr);for(size_t k=0;k<fr;k++){l[k]=buf[2*k];r[k]=buf[2*k+1];}
 for(size_t k=0;k<fr;k+=512){float*ch[2]={l.data()+k,r.data()+k};m.process(ch,2,(int)std::min<size_t>(512,fr-k));}
 for(size_t k=0;k<fr;k++){buf[2*k]=l[k];buf[2*k+1]=r[k];}fwrite(buf.data(),4,buf.size(),stdout);}

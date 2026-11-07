// the Dop361 class as Max Glow runs it at the default: out = x + 1/4 effect, then 32 samples late. f32 stereo in/out
#include "mspitch/dsp/Dop361.h"
#include <cstdio>
#include <vector>
int main(){ mspitch::Dop361 d; d.prepare(48000, mspitch::Dop361::fitDefault());
 std::vector<float> b; float v; while(fread(&v,4,1,stdin)==1) b.push_back(v); size_t n=b.size()/2;
 std::vector<float> l(n),r(n); for(size_t i=0;i<n;i++){l[i]=b[2*i];r[i]=b[2*i+1];}
 std::vector<float> el=l, er=r; float* ch[2]={el.data(),er.data()}; d.process(ch,2,(int)n);
 std::vector<float> out(2*n,0.f); for(size_t i=0;i+32<n;i++){out[2*(i+32)]=l[i]+0.25f*el[i]; out[2*(i+32)+1]=r[i]+0.25f*er[i];}
 fwrite(out.data(),4,out.size(),stdout);}

// A Dolby-A-type model (public structure: 4 bands, each a side chain with a level-dependent gain, added to the input),
// fitted to the reference by measurements. raw mono f64 stdin -> stdout. args: sr then the parameters:
//  k  f1 q1 f3 q3 f4 q4   then per band (4x): c th p r atkMs relMs   then det (0 = |x| average, 1 = rms) fb (0 ff, 1 feedback)
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
struct Biq { double b0,b1,b2,a1,a2,z1=0,z2=0; double run(double x){double y=b0*x+z1; z1=b1*x-a1*y+z2; z2=b2*x-a2*y; return y;} };
static Biq rbj(bool lp,double f,double q,double sr){double w=2*M_PI*f/sr,c=cos(w),s=sin(w),al=s/(2*q),a0=1+al;Biq b;
 if(lp){b.b0=(1-c)/2/a0;b.b1=(1-c)/a0;b.b2=(1-c)/2/a0;}else{b.b0=(1+c)/2/a0;b.b1=-(1+c)/a0;b.b2=(1+c)/2/a0;}
 b.a1=-2*c/a0;b.a2=(1-al)/a0;return b;}
int main(int argc,char**argv){
 double sr=atof(argv[1]); std::vector<double> P; for(int i=2;i<argc;i++)P.push_back(atof(argv[i]));
 double k=P[0]; Biq lp1=rbj(true,P[1],P[2],sr), hp3=rbj(false,P[3],P[4],sr), hp4=rbj(false,P[5],P[6],sr);
 struct B{double c,th,p,r,ka,kr,env=0,g=0;} b[4];
 for(int i=0;i<4;i++){const double* q=&P[7+6*i]; b[i].c=q[0];b[i].th=q[1];b[i].p=q[2];b[i].r=q[3];
  b[i].ka=1-exp(-1.0/(q[4]*0.001*sr)); b[i].kr=1-exp(-1.0/(q[5]*0.001*sr)); b[i].g=b[i].c;}
 int det=(int)P[31], fb=(int)P[32];
 // a wide-band compressor: pos 0 = before the bands, 1 = on the output, 2 = on the sum of the side chains
 int cpos=P.size()>33?(int)P[33]:-1; double cthr=P.size()>34?P[34]:0, crat=P.size()>35?P[35]:1, cknee=P.size()>36?P[36]:6,
   cka=P.size()>37?1-exp(-1.0/(P[37]*0.001*sr)):1, ckr=P.size()>38?1-exp(-1.0/(P[38]*0.001*sr)):1, cmk=P.size()>40?pow(10,P[40]/20):1;
 int crms=P.size()>39?(int)P[39]:1; double cenv=0;
 auto comp=[&](double v){ double d=crms? v*v : fabs(v); cenv+=(d>cenv?cka:ckr)*(d-cenv);
   double lv=10*log10((crms? cenv*2 : cenv*cenv*2.4674)+1e-30);   // a sine's peak level in dB (0 dB = amplitude 1)
   double o=lv-cthr, gr=0; if(2*o<-cknee) gr=0; else if(2*o>cknee) gr=o*(1/crat-1); else gr=(1/crat-1)*(o+cknee/2)*(o+cknee/2)/(2*cknee);
   return v*pow(10,gr/20)*cmk; };
 std::vector<double> x; double v; while(fread(&v,8,1,stdin)==1)x.push_back(v);
 std::vector<double> y(x.size());
 for(size_t n=0;n<x.size();n++){
  double xin=cpos==0? comp(x[n]) : x[n];
  double s1=lp1.run(xin), s3=hp3.run(xin), s4=hp4.run(xin); double band[4]={s1,xin-s1-s3,s3,s4};
  double out=xin, side=0;
  for(int i=0;i<4;i++){B&bb=b[i];
   double src=fb? bb.g*band[i]/bb.c : band[i];
   double d=det? src*src : fabs(src);
   bb.env+= (d>bb.env? bb.ka:bb.kr)*(d-bb.env);
   double e=det? sqrt(bb.env)*1.41421356 : bb.env*1.5707963;   // a sine's amplitude from either detector
   bb.g=bb.c*pow(1+pow(e/bb.th,bb.p),-bb.r/bb.p);
   side+=bb.g*band[i];}
  if(cpos==2) side=comp(side);
  out+=side;
  y[n]=k*(cpos==1? comp(out) : out);}
 fwrite(y.data(),8,y.size(),stdout);}

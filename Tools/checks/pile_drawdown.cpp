// Offline check of how a yard pile draws down (Dec 7): build with
//   g++ -std=c++17 -O2 -I Gem/Source Tools/checks/pile_drawdown.cpp Gem/Source/Sim/Ground.cpp -o /tmp/pile && /tmp/pile
// It prints the pile as it ends: it should stay a cone (the game's loader in TestLineComponent::SyncPilePatches).
#include "Sim/Ground.h"
#include <cmath>
#include <cstdio>
#include <algorithm>
using namespace IronHorizon::Sim;
int main(){
  const double cell=1.0, R0=22, H0=15; const int n=int(2.3*R0/cell)+2, nz=int(H0*1.15/cell)+3;
  Ground gr(n,n,nz,cell); const Material mat=Material::Coal; const double dens=Info(mat).density;
  const double mid=n*0.5, share=0.54, s=std::cbrt(share), R=R0*s, H=H0*s;
  for(int j=0;j<n;++j)for(int i=0;i<n;++i){double d=std::hypot((i+.5-mid)*cell,(j+.5-mid)*cell);double top=d<R?H*(1-d/R)+0.3:0;int full=int(top/cell);
    if(full>0)gr.FillBox(i,i,j,j,0,std::min(full,nz)-1,mat);double part=top/cell-full;if(part>0.02&&full<nz){gr.At(i,j,full)=Cell{mat,float(part),0,float(dens),1};}}
  printf("start %.0f m3, peak %.1f\n",gr.Mass()/dens,gr.Surface(int(mid),int(mid)));
  int digs=0; const double maxV=M_PI*R0*R0*H0/3, target=0.2*maxV; const double base=-M_PI/2; // rail toward -y
  for(int step=0;step<400;++step){
    double vol=gr.Mass()/dens;
    if(vol>target+2){for(int b=0;b<2;++b){double peak=0;for(int j=0;j<n;++j)for(int i=0;i<n;++i)peak=std::max(peak,gr.Surface(i,j));
      const double want=(digs%2)?0.4:std::min(2.0,std::max(0.8,peak*0.5));double fi=mid,fj=mid,top=0;
      {const double ang=digs*2.39996; const double dx=cos(ang),dy=sin(ang);   // the golden angle: round the pile evenly
        for(double t=mid-1;t>=0;t-=0.5){double i=mid+dx*t,j=mid+dy*t;double h=gr.Surface(int(i),int(j));if(h<want&&t>0.5)continue;top=h;fi=i;fj=j;break;}}
      ++digs; if(top<0.35)break; double kg=gr.Dig(fi,fj,std::max(0.3,(top-0.9)/cell),1.8/cell,false);
      if(step%25==0&&b==0)printf("step %d dig at %.1f %.1f top %.1f took %.1f m3 peak %.1f\n",step,fi,fj,top,kg/dens,peak);}}
    for(int k=0;k<30;++k)gr.Settle(2);   // ~30 frames between syncs
  }
  printf("end %.0f m3 (aim %.0f), peak %.1f\n",gr.Mass()/dens,target,gr.Surface(int(mid),int(mid)));
  for(int j=0;j<n;j+=3){for(int i=0;i<n;i+=2){double h=gr.Surface(i,j);putchar(h<0.5?'.':h<2?'-':h<5?'+':h<8?'o':'#');}putchar('\n');}
}

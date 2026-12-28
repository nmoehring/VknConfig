#include "VoxPerson.hpp"
#include <cstdio>
using namespace voxigen;
int main(){
 const double d=3.14159265/180; const Vec3 X{1,0,0},Y{0,1,0},Z{0,0,1};
 for(double tone: {0.0,0.03}) for(int how=0;how<3;++how){
  Person p{[](double,double){return 0.0;},static_cast<Person::Look>(1)}; Rig&r=p.rig(); const double w=r.mass()*Person::GRAVITY;
  // lie down: turn all about the hips
  const Quat turn = how==0? about(X,90*d) : how==1? about(Z,90*d) : about(Z,-90*d);
  const Vec3 c=r.parts[0].at; for(auto&q:r.parts){ const Vec3 o=q.at-c; q.at=Vec3{0,7,0}+turned(turn,o); q.turn=turn*q.turn; q.speed={};q.spin={}; }
  const auto rest=[&](int i,Vec3 v,double t){ r.joints[i].rest=v*d; r.joints[i].tone=tone*t*w; };
  for(size_t i=1;i<r.joints.size();++i){ auto&j=r.joints[i]; j.strong=j.stiff=1e-6; }
  const int LT=Person::LeftThigh, LA=Person::LeftArm;
  rest(Person::Chest,{0,0,-12},6); rest(Person::Head,{0,0,-12},1);
  for(int l=0;l<2;++l){ const int g=LT+Person::LEG*l; const double s=l?1:-1; rest(g,{-6*s,0,45},6.5); rest(g+1,{0,0,-55},6); rest(g+2,{0,0,-15},3); rest(g+3,{0,0,5},.7); rest(LA+2*l,{-12*s,0,35},2); rest(LA+2*l+1,{0,0,60},1);}  
  for(int i=0;i<600;++i) Rig::step({&r},{1},{},Person::FRAME,14);
  const auto fwd=[&](int a,int b){ const Quat q=back(r.parts[b].turn)*r.parts[a].turn; const Vec3 u=turned(q,Y); return std::atan2(-u.x,u.y)/d; };
  const char*N[]={"side","back","front"}; double fast=0; for(auto&q:r.parts) fast=std::max(fast,length(q.speed));
  printf("%s tone %.2f hip %.0f/%.0f knee %.0f/%.0f arm %.0f/%.0f elbow %.0f/%.0f back %.0f still %.2f|",N[how],tone,fwd(LT,0),fwd(LT+Person::LEG,0),-fwd(LT+1,LT),-fwd(LT+1+Person::LEG,LT+Person::LEG),fwd(LA,1),fwd(LA+2,1),fwd(LA+1,LA),fwd(LA+3,LA+2),fwd(1,0),fast);
  for(size_t i=0;i<r.parts.size();++i){auto&q=r.parts[i]; Vec3 a=q.at,b; if(i){ a=q.at+turned(q.turn,r.joints[i].self-q.center); b=q.at*2.0-a; } else { const Vec3 u=turned(q.turn,Vec3{0,0,2}); a=q.at-u; b=q.at+u; } printf("%.2f,%.2f,%.2f,%.2f,%.2f,%.2f;",a.x,a.y,a.z,b.x,b.y,b.z);}  puts("");
 }}

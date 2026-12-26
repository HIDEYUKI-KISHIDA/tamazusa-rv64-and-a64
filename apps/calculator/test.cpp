#include "calc_engine.h"
#include "unit_converter.h"
#include "unit_data.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
typedef CalcEngine C;
static int fails=0;
static void num(C&c,const char*s){for(;*s;s++){ if(*s=='.')c.exec(C::oPoint); else c.enterDigit(*s-'0');}}
static void chk(C&c,const char*want,const char*name){ if(strcmp(c.display().c_str(),want)){printf("FAIL %s: got '%s' want '%s'\n",name,c.display().c_str(),want);fails++;} else printf("ok   %s = %s\n",name,want);}
int main(){
 {C c; num(c,"12");c.exec(C::oAdd);num(c,"30");c.exec(C::oSum);chk(c,"42","12+30");}
 {C c; num(c,"2");c.exec(C::oAdd);num(c,"3");c.exec(C::oMult);num(c,"4");c.exec(C::oSum);chk(c,"14","2+3*4 precedence");}
 {C c; c.exec(C::oOpenBrace);num(c,"2");c.exec(C::oAdd);num(c,"3");c.exec(C::oCloseBrace);c.exec(C::oMult);num(c,"4");c.exec(C::oSum);chk(c,"20","(2+3)*4");}
 {C c; num(c,"1");c.exec(C::oDiv);num(c,"0");c.exec(C::oSum);chk(c,"Error","1/0");}
 {C c; num(c,"0.5");c.exec(C::oAdd);num(c,"0.25");c.exec(C::oSum);chk(c,"0.75","0.5+0.25");}
 {C c; num(c,"1.10");chk(c,"1.10","typing 1.10 keeps zero");}
 {C c; num(c,"200");c.exec(C::oAdd);num(c,"10");c.exec(C::oPercent);chk(c,"220","200+10%");}
 {C c; num(c,"8");c.exec(C::oXsquared);num(c,"2");c.exec(C::oSum);chk(c,"64","8^2");}
 {C c; num(c,"27");c.exec(C::oRoot);num(c,"3");c.exec(C::oSum);chk(c,"3","3rd root 27");}
 {C c; num(c,"100");c.exec(C::oLog);chk(c,"2","log 100");}
 {C c; num(c,"4");c.exec(C::oDivX);chk(c,"0.25","1/4");}
 {C c; num(c,"5");c.memAdd();c.clear();c.memRecall();chk(c,"5","M+ MR");}
 {C c; num(c,"7");c.exec(C::oChSign);chk(c,"-7","+/-");}
 {C c; num(c,"9");c.clearEntry();chk(c,"0","CE");}
 {UnitConverter u; if(!u.parse(kUnitConversionData)){printf("FAIL parse\n");fails++;} else {
   auto near=[&](double a,double b,const char*n){ if(std::fabs(a-b)>1e-6*std::fabs(b)+1e-9){printf("FAIL %s: %g want %g\n",n,a,b);fails++;} else printf("ok   %s = %g\n",n,b);};
   const auto&T=u.types(); if(T.size()!=5){printf("FAIL type count %zu\n",T.size());fails++;}
   near(UnitConverter::convert(T[0],1,0,1),1000,"1 g -> mg");
   near(UnitConverter::convert(T[0],2,6,1),2.204585537918871,"1 kg -> lb (OPIE data)");
   near(UnitConverter::convert(T[3],5,6,100),212,"100 C -> F");
   near(UnitConverter::convert(T[3],6,5,212),100,"212 F -> C");
   if(T[0].unit[0]!="mg"||T[3].unit[5]!="\xC2\xB0""C"){printf("FAIL unit names\n");fails++;} else printf("ok   unit names (UTF-8 degree sign)\n");
  }}
 {C c; num(c,"100"); UnitConverter u; u.parse(kUnitConversionData); c.applyConversion([&](double v){return UnitConverter::convert(u.types()[3],5,6,v);}); chk(c,"212","engine applyConversion C->F");}
 printf(fails?"FAILED %d\n":"ALL PASS\n",fails); return fails;}

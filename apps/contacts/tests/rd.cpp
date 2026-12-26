#include "../vcard.h"
#include <fstream>
#include <sstream>
#include <cstdio>
int main(int,char**a){ std::ifstream f(a[1],std::ios::binary); std::stringstream s; s<<f.rdbuf(); auto v=vc::parse(s.str()); for(auto&c:v) printf("%s %s %s\n",c.family.c_str(),c.given.c_str(),c.tels.empty()?"":c.tels[0].value.c_str()); return v.size()==1?0:1; }

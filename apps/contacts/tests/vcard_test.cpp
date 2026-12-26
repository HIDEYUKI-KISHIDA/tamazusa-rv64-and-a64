#include "../vcard.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <iostream>
using namespace vc;
static int fails=0;
#define CHECK(c) do{ if(!(c)){ printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); fails++; } }while(0)
#define EQ(a,b) do{ std::string _a=(a),_b=(b); if(_a!=_b){ printf("FAIL %s:%d [%s] != [%s]\n",__FILE__,__LINE__,_a.c_str(),_b.c_str()); fails++; } }while(0)
static std::string slurp(const std::string&p){ std::ifstream f(p,std::ios::binary); std::stringstream s; s<<f.rdbuf(); return s.str(); }
int main(int argc,char**argv){
    std::string dir=argc>1?argv[1]:"samples";
    // iPhone
    auto a=parse(slurp(dir+"/iphone30.vcf"));
    CHECK(a.size()==2);
    EQ(a[0].family,"山田"); EQ(a[0].given,"太郎"); EQ(a[0].pfamily,"ヤマダ"); EQ(a[0].pgiven,"タロウ");
    EQ(a[0].org,"株式会社テスト"); EQ(a[0].title,"課長");
    CHECK(a[0].tels.size()==3);
    EQ(a[0].tels[0].value,"090-1234-5678"); EQ(a[0].tels[0].label,"Mobile");
    EQ(a[0].emails[0].label,"メインアドレス");
    EQ(a[0].adrs[0].street,"1-2-3 Kasuga, Chuo"); EQ(a[0].adrs[0].city,"奈良市"); EQ(a[0].adrs[0].zip,"630-0000");
    EQ(a[0].adrs[0].country,"日本"); EQ(a[0].bday,"1980-05-17"); EQ(a[0].note,"メモ行1\nメモ行2, カンマ");
    CHECK(a[0].extra.size()==1);       // X-SOCIALPROFILE は保持
    EQ(a[1].middle,"Q."); EQ(a[1].prefix,"Dr."); EQ(a[1].suffix,"Jr.");
    // Android
    auto b=parse(slurp(dir+"/android30.vcf"));
    CHECK(b.size()==1);
    EQ(b[0].pfamily,"さとう"); EQ(b[0].pgiven,"はなこ"); EQ(b[0].org,"奈良商事 営業部"); EQ(b[0].bday,"1992-02-29");
    CHECK(b[0].extra.size()==1);
    // docomo 2.1 SJIS+QP
    auto d=parse(slurp(dir+"/docomo21.vcf"));
    CHECK(d.size()==1);
    EQ(d[0].family,"鈴木"); EQ(d[0].given,"一郎"); EQ(d[0].pfamily,"スズキ");
    EQ(d[0].note,"旧携帯からの移行");
    CHECK(d[0].tels.size()==2); EQ(d[0].tels[0].value,"090-0000-1111");
    // 4.0
    auto e=parse(slurp(dir+"/v40.vcf"));
    CHECK(e.size()==1);
    EQ(e[0].tels[0].value,"+81-90-5555-6666"); EQ(e[0].bday,"1975-03-03");
    EQ(e[0].photo_type,"JPEG"); EQ(e[0].photo_b64,"/9j/4AAQSkZJRg==");
    EQ(e[0].family,"田中");
    // 往復: 書いて読み直すと同じ
    std::vector<Contact> all; for(auto*v:{&a,&b,&d,&e}) for(auto&c:*v) all.push_back(c);
    std::string w=write(all);
    auto r=parse(w);
    CHECK(r.size()==all.size());
    for(size_t i=0;i<r.size()&&i<all.size();i++){
        EQ(r[i].family,all[i].family); EQ(r[i].given,all[i].given); EQ(r[i].pfamily,all[i].pfamily); EQ(r[i].pgiven,all[i].pgiven);
        EQ(r[i].note,all[i].note); EQ(r[i].org,all[i].org); EQ(r[i].bday,all[i].bday);
        CHECK(r[i].tels.size()==all[i].tels.size());
        for(size_t k=0;k<r[i].tels.size()&&k<all[i].tels.size();k++){ EQ(r[i].tels[k].value,all[i].tels[k].value); EQ(r[i].tels[k].label,all[i].tels[k].label); }
        CHECK(r[i].adrs.size()==all[i].adrs.size());
        EQ(r[i].photo_b64,all[i].photo_b64);
        CHECK(r[i].extra.size()==all[i].extra.size());
    }
    // 75 オクテット折り返し、UTF-8 を割らない
    size_t pos=0; while(pos<w.size()){ size_t e2=w.find("\r\n",pos); if(e2==std::string::npos) break; CHECK(e2-pos<=75); pos=e2+2; }
    CHECK(w.find("VERSION:3.0")!=std::string::npos);
    CHECK(w.find("X-PHONETIC-LAST-NAME:ヤマダ")!=std::string::npos);
    // 五十音順: ヤマダ(カナ) < さとう? ひらがなに揃えて さとう < すずき < やまだ
    std::vector<std::string> keys; for(auto&c:all) keys.push_back(c.sortKey());
    CHECK(b[0].sortKey() < d[0].sortKey());   // さとう < すずき(スズキ→すずき)
    CHECK(d[0].sortKey() < a[0].sortKey());   // すずき < やまだ
    printf(fails?"[CONTACTS] FAIL %d\n":"[CONTACTS] ALL PASS\n",fails);
    if(argc>2){ std::ofstream o(argv[2],std::ios::binary); o<<w; }
    return fails?1:0;
}

#include "vcard.h"
#include <iconv.h>
#include <cstring>
#include <cctype>
#include <map>
#include <algorithm>

namespace vc {

static std::string upper(std::string s){ for(auto&c:s) c=toupper((unsigned char)c); return s; }
static std::string trim(const std::string &s){
    size_t a=0,b=s.size();
    while(a<b && isspace((unsigned char)s[a])) a++;
    while(b>a && isspace((unsigned char)s[b-1])) b--;
    return s.substr(a,b-a);
}
static int hexv(char c){ if(c>='0'&&c<='9')return c-'0'; c=toupper(c); if(c>='A'&&c<='F')return c-'A'+10; return -1; }

std::string qpDecode(const std::string &s){
    std::string o;
    for(size_t i=0;i<s.size();i++){
        if(s[i]=='=' && i+2<s.size()+0 && hexv(s[i+1])>=0 && hexv(s[i+2])>=0){
            o.push_back((char)(hexv(s[i+1])*16+hexv(s[i+2]))); i+=2;
        } else o.push_back(s[i]);
    }
    return o;
}

std::string base64Decode(const std::string &s){
    std::string o; int val=0, bits=-8;
    for(unsigned char c: s){
        int d;
        if(c>='A'&&c<='Z') d=c-'A'; else if(c>='a'&&c<='z') d=c-'a'+26;
        else if(c>='0'&&c<='9') d=c-'0'+52; else if(c=='+') d=62; else if(c=='/') d=63;
        else continue;
        val=(val<<6)+d; bits+=6;
        if(bits>=0){ o.push_back((char)((val>>bits)&0xFF)); bits-=8; }
    }
    return o;
}

std::string toUtf8(const std::string &s, const std::string &charset){
    std::string cs=upper(charset);
    if(cs.empty()||cs=="UTF-8"||cs=="UTF8"||cs=="US-ASCII") return s;
    if(cs=="SHIFT_JIS"||cs=="SHIFT-JIS"||cs=="SJIS"||cs=="X-SJIS") cs="SHIFT_JIS";
    if(cs=="CP932"||cs=="WINDOWS-31J") cs="CP932";
    iconv_t cd=iconv_open("UTF-8",cs.c_str());
    if(cd==(iconv_t)-1 && cs=="CP932") cd=iconv_open("UTF-8","SHIFT_JIS");
    if(cd==(iconv_t)-1) return s;
    std::string out(s.size()*4+8,'\0');
    char *in=(char*)s.data(); size_t il=s.size();
    char *op=&out[0]; size_t ol=out.size();
    while(il>0){
        size_t r=iconv(cd,&in,&il,&op,&ol);
        if(r==(size_t)-1){ if(il>0){ in++; il--; *op++='?'; ol--; } else break; }
    }
    iconv_close(cd);
    out.resize(out.size()-ol);
    return out;
}

// ---- 行の展開 ----
static std::vector<std::string> unfold(const std::string &t){
    std::vector<std::string> raw; std::string cur;
    for(size_t i=0;i<t.size();i++){
        char c=t[i];
        if(c=='\r') continue;
        if(c=='\n'){ raw.push_back(cur); cur.clear(); } else cur.push_back(c);
    }
    if(!cur.empty()) raw.push_back(cur);
    std::vector<std::string> out;
    for(size_t i=0;i<raw.size();i++){
        std::string l=raw[i];
        // RFC 継続行(先頭が空白/タブ)
        if(!out.empty() && !l.empty() && (l[0]==' '||l[0]=='\t')){
            out.back()+=l.substr(1); continue;
        }
        // vCard 2.1 の QP ソフト改行(行末 '=')
        if(l.find("QUOTED-PRINTABLE")!=std::string::npos || l.find("quoted-printable")!=std::string::npos){
            while(!l.empty() && l.back()=='=' && i+1<raw.size()){ l.pop_back(); l+=raw[++i]; }
        }
        out.push_back(l);
    }
    return out;
}

struct Prop { std::string group, name; std::vector<std::pair<std::string,std::string>> params; std::string value; };

static bool parseLine(const std::string &line, Prop &p){
    // 名前部とパラメータは最初の ':'(引用符の外)まで
    size_t colon=std::string::npos; bool q=false;
    for(size_t i=0;i<line.size();i++){
        if(line[i]=='"') q=!q;
        else if(line[i]==':' && !q){ colon=i; break; }
    }
    if(colon==std::string::npos) return false;
    std::string head=line.substr(0,colon); p.value=line.substr(colon+1);
    std::vector<std::string> parts; std::string cur; q=false;
    for(char c: head){
        if(c=='"') { q=!q; cur.push_back(c); }
        else if(c==';' && !q){ parts.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    parts.push_back(cur);
    std::string nm=trim(parts[0]);
    size_t dot=nm.find('.');
    if(dot!=std::string::npos){ p.group=nm.substr(0,dot); nm=nm.substr(dot+1); }
    p.name=upper(nm);
    for(size_t i=1;i<parts.size();i++){
        std::string a=parts[i]; size_t eq=a.find('=');
        std::string k,v;
        if(eq==std::string::npos){ k="TYPE"; v=a; } else { k=upper(trim(a.substr(0,eq))); v=a.substr(eq+1); }
        if(v.size()>=2 && v.front()=='"' && v.back()=='"') v=v.substr(1,v.size()-2);
        // TYPE=a,b
        if(k=="TYPE"){
            size_t s=0; while(true){ size_t c=v.find(',',s); std::string t=trim(v.substr(s,c==std::string::npos?std::string::npos:c-s));
                if(!t.empty()) p.params.push_back({"TYPE",upper(t)});
                if(c==std::string::npos) break;
                s=c+1; }
        } else p.params.push_back({k,v});
    }
    return true;
}

static std::string param(const Prop&p,const char*k){
    for(auto&x:p.params) if(x.first==k) return x.second;
    return "";
}
static std::vector<std::string> typesOf(const Prop&p){
    std::vector<std::string> r;
    for(auto&x:p.params) if(x.first=="TYPE") r.push_back(x.second);
    return r;
}

// '\' エスケープを解きつつ区切り文字で分割
static std::vector<std::string> splitUnesc(const std::string&v,char sep,bool unesc=true){
    std::vector<std::string> o; std::string cur;
    for(size_t i=0;i<v.size();i++){
        if(v[i]=='\\' && i+1<v.size()){
            char n=v[i+1];
            if(unesc){ if(n=='n'||n=='N') cur.push_back('\n'); else cur.push_back(n); }
            else { cur.push_back(v[i]); cur.push_back(n); }
            i++;
        } else if(v[i]==sep){ o.push_back(cur); cur.clear(); }
        else cur.push_back(v[i]);
    }
    o.push_back(cur);
    return o;
}
static std::string unescape(const std::string&v){ return splitUnesc(v,'\x01')[0]; }

static std::string stripLabel(std::string l){
    // iPhone: _$!<Mobile>!$_
    if(l.size()>6 && l.compare(0,4,"_$!<")==0){
        size_t e=l.find(">!$_"); if(e!=std::string::npos) return l.substr(4,e-4);
    }
    return l;
}

static std::string stripTel(std::string v){
    if(v.compare(0,4,"tel:")==0||v.compare(0,4,"TEL:")==0) v=v.substr(4);
    size_t s=v.find(";ext="); if(s!=std::string::npos) v=v.substr(0,s);
    return v;
}

static std::string normDate(const std::string&v){
    // 1980-05-17 / 19800517 / 1980-05-17T00:00:00Z → 1980-05-17。年なし(--0517)はそのまま
    std::string d=trim(v);
    if(d.size()>=8 && d.find('-')==std::string::npos && isdigit((unsigned char)d[0]))
        return d.substr(0,4)+"-"+d.substr(4,2)+"-"+d.substr(6,2);
    if(d.size()>10 && d[4]=='-') return d.substr(0,10);
    return d;
}

std::vector<Contact> parse(const std::string &text){
    std::vector<Contact> out;
    std::vector<std::string> lines=unfold(text);
    // BOM
    if(!lines.empty() && lines[0].compare(0,3,"\xEF\xBB\xBF")==0) lines[0]=lines[0].substr(3);
    bool in=false; std::vector<Prop> props; std::string defCharset;
    auto flush=[&](){
        Contact c;
        std::map<std::string,std::string> glabel;
        for(auto&p:props) if(p.name=="X-ABLABEL"&&!p.group.empty()) glabel[p.group]=stripLabel(p.value);
        bool hasN=false;
        std::string sortStr;
        for(auto&p:props){
            std::string v=p.value;
            std::string enc=upper(param(p,"ENCODING")); std::string cs=param(p,"CHARSET");
            bool b64 = enc=="B"||enc=="BASE64";
            if(enc=="QUOTED-PRINTABLE") v=qpDecode(v);
            if(!b64 && !cs.empty()) v=toUtf8(v,cs);
            std::string n=p.name;
            auto lab=[&](){ auto it=glabel.find(p.group); return it==glabel.end()?std::string():it->second; };
            if(n=="N"){
                auto f=splitUnesc(v,';');
                f.resize(5);
                c.family=f[0]; c.given=f[1]; c.middle=f[2]; c.prefix=f[3]; c.suffix=f[4]; hasN=true;
            } else if(n=="FN") c.fn=unescape(v);
            else if(n=="NICKNAME") c.nick=unescape(v);
            else if(n=="ORG"){ auto f=splitUnesc(v,';'); std::string s; for(size_t i=0;i<f.size();i++){ if(f[i].empty())continue; if(!s.empty()) s+=" "; s+=f[i]; } c.org=s; }
            else if(n=="TITLE") c.title=unescape(v);
            else if(n=="NOTE") c.note=unescape(v);
            else if(n=="UID") c.uid=unescape(v);
            else if(n=="REV") c.rev=trim(v);
            else if(n=="BDAY") c.bday=normDate(v);
            else if(n=="TEL"){ Typed t; t.types=typesOf(p); t.value=stripTel(unescape(v)); t.label=lab(); c.tels.push_back(t); }
            else if(n=="EMAIL"){ Typed t; t.types=typesOf(p); t.value=unescape(v); t.label=lab(); c.emails.push_back(t); }
            else if(n=="URL"){ Typed t; t.types=typesOf(p); t.value=unescape(v); t.label=lab(); c.urls.push_back(t); }
            else if(n=="ADR"){
                auto f=splitUnesc(v,';'); f.resize(7);
                Address a; a.types=typesOf(p); a.label=lab();
                a.pobox=f[0]; a.ext=f[1]; a.street=f[2]; a.city=f[3]; a.region=f[4]; a.zip=f[5]; a.country=f[6];
                c.adrs.push_back(a);
            }
            else if(n=="X-PHONETIC-LAST-NAME"||n=="X-PHONETIC-FAMILY-NAME") c.pfamily=unescape(v);
            else if(n=="X-PHONETIC-FIRST-NAME"||n=="X-PHONETIC-GIVEN-NAME") c.pgiven=unescape(v);
            else if(n=="X-PHONETIC-MIDDLE-NAME") c.pmiddle=unescape(v);
            else if(n=="SORT-STRING") sortStr=unescape(v);
            else if(n=="PHOTO"){
                std::string t; auto ty=typesOf(p); if(!ty.empty()) t=ty[0];
                std::string val=trim(v);
                if(val.compare(0,5,"data:")==0){ // vCard 4.0
                    size_t m=val.find("image/"); size_t s=val.find(';',m); size_t comma=val.find(',');
                    if(m!=std::string::npos&&s!=std::string::npos) t=upper(val.substr(m+6,s-m-6));
                    if(comma!=std::string::npos) val=val.substr(comma+1);
                    b64=true;
                }
                if(t=="JPG") t="JPEG";
                if(b64||enc=="B"){ std::string r; for(char ch:val) if(!isspace((unsigned char)ch)) r.push_back(ch); c.photo_b64=r; c.photo_type=t.empty()?"JPEG":t; }
            }
            else if(n=="X-ABLABEL"||n=="X-ABADR"||n=="VERSION"||n=="PRODID"||n=="BEGIN"||n=="END"||n=="X-ABUID"||n=="CATEGORIES") {}
            else if(n=="X-ANDROID-CUSTOM"||n=="X-SOCIALPROFILE"||n=="IMPP"||n=="X-ABDATE"||n=="X-ABRELATEDNAMES"){
                // 解釈しないが失わない(元の行を保持)
                std::string raw=(p.group.empty()?"":p.group+".")+p.name; for(auto&q:p.params) raw+=";"+q.first+"="+q.second; raw+=":"+p.value;
                c.extra.push_back(raw);
            }
        }
        if(!hasN && !c.fn.empty()){
            // FN だけのカード: 空白で姓名に分ける(日本語は全角/半角空白)
            size_t sp=c.fn.find(' '); if(sp==std::string::npos) sp=c.fn.find("\xE3\x80\x80");
            if(sp!=std::string::npos){ c.family=c.fn.substr(0,sp); c.given=c.fn.substr(sp+(c.fn[sp]==' '?1:3)); }
            else c.family=c.fn;
        }
        // SORT-STRING(旧い日本の携帯): ふりがなが無いとき姓のふりがなとして使う
        if(c.pfamily.empty() && c.pgiven.empty() && !sortStr.empty()) c.pfamily=sortStr;
        if(!c.empty()) out.push_back(c);
        props.clear();
    };
    for(auto&l:lines){
        if(l.empty()) continue;
        Prop p; if(!parseLine(l,p)) continue;
        if(p.name=="BEGIN" && upper(trim(p.value))=="VCARD"){ in=true; props.clear(); continue; }
        if(p.name=="END" && upper(trim(p.value))=="VCARD"){ if(in) flush(); in=false; continue; }
        if(in) props.push_back(p);
    }
    return out;
}

// ---- 書き出し ----
static std::string esc(const std::string&s){
    std::string o;
    for(char c:s){
        if(c=='\\') o+="\\\\"; else if(c==',') o+="\\,"; else if(c==';') o+="\\;";
        else if(c=='\n') o+="\\n"; else if(c=='\r') {} else o.push_back(c);
    }
    return o;
}
static std::string escNoComma(const std::string&s){
    std::string o;
    for(char c:s){ if(c=='\\') o+="\\\\"; else if(c==';') o+="\\;"; else if(c==',') o+="\\,"; else if(c=='\n') o+="\\n"; else if(c=='\r'){} else o.push_back(c); }
    return o;
}
static void foldLine(std::string &out,const std::string &l){
    // 75 オクテットで折る。UTF-8 の文字境界は割らない
    size_t pos=0; bool first=true;
    while(pos<l.size()){
        size_t lim=first?75:74;
        size_t n=l.size()-pos;
        if(n>lim){
            n=lim;
            while(n>0 && ((unsigned char)l[pos+n]&0xC0)==0x80) n--;
        }
        if(!first) out+=" ";
        out+=l.substr(pos,n)+"\r\n"; pos+=n; first=false;
    }
    if(l.empty()) out+="\r\n";
}
static std::string typeParam(const std::vector<std::string>&t){
    std::string s;
    for(auto&x:t){ if(x=="VOICE"&&t.size()>1) continue; s+=";TYPE="+x; }
    return s;
}
static bool nonAscii(const std::string&s){ for(unsigned char c:s) if(c>=0x80) return true; return false; }

std::string write(const Contact &c){
    std::string o; auto L=[&](const std::string&l){ foldLine(o,l); };
    L("BEGIN:VCARD"); L("VERSION:3.0");
    L("N:"+escNoComma(c.family)+";"+escNoComma(c.given)+";"+escNoComma(c.middle)+";"+escNoComma(c.prefix)+";"+escNoComma(c.suffix));
    L("FN:"+esc(c.fn.empty()?c.display():c.fn));
    if(!c.pfamily.empty()) L("X-PHONETIC-LAST-NAME:"+esc(c.pfamily));
    if(!c.pmiddle.empty()) L("X-PHONETIC-MIDDLE-NAME:"+esc(c.pmiddle));
    if(!c.pgiven.empty()) L("X-PHONETIC-FIRST-NAME:"+esc(c.pgiven));
    if(!c.nick.empty()) L("NICKNAME:"+esc(c.nick));
    if(!c.org.empty()) L("ORG:"+escNoComma(c.org));
    if(!c.title.empty()) L("TITLE:"+esc(c.title));
    int item=0;
    auto emitTyped=[&](const char*nm,const std::vector<Typed>&v,bool tel){
        for(auto&t:v){
            std::string g;
            if(!t.label.empty()){ g="item"+std::to_string(++item)+"."; }
            L(g+nm+typeParam(t.types)+":"+(tel?escNoComma(t.value):esc(t.value)));
            if(!t.label.empty()) L("item"+std::to_string(item)+".X-ABLabel:"+esc(t.label));
        }
    };
    emitTyped("TEL",c.tels,true);
    emitTyped("EMAIL",c.emails,false);
    for(auto&a:c.adrs){
        std::string g; if(!a.label.empty()) g="item"+std::to_string(++item)+".";
        L(g+"ADR"+typeParam(a.types)+":"+escNoComma(a.pobox)+";"+escNoComma(a.ext)+";"+escNoComma(a.street)+";"+escNoComma(a.city)+";"+escNoComma(a.region)+";"+escNoComma(a.zip)+";"+escNoComma(a.country));
        if(!a.label.empty()) L("item"+std::to_string(item)+".X-ABLabel:"+esc(a.label));
    }
    emitTyped("URL",c.urls,false);
    if(!c.bday.empty()) L("BDAY:"+c.bday);
    if(!c.note.empty()) L("NOTE:"+esc(c.note));
    if(!c.photo_b64.empty()) L("PHOTO;ENCODING=b;TYPE="+(c.photo_type.empty()?std::string("JPEG"):c.photo_type)+":"+c.photo_b64);
    if(!c.uid.empty()) L("UID:"+esc(c.uid));
    for(auto&e:c.extra) L(e);
    (void)nonAscii;
    L("END:VCARD");
    return o;
}
std::string write(const std::vector<Contact>&v){ std::string o; for(auto&c:v) o+=write(c); return o; }

std::string Contact::display() const {
    if(!fn.empty()) return fn;
    std::string s=family;
    if(!given.empty()){ if(!s.empty()) s+=" "; s+=given; }
    if(s.empty()) s=org;
    if(s.empty() && !tels.empty()) s=tels[0].value;
    if(s.empty() && !emails.empty()) s=emails[0].value;
    return s;
}
// カタカナ→ひらがな(U+30A1..U+30F6 → -0x60)、スペース除去。五十音順に揃えるため
static std::string kanaFold(const std::string&s){
    std::string o;
    for(size_t i=0;i<s.size();){
        unsigned char c=s[i];
        if(c==0xE3 && i+2<s.size()){
            unsigned cp=((c&0x0F)<<12)|((s[i+1]&0x3F)<<6)|(s[i+2]&0x3F);
            if(cp>=0x30A1&&cp<=0x30F6) cp-=0x60;
            if(cp==0x3000){ i+=3; continue; }
            o.push_back((char)(0xE0|(cp>>12))); o.push_back((char)(0x80|((cp>>6)&0x3F))); o.push_back((char)(0x80|(cp&0x3F)));
            i+=3;
        } else if(c==' '){ i++; }
        else { o.push_back(s[i]); i++; }
    }
    return o;
}
std::string Contact::sortKey() const {
    // ふりがなを優先。無ければ姓名そのまま
    std::string k=pfamily+pgiven;
    if(k.empty()) k=family+given;
    if(k.empty()) k=display();
    return kanaFold(k);
}
bool Contact::empty() const {
    return family.empty()&&given.empty()&&fn.empty()&&org.empty()&&tels.empty()&&emails.empty()&&adrs.empty()&&note.empty()&&middle.empty();
}

} // namespace vc

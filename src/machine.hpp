// Shared by search components only. The checker has its own parser and evaluator.
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace brd {
using I = std::int64_t;
using U = std::uint64_t;
using Time = unsigned __int128;
using std::string;

inline string decimal(Time n) {
    string s;
    do { s += char('0' + n % 10); n /= 10; } while (n);
    std::reverse(s.begin(), s.end());
    return s;
}
inline string codeword(const string& s) { return s.empty() ? "-" : s; }
inline U number(const string& s, U max, const char* name, U min = 0) {
    U n = 0;
    for (unsigned char c : s) {
        if (c < '0' || c > '9' || n > max/10 || (n == max/10 && U(c-'0') > max%10))
            throw std::invalid_argument(string("invalid ") + name);
        n = n*10 + unsigned(c-'0');
    }
    if (s.empty() || n < min) throw std::invalid_argument(string("invalid ") + name);
    return n;
}
struct Step { int bit = 0, dx = 0, next = 0; };

struct Machine {
    string code;
    int states;
    std::array<Step,12> table{};
    explicit Machine(const string& input): code(input), states(int((input.size()+1)/7)) {
        if (input.size()<6 || input.size()>41 || input.size()%7!=6)
            throw std::invalid_argument("expected 1 to 6 rows of two binary instructions");
        for (int q=0; q<states; ++q) {
            if (q && code[7*q-1]!='_') throw std::invalid_argument("missing separator");
            for (int b=0;b<2;++b) {
                auto s=code.substr(7*q+3*b,3);
                if (s=="---" || s=="HHH") continue;
                if ((s[0]=='0' || s[0]=='1') && (s[1]=='L' || s[1]=='R') && s[2]=='Z') continue;
                if ((s[0]!='0' && s[0]!='1') || (s[1]!='L' && s[1]!='R') ||
                    s[2]<'A' || s[2]>='A'+states)
                    throw std::invalid_argument("invalid instruction '" + s + "'");
                table[2*q+b] = {s[0]-'0', s[1]=='R'?1:-1, s[2]-'A'};
            }
        }
    }
    Machine oriented(int sign) const {
        if (sign==1) return *this;
        string s=code;
        for (char& c:s) if (c=='L') c='R'; else if (c=='R') c='L';
        return Machine(s);
    }
    const Step& read(int q,int b) const { return table[2*q+b]; }
};

// An ordinary raw walk is used only for the short exploration/boot phase.
struct Plain {
    int pos=0, q=0, clock=0, lo=0, hi=0;
    int offset;
    std::vector<unsigned char> data;
    explicit Plain(int budget) : offset(budget+1), data(2*offset+1) {}
    int get(int i) const { return (i<lo || i>hi) ? 0 : data[offset+i]; }
    bool advance(const Machine& m) {
        auto a=m.read(q,get(pos));
        if (!a.dx) return false;
        data[offset+pos]=static_cast<unsigned char>(a.bit);
        pos+=a.dx; q=a.next; ++clock;
        lo=std::min(lo,pos); hi=std::max(hi,pos);
        return true;
    }
};
struct Pattern {
    int side, boot;
    string unit, tail;
    int blocks, maxcap;
    string description() const {
        return string(side==1?"R":"L")+" boot="+std::to_string(boot)
               +" unit="+unit+" tail="+codeword(tail)+" blocks="+std::to_string(blocks)
               +" cap_limit="+std::to_string(maxcap);
    }
};

struct Discovery {
    std::vector<Pattern> candidates;
    bool halted=false;
    int steps=0;
    // Examine both orientations. From the cell next to the head, look for a
    // periodic segment followed by a short fixed ending and then only blanks.
    // These are hypotheses. The checker always reconstructs the exact seed.
    Discovery(const Machine& m,int budget,int maxunit,int maxpatterns) {
        Plain s(budget);
        std::map<string,std::pair<int,Pattern>> ranked;
        int left=0,right=0; // conservative outer extent of all writes of 1
        for (int t=0;t<budget;++t) {
            if ((t & 127)==0 && t) {
                while (left<right && !s.get(left)) ++left;
                while (right>left && !s.get(right)) --right;
                for (int dir:{1,-1}) {
                    int span=dir*((dir==1?right:left)-s.pos);
                    if (span<4 || span>65567 || !s.get(s.pos+dir*span)) continue;
                    auto cell=[&](int i){return s.get(s.pos+dir*(i+1));};
                    int ones=0;
                    for (int p=1;p<=maxunit && 4*p<=span;++p) {
                        ones+=cell(p-1);
                        if (!ones) continue;
                        int limit=(span/p)*p;
                        int end=p;
                        // Check the far end too, so very long bad candidates
                        // normally cost only a handful of comparisons.
                        if (limit>64+p && cell(limit-64)!=cell(limit-64-p)) continue;
                        while (end<limit && end<65536 && cell(end)==cell(end-p)) ++end;
                        int body=end-end%p;
                        if (body<4*p || span-body>31) continue;
                        string u,v;
                        for (int i=0;i<p;++i) u+=char('0'+cell(i));
                        for (int i=body;i<span;++i) v+=char('0'+cell(i));
                        // Prefer the simplest phase, especially an empty tail.
                        int score=body-3*int(v.size())-p+(v.empty()?16:0);
                        string key=(dir==1?"R":"L")+u+"."+v;
                        auto it=ranked.find(key);
                        if (it==ranked.end() || it->second.first<score)
                            ranked[key]={score,{dir,t,u,v,body/p,p-1}};
                        break;
                    }
                }
            }
            int x=s.pos;
            if (!s.advance(m)) { halted=true; steps=t; return; }
            if (s.get(x)) { left=std::min(left,x); right=std::max(right,x); }
        }
        steps=budget;
        std::vector<std::pair<int,Pattern>> a;
        for (const auto& pair:ranked) a.push_back(pair.second);
        std::stable_sort(a.begin(),a.end(),[](const auto& x,const auto& y) {
            return x.first>y.first;
        });
        int taken=0;
        for (auto item:a) {
            if (taken++>=maxpatterns) break;
            auto p=item.second;
            if (p.tail.empty()) { p.boot=0; p.blocks=0; }
            candidates.push_back(p);
            if (p.unit.size()>1) {
                p.maxcap=int(2*p.unit.size()-1);
                candidates.push_back(p);
            }
            if (p.boot==0 && p.unit.size()>1) candidates.push_back(item.second);
        }
        // A homogeneous edge or simple translation may start on a blank tape.
        for (int dir:{1,-1}) {
            bool tried=false;
            for (const auto& p:candidates) if (p.side==dir && p.boot==0 && p.unit=="1") tried=true;
            if (!tried) candidates.push_back({dir,0,"1","",0,0});
        }
    }
};
} // namespace brd

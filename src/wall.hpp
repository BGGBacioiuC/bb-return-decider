#pragma once
#include "machine.hpp"
#include <sstream>

namespace brd {
// A right crossing maps a short prefix (cap) and a block count k to a new
// cap and k+delta. At high counts it must work for all larger k as well.
constexpr int guard=5;
constexpr unsigned rule_limit=4096;
constexpr int excursion_limit=16384;
struct Limit: std::runtime_error { using std::runtime_error::runtime_error; };
struct Arc {
    int delta=0, ticks=0, slope=0;
    unsigned nextCap=0, q=0;
    int peel=-1;
    bool exact=false, ready=false;
};
struct Cap {
    string bits;
    // Small exact counts have separate slots. The last slot is parametric.
    std::array<Arc,6*(guard+1)> arc{};
};

class Wall {
    const Machine& machine;
    const Pattern& p;
    std::map<string,unsigned> index;
    std::vector<Cap> caps;
    std::vector<string> lines;

    unsigned intern(const string& bits) {
        auto [it,inserted]=index.emplace(bits,unsigned(caps.size()));
        if (inserted) caps.push_back({bits,{}});
        return it->second;
    }
    static string key(unsigned q,const string& c,int n) {
        return string(1,char('A'+q))+" "+codeword(c)+" "+std::to_string(n);
    }
    // Try a single finite excursion. For the unbounded slot a strip with
    // equal ordered crossing states on its two cuts permits arbitrary copies.
    bool excursion(unsigned start,const string& cap,int n,Arc& a,string& line) {
        const int w=int(p.unit.size());
        string tape=cap;
        for (int j=0;j<n;++j) tape+=p.unit;
        const int end=int(tape.size());
        tape+=p.tail;
        std::vector<string> crossing(end+1);
        std::vector<int> reads(end,0);
        crossing[0]+=char('A'+start);
        int x=0, q=int(start), cost=0;
        while (x>=0) {
            if (cost==excursion_limit) return false;
            if (x==int(tape.size())) tape+='0';
            auto move=machine.read(q,tape[x]-'0');
            if (!move.dx) return false;
            if (x<end) ++reads[x];
            tape[x]=char('0'+move.bit);
            q=move.next;
            x+=move.dx;
            const int cut=x+(move.dx<0);
            if (cut<=end) crossing[cut]+=char('A'+q);
            ++cost;
        }
        // Factor the output into newcap unit^out tail. Patterns here have a
        // rightmost one unless they use an empty tail and zero blocks.
        while (!tape.empty() && tape.back()=='0') tape.pop_back();
        if (tape.size()<p.tail.size() ||
            tape.compare(tape.size()-p.tail.size(),p.tail.size(),p.tail)!=0) return false;
        tape.resize(tape.size()-p.tail.size());
        int out=0;
        while (tape.size()>=p.unit.size() &&
               tape.compare(tape.size()-p.unit.size(),p.unit.size(),p.unit)==0) {
            tape.resize(tape.size()-p.unit.size()); ++out;
        }
        if (int(tape.size())>p.maxcap || out>64) return false;
        int offset=-1, slope=0;
        if (n==guard) {
            int from=int(std::max(cap.size(),tape.size()));
            int last=std::min(end,int(tape.size())+w*out)-w;
            for (int j=from; j<=last; ++j) {
                if (crossing[j]!=crossing[j+w]) continue;
                offset=j;
                for (int i=0;i<w;++i) slope+=reads[j+i];
                break;
            }
            if (offset<0) return false;
        }
        line=string(n==guard?"R ":"X ")+key(start,cap,n)+" ";
        if (offset>=0) line+=std::to_string(offset)+" ";
        line+=char('A'+q);
        line+=" "+codeword(tape)+" "+std::to_string(out);
        a={out-n,cost,slope,intern(tape),unsigned(q),-1,n<guard,true};
        return true;
    }
    void compile(unsigned capid,unsigned state,int n,int slot) {
        if (lines.size()>=rule_limit) throw Limit("rule budget");
        string input=caps[capid].bits;
        string line;
        Arc a;
        if (!excursion(state,input,n,a,line)) {
            // Moving the cut one cell consumes no extra transition. Until a
            // general guard is reached, peels need singleton guards too.
            string s=input;
            int delta=0;
            if (s.empty()) {
                if (n) { s=p.unit; delta=-1; }
                else if (p.tail.empty()) s="0";
                else throw Limit("end of periodic segment");
            }
            a={delta,0,0,intern(s.substr(1)),state,s.front()-'0',n<guard,true};
            line=string(n==guard?"P ":"S ")+key(state,input,n);
        }
        // intern() may have moved the vector. Use the indices again.
        caps[capid].arc[slot]=a;
        lines.push_back(std::move(line));
    }
public:
    Wall(const Machine& m,const Pattern& pat):machine(m),p(pat) { intern(""); }
    const Arc& get(unsigned cap,unsigned state,U k) {
        int n=int(std::min<U>(k,guard));
        int slot=int(state)*(guard+1)+n;
        if (!caps[cap].arc[slot].ready) compile(cap,state,n,slot);
        return caps[cap].arc[slot];
    }
    const string& bits(unsigned id) const { return caps[id].bits; }
    std::size_t count() const { return lines.size(); }
    void write(std::ostream& out) const {
        out<<lines.size()<<'\n';
        for (const string& line:lines) out<<line<<'\n';
    }
};
} // namespace brd

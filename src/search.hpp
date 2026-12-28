#pragma once
#include "wall.hpp"
#include "sweep.hpp"
#include <chrono>
#include <iostream>

namespace brd {
using Timer=std::chrono::steady_clock;
struct Options {
    U events=1000000, seconds=60, progress=0, width=8192, pilot=2048;
    U walk=100000000, memory=192;
    int sample=100000, maxunit=16, candidates=4, pick=0;
    bool verbose=false;
    Timer::time_point deadline;
};
struct Seed {
    int pos=0, q=0, lo=0;
    string left;
    Seed(const Machine& m,const Pattern& p) {
        Plain f(p.boot);
        while (f.clock<p.boot)
            if (!f.advance(m)) throw std::logic_error("halted during boot");
        pos=f.pos; q=f.q; lo=f.lo;
        for (int i=f.lo; i<=f.pos; ++i) left+=char('0'+f.get(i));
        string rhs;
        for (int j=0;j<p.blocks;++j) rhs+=p.unit;
        rhs+=p.tail;
        for (int i=0;i<int(rhs.size()) || f.pos+1+i<=f.hi;++i)
            if (f.get(f.pos+1+i)!=(i<int(rhs.size())?rhs[i]-'0':0))
                throw std::logic_error("seed mismatch");
    }
};

struct State {
    I cut;
    unsigned q, cap;
    U blocks, events=0, exacts=0;
    Time time, explicit_steps=0;
    State(const Pattern& p,const Seed& s) :
        cut(s.pos+1),q(unsigned(s.q)),cap(0),blocks(p.blocks),time(p.boot) {}
};

struct Snapshot {
    State first;
    I lowest;
    U maxwidth;
    std::vector<U> bits;
    Snapshot(const Tape& tape,const State& s,U w):first(s),lowest(s.cut),maxwidth(w),bits((w+63)/64) {
        save(tape,s);
    }
    void save(const Tape& tape,const State& s) {
        first=s;
        lowest=s.cut;
        for (std::size_t i=0;i<bits.size();++i) bits[i]=tape.suffix(s.cut,i);
    }
    U width() const { return U(first.cut-lowest); }
    // Read every bit in the relevant suffix. No hash decides equality.
    bool closes(const Tape& tape,const State& s,I low) {
        lowest=std::min(lowest,low);
        if (s.q!=first.q || s.cap!=first.cap || s.blocks<first.blocks || width()>maxwidth ||
            (s.blocks!=first.blocks && first.exacts!=s.exacts)) return false;
        U left=width();
        for (U j=0;left;++j) {
            U diff=tape.suffix(s.cut,j)^bits[j];
            if (left<=64) return (diff>>(64-left))==0;
            if (diff) return false;
            left-=64;
        }
        return true;
    }
};

struct HaltHint { Time at; };

struct Result {
    string reason;
    string certificate;
    U events=0;
    Time clock=0,work=0;
    I growth=0;
    double score=-1;
    bool success() const {return !certificate.empty();}
};

class Search {
    const Machine& source;
    const Pattern& p;
    const Options& opts;
    Machine machine;
    Seed seed;
    Tape tape;
    State s;
    Wall wall;
    Sweep walker;
    Snapshot anchor,recent;
    Timer::time_point begin;
    I event(U budget) {
        auto r=walker.run(tape,s.cut,s.q,budget);
        if (r.status!=bb::Status::right) {
            if (r.status==bb::Status::left) throw Limit("left storage boundary");
            if (r.status==bb::Status::halted) throw HaltHint{s.time+r.steps};
            if (r.status==bb::Status::cycle) throw Limit("cycle internal to left walk");
            throw Limit("per-excursion step budget");
        }
        const Arc& a=wall.get(s.cap,r.q,s.blocks);
        if (a.peel>=0) { tape.push(s.cut,a.peel); ++s.cut; }
        s.explicit_steps+=r.steps;
        s.time+=r.steps+Time(a.ticks)+Time(a.slope)*(s.blocks-std::min<U>(s.blocks,guard));
        s.q=a.q;
        s.cap=a.nextCap;
        s.exacts+=a.exact;
        s.blocks=U(I(s.blocks)+a.delta);
        ++s.events;
        return r.lowest;
    }
    string certificate(const Snapshot& a) const {
        std::ostringstream out;
        out<<"BRD1 "<<source.code<<" "<<(p.side==1?"R":"L")<<" "<<p.boot<<" "
           <<p.unit<<" "<<codeword(p.tail)<<" - "<<p.blocks<<'\n';
        out<<a.first.events<<" "<<s.events-a.first.events<<" "<<a.width()
           <<" "<<s.blocks-a.first.blocks<<" "<<s.cut-a.first.cut
           <<" "<<decimal(a.first.time)<<" "<<decimal(s.time)<<'\n';
        wall.write(out);
        return out.str();
    }
public:
    Search(const Machine& src,const Pattern& pat,const Options& opt)
        :source(src),p(pat),opts(opt),machine(src.oriented(pat.side)),seed(machine,p),
         tape(seed,opts),s(p,seed),wall(machine,p),walker(machine),
         anchor(tape,s,opts.width),recent(tape,s,opts.width),begin(Timer::now()) {}

    string describe() const {
        std::ostringstream log;
        log<<"events="<<s.events<<" raw="<<decimal(s.time)<<" left="<<decimal(s.explicit_steps)
           <<" blocks="<<s.blocks<<" cut="<<s.cut<<" state="<<char('A'+s.q)
           <<" cap="<<codeword(wall.bits(s.cap))<<" rules="<<wall.count();
        return log.str();
    }
    Result run(bool pilot) {
        Result r;
        U limit=pilot?std::min(opts.pilot,opts.events):opts.events;
        U next=opts.progress;
        // A doubling interval catches long periods. A second, regularly
        // refreshed snapshot also catches small periods after a long prelude.
        constexpr U stride=65536;
        Time checkAt=Time(1u<<24);
        try {
            while (s.events<limit) {
                I low=event(pilot ? std::min<U>(opts.walk,5000000) : opts.walk);
                if (anchor.closes(tape,s,low)) {r.certificate=certificate(anchor);break;}
                if (recent.closes(tape,s,low)) {r.certificate=certificate(recent);break;}
                if (!(s.events&(s.events-1))) anchor.save(tape,s);
                if (!(s.events&(stride-1))) recent.save(tape,s);
                if (pilot && s.explicit_steps>16000000) throw Limit("pilot step budget");
                if (!pilot && next && s.events==next) {
                    double t=std::chrono::duration<double>(Timer::now()-begin).count();
                    std::cerr<<describe()<<" elapsed="<<t<<"s\n";
                    next+=opts.progress;
                }
                if ((s.events&4095)==0 || s.explicit_steps>=checkAt) {
                    if (Timer::now()>=opts.deadline) throw Limit("time limit");
                    checkAt=s.explicit_steps+(1u<<24);
                }
            }
            r.reason=r.success()?"return":"event limit";
        } catch (const Limit& e) { r.reason=e.what(); }
        r.events=s.events; r.clock=s.time; r.work=s.explicit_steps;
        r.growth=I(s.blocks)-p.blocks;
        if (s.events==limit || r.success()) {
            const double skipped=double(s.time-p.boot-s.explicit_steps);
            r.score=(1.0+skipped)/(1.0+double(s.explicit_steps)+12.0*s.events);
            if (r.growth<=0) r.score*=0.001;
        }
        return r;
    }
};
} // namespace brd

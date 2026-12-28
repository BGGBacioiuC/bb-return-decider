#include "search.hpp"
#include <fstream>
#include <deque>
#include <cstdio>

namespace {
using namespace brd;
const char help[]=R"(Usage: search TABLE [options]
Search for a self-covering return from the all-zero tape in state A.
Outputs a BRD1 candidate on stdout or in a new file. Use check to verify it.
No candidate means UNKNOWN. Diagnostics go to stderr.

  -o PATH             create a new certificate file on success
  --events N          events in the main search (default 1000000)
  --seconds N         wall time limit in seconds (default 60)
  --width N           maximum suffix bits per anchor (default 8192)
  --progress N        log every N events (default off)
  --memory N          maximum packed tape MiB (default 192)
  --walk N            step budget of each left excursion (default 100000000)
  --sample N          raw steps for pattern detection (default 100000)
  --unit-limit N      maximum period in cells, 1..32 (default 16)
  --patterns N        number of automatic wall guesses (default 4)
  --pilot N           events to score each hypothesis (default 2048)
  --pick N            choose hypothesis N from the verbose pilot list
  --verbose           log all pilot runs and scores
  -h, --help          show this help
)";
// An accelerated left walk may encounter a stop after the raw sample.
// Confirm it separately on a literal tape before reporting HALTED.
int audit_halt(const Machine& m,Time at,const Options& opts) {
    if (at>100000000) {
        std::cerr<<"UNKNOWN possible_stop="<<decimal(at)<<" (direct replay limit)\n";
        return 1;
    }
    std::deque<unsigned char> data(1);
    std::size_t x=0;
    int q=0;
    for (U t=0;t<=at;++t) {
        if ((t & 65535)==0 && Timer::now()>=opts.deadline) {
            std::cerr<<"UNKNOWN (halt replay timeout)\n"; return 1;
        }
        auto op=m.read(q,data[x]);
        if (!op.dx) {
            if (t!=at) break;
            std::cerr<<"HALTED defined_steps="<<t<<" (direct replay)\n";
            return 3;
        }
        data[x]=static_cast<unsigned char>(op.bit);
        q=op.next;
        if (op.dx<0) {
            if (!x) data.push_front(0);
            else --x;
        } else if (++x==data.size()) data.push_back(0);
    }
    throw std::logic_error("halt disagrees with raw simulation");
}

int run(int argc,char** argv) {
    auto begin=Timer::now();
    if (argc<2 || string(argv[1])=="-h" || string(argv[1])=="--help") {
        std::cout<<help;
        return argc<2?2:0;
    }
    Machine m(argv[1]);
    Options opts;
    string file;
    for (int i=2;i<argc;++i) {
        string arg=argv[i];
        if (arg=="--verbose") { opts.verbose=true; continue; }
        if (++i>=argc) throw std::invalid_argument("missing value for "+arg);
        string v=argv[i];
        auto parse=[&](U max,U min=1){return number(v,max,arg.c_str(),min);};
        if (arg=="--events") opts.events=parse(1000000000000ULL);
        else if (arg=="--progress") opts.progress=parse(1000000000000ULL);
        else if (arg=="--seconds") opts.seconds=parse(604800);
        else if (arg=="--memory") opts.memory=parse(4096,4);
        else if (arg=="--walk") opts.walk=parse(100000000);
        else if (arg=="--width") opts.width=parse(1<<20);
        else if (arg=="--sample") opts.sample=int(parse(10000000,0));
        else if (arg=="--unit-limit") opts.maxunit=int(parse(32));
        else if (arg=="--pick") opts.pick=int(parse(512));
        else if (arg=="--patterns") opts.candidates=int(parse(128));
        else if (arg=="--pilot") opts.pilot=parse(1000000);
        else if (arg=="-o" && !v.empty() && file.empty()) file=v;
        else throw std::invalid_argument("invalid option "+arg);
    }
    if (!file.empty() && std::ifstream(file)) throw std::invalid_argument("output already exists");
    opts.deadline=begin+std::chrono::seconds(opts.seconds);
    Discovery disc(m,opts.sample,opts.maxunit,opts.candidates);
    if (disc.halted) {
        std::cerr<<"HALTED defined_steps="<<disc.steps<<" (terminal instruction reached)\n"; return 3;
    }
    auto elapsed=[&](){return std::chrono::duration<double>(Timer::now()-begin).count();};
    auto emit=[&](const Search& search,const Result& r) {
        if (file.empty()) {
            std::cout<<r.certificate;
            std::cout.flush();
            if (!std::cout) throw std::runtime_error("could not write certificate");
        } else {
            auto f=std::fopen(file.c_str(),"wx");
            if (!f) throw std::runtime_error("cannot create certificate");
            auto n=std::fwrite(r.certificate.data(),1,r.certificate.size(),f);
            if (std::fclose(f)!=0 || n!=r.certificate.size()) throw std::runtime_error("short write");
        }
        std::cerr<<"CANDIDATE "<<search.describe()<<" elapsed="<<elapsed()<<"s\n";
        return 0;
    };
    if (opts.pick>int(disc.candidates.size())) throw std::invalid_argument("no such hypothesis");
    try {
        int chosen=-1;
        double best=-1;
        for (int i=0;i<int(disc.candidates.size());++i) {
            if (Timer::now()>=opts.deadline) break;
            const auto& p=disc.candidates[i];
            if (opts.pick) { chosen=opts.pick-1; break; }
            Search trial(m,p,opts);
            Result r=trial.run(true);
            if (opts.verbose) std::cerr<<"pilot "<<(i+1)<<" "<<p.description()<<" "<<trial.describe()
                                     <<" score="<<r.score<<" ("<<r.reason<<")\n";
            if (r.success()) return emit(trial,r);
            if (r.score>best) {chosen=i;best=r.score;}
        }
        if (chosen<0 || Timer::now()>=opts.deadline) {
            std::cerr<<"UNKNOWN "<<(Timer::now()>=opts.deadline?"time limit":"no usable wall")
                     <<" elapsed="<<elapsed()<<"s\n";return 1;
        }
        const auto& p=disc.candidates[chosen];
        std::cerr<<"selected "<<p.description()<<"\n";
        Search search(m,p,opts);
        auto r=search.run(false);
        if (r.success()) return emit(search,r);
        std::cerr<<"UNKNOWN "<<search.describe()<<" ("<<r.reason<<") elapsed="<<elapsed()<<"s\n";
        return 1;
    } catch (const HaltHint& h) {
        return audit_halt(m,h.at,opts);
    }
}
}
int main(int argc,char** argv) try {
    return run(argc,argv);
} catch (const std::exception& e) {
    std::cerr<<"ERROR "<<e.what()<<'\n';
    return 2;
}

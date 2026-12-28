#include "search.hpp"
#include <fstream>
#include <random>
#include <stdexcept>
using namespace brd;

static void require(bool b,const char* why) {
    if (!b) throw std::logic_error(why);
}

// Dense reference tape with a fixed origin and enough room for every peel.
struct Reference {
    I origin;
    std::vector<U> words;
    template<class S> Reference(const S& seed,U events)
        :origin(I(seed.lo)-(1<<21)),words((U(seed.pos-origin)+events+256)/64) {
        for (int i=0;i<int(seed.left.size());i++) put(seed.lo+i,seed.left[i]-'0');
    }
    void put(I x,int b) {
        U index=U(x-origin),mask=U(1)<<(index&63);
        U& word=words.at(index>>6);
        word=b?word|mask:word&~mask;
    }
    int get(I x) const {
        U index=U(x-origin);
        return (words.at(index>>6)>>(index&63))&1;
    }
    bb::Walk direct(const string& code,I cut,unsigned q,U budget) {
        I x=cut-1, low=cut;
        U t=0;
        while (x<cut) {
            require(t<budget && x>=origin,"unexpected raw limit");
            low=std::min(low,x);
            auto i=q*7+3*get(x);
            require(code[i]=='0'||code[i]=='1',"unexpected raw halt");
            put(x,code[i]-'0');
            x+=code[i+1]=='R'?1:-1;
            q=unsigned(code[i+2]-'A');
            ++t;
        }
        return {bb::Status::right,t,x,q,low,cut-1,0};
    }
    void compare(const Tape& tape,I cut,U cells) const {
        for (U j=0;j<(cells+63)/64;++j) {
            U at=U(cut-origin)-64*(j+1);
            U w=words.at(at>>6)>>(at&63);
            if (at&63) w|=words.at((at>>6)+1)<<(64-(at&63));
            require(w==tape.suffix(cut,j),"snapshot mismatch");
        }
    }
};

// Compare each event with the original walker or a one-cell interpreter.
static void replay(const Machine& m,U count,bool direct) {
    Options opts;
    opts.walk=100000000;
    opts.deadline=Timer::time_point::max();
    Discovery d(m,opts.sample,opts.maxunit,opts.candidates);
    const Pattern* pick=nullptr;
    double score=-1;
    for (const auto& p:d.candidates) {
        Search pilot(m,p,opts);
        auto r=pilot.run(true);
        if (r.score>score) { score=r.score; pick=&p; }
    }
    require(pick!=nullptr,"no wall");
    const auto& p=*pick;
    auto oriented=m.oriented(p.side);
    Seed seed(oriented,p);
    State s(p,seed);
    Tape tape(seed,opts);
    Reference ref(seed,count);
    Sweep fast(oriented);
    bb::Overlap<> original(oriented.code);
    Wall wall(oriented,p);
    I minimum=s.cut, deepest=0;
    for (U i=0;i<count;++i) {
        auto a=fast.run(tape,s.cut,s.q,opts.walk);
        auto b=direct ? ref.direct(oriented.code,s.cut,s.q,opts.walk) :
                        original.run(ref.words.data(),ref.words.size(),ref.origin,s.cut,s.cut-1,
                            s.q,opts.walk,ref.origin);
        require(a.status==bb::Status::right && b.status==a.status,"status mismatch");
        require(a.x==b.x && a.q==b.q && a.steps==b.steps,"state or steps mismatch");
        require(a.lowest==b.lowest && a.highest==b.highest,"read range mismatch");
        minimum=std::min(minimum,b.lowest);
        deepest=std::max(deepest,s.cut-b.lowest);
        // Every cached word, the spill boundary, and any deeper touched words.
        ref.compare(tape,s.cut,std::max<U>(2112,U(s.cut-b.lowest)+64));
        const auto& arc=wall.get(s.cap,b.q,s.blocks);
        s.time+=b.steps+Time(arc.ticks)+Time(arc.slope)*(s.blocks-std::min<U>(s.blocks,guard));
        s.explicit_steps+=b.steps;
        s.q=arc.q;
        s.cap=arc.nextCap;
        if (arc.peel>=0) {
            ref.put(s.cut,arc.peel);
            tape.push(s.cut,arc.peel);
            ++s.cut;
        }
        s.blocks=U(I(s.blocks)+arc.delta);
    }
    ref.compare(tape,s.cut,U(s.cut-minimum)+2112);
    std::cout<<"PASS "<<(direct?"raw ":"overlap ")<<m.code<<" events="<<count<<" raw="<<decimal(s.time)
             <<" left="<<decimal(s.explicit_steps)<<" lowest="<<minimum
             <<" deepest="<<deepest<<" cut="<<s.cut<<" blocks="<<s.blocks<<"\n";
}

struct Fixture {
    int pos=0,lo=0;
    string left;
    explicit Fixture(string s):lo(1-int(s.size())),left(std::move(s)){}
};

// A direct one-cell bounded interpreter checks raw behavior, independently
// of the original walker's choice of tile boundaries for cycle detection.
static U trials=0;
static void check(Sweep& fast,const Machine& m,const Fixture& f,unsigned state,U budget) {
    Options opts;
    Tape tape(f,opts);
    Reference raw(f,0);
    const I cut=f.pos+1;
    auto a=fast.run(tape,cut,state,budget);
    I x=f.pos,low=cut,high=raw.origin-1;
    unsigned q=state;
    U t=0;
    bool loop=a.status==bb::Status::cycle;
    if (loop) require(a.steps<=budget && a.period && a.period<=a.steps,"invalid period");
    for (;;) {
        if (x==cut) {require(a.status==bb::Status::right,"right exit");break;}
        if (x<raw.origin) {require(a.status==bb::Status::left,"left exit");break;}
        if (loop && (t==a.steps-a.period || t==a.steps)) {
            require(x==a.x && q==a.q,"cycle head mismatch");
            raw.compare(tape,cut,std::max<U>(4096,U(cut-a.lowest)));
            if (t==a.steps) break;
        }
        if (t==budget) {require(a.status==bb::Status::budget,"budget");break;}
        low=std::min(low,x); high=std::max(high,x);
        auto z=m.read(int(q),raw.get(x));
        if (!z.dx) {require(a.status==bb::Status::halted,"halt");break;}
        raw.put(x,z.bit);
        x+=z.dx; q=unsigned(z.next);
        ++t;
    }
    require(t==a.steps && q==a.q && x==a.x,"raw endpoint mismatch");
    require(low==a.lowest && high==a.highest,"raw read range mismatch");
    U compare=std::max<U>(4096,U(cut-low));
    if (raw.origin==low) compare=U(cut-low)&~U(63);
    raw.compare(tape,cut,compare);
    ++trials;
}

static void edges(){
    std::mt19937_64 random(1024);
    for (auto code:{"1RB1LA_0RB1RB","1RB1LA_0LB0RB","1RB1LA_---HHH","0LA1LA_0RB1RB",
                    "1RB1RB_0LA0LA","1LB0RC_0LD1RA_0RA1RA_0LB1LB"}) {
        Machine m(code);
        Sweep fast(m);
        for (int k=0;k<64;++k) {
            string s(3008+k,'1');
            s[s.size()-1-(k*31+173)%2300]='0';
            for (U b:{0,1,16,128,2032,2047,2048,2049,4096,10000})
                check(fast,m,Fixture(s),0,b);
            for (auto& ch:s) ch=char('0'+(random()&1));
            for (int q=0;q<m.states;++q) check(fast,m,Fixture(s),unsigned(q),random()%5000);
        }
    }
    Machine left("0LA1LA_0RB1RB");
    Sweep go(left);
    check(go,left,Fixture("1111111111111111111111111111111111111111111111111111111111111111"),0,2200000);
    std::cout<<"PASS "<<trials<<" independent one-cell checks\n";
}

int main(int argc,char** argv){
    edges();
    bool direct=argc>1 && string(argv[1])=="--raw";
    int first=direct?2:1;
    if (argc>first) {
        U events=std::stoull(argv[first]);
        for (int i=first+1;i<argc;++i) {
            std::ifstream in(argv[i]);
            string code;
            require(bool(in>>code),"file read failed");
            replay(Machine(code),events,direct);
        }
    }
}

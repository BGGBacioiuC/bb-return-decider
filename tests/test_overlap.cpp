// Generic tests for overlap.hpp. This file contains no holdout-specific code.
#include "overlap.hpp"
#include <iostream>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>
#ifdef TEST_GUARD_PAGES
#include <new>
#include <sys/mman.h>
#include <unistd.h>
#endif

using U = std::uint64_t;
using I = std::int64_t;
using bb::Status;
unsigned long long trials = 0;
void need(bool b, const char* s) {
    if (!b) { std::cerr << "Failed at trial " << trials << ": " << s << '\n'; std::abort(); }
}
template<class F> void reject(F fn) {
    try { fn(); }
    catch (const std::invalid_argument&) { return; }
    need(false,"missing invalid_argument");
}

struct Trace {
    std::vector<U> tape;
    I lo, hi, x, origin, low, high;
    unsigned q;
    U steps = 0;
    Trace(std::vector<U> a,I l,I h,I p,unsigned state,I o)
    :tape(a),lo(l),hi(h),x(p),origin(o),low(h),high(l-1),q(state){}
    // Independent one-cell interpreter, stopping before any out-of-range read.
    Status advance(const std::string& code, U end) {
        while (lo<=x && x<hi) {
            if (steps == end) return Status::budget;
            low = std::min(low,x);
            high = std::max(high,x);
            U offset=U(x)-U(origin);
            auto &w=tape.at(offset/64);
            U m=U(1)<<(offset%64);
            auto i=q*7+(w&m?3u:0u);
            if(code.at(i)=='-'||code.at(i)=='H'||code.at(i+2)=='Z') return Status::halted;
            if(code.at(i)=='1')w|=m;else w&=~m;
            q=unsigned(code.at(i+2)-'A');
            x+=code.at(i+1)=='L'?-1:1;
            ++steps;
        }
        return x<lo ? Status::left : Status::right;
    }
};

template <unsigned R>
bb::Walk check(bb::Overlap<R>& m,const std::string& code,
               const std::vector<U>& tape,I lo,I hi,I x,unsigned q,U budget,I origin=0) {
    ++trials;
    auto work=tape;
    auto r=m.run(work.data(),work.size(),lo,hi,x,q,budget,origin);
    need(r.steps<=budget,"budget exceeded");
    Trace s(tape,lo,hi,x,q,origin);
    if(r.status==Status::cycle) {
        need(r.period>0 && r.period<=r.steps,"invalid period");
        need(s.advance(code,r.steps-r.period)==Status::budget,"cycle start invalid");
        need(s.tape==work && s.x==r.x && s.q==r.q,"cycle start differs");
        need(s.advance(code,r.steps)==Status::budget,"halt/exit inside cycle");
    } else {
        need(!r.period,"period for non-cycle");
        need(s.advance(code,budget)==r.status,"status differs");
    }
    need(s.steps==r.steps,"clock differs");
    need(s.tape==work,"tape differs");
    need(s.x==r.x && s.q==r.q,"head or state differs");
    need(s.low==r.lowest && s.high==r.highest,"read bounds differ");
    need(r.read_any()==(s.low<=s.high),"read_any");
    if (r.read_any()) {
        need(lo<=r.lowest&&r.lowest<=r.highest&&r.highest<hi,"unknown cell read");
    }
    return r;
}
void specific() {
    for(auto text:{"","1RB1LA","1RA1RA_0LY0LA","1RA1RA_0L-0LA",
                   "1RA1RA 0LB0LA","1RA1RA_0LC0LA","1RA1RA_0LQ0LA",
                   "1RA1RA_2LA0RA","1AA1RA_0LA0LA","1RA1RA_0LA0LA_",
                   "1RA1RA_1RA1RA_1RA1RA_1RA1RA_1RA1RA_1RA1RA_1RA1RA"}) {
        reject([&]{bb::Overlap<3> m(text);});
    }
    bb::Overlap<> one("1RA1RZ");
    check(one,"1RA1RZ",{U(1)<<4},0,6,0,0,20);
    U a=0;
    std::string stop="1RB1RB_---HHH";
    bb::Overlap<> m(stop);
    reject([&]{m.run(&a,1,1,0,0,0,10);});
    reject([&]{m.run(nullptr,1,0,1,0,0,10);});
    reject([&]{m.run(&a,1,-1,1,0,0,10);});
    reject([&]{m.run(&a,1,0,65,0,0,10);});
    reject([&]{m.run(&a,1,0,63,0,2,10);});
    reject([&]{m.run(&a,1,INT64_MIN,INT64_MIN+2,0,0,10,INT64_MIN);});
    auto exit=check(m,stop,{0},0,64,63,0,1);
    need(exit.status==Status::right&&exit.x==64&&exit.q==1&&exit.highest==63,"outside halt must not be read");
    auto limit=check(m,stop,{0},0,64,13,0,1);
    need(limit.status==Status::budget&&limit.steps==1&&limit.highest==13,"halt after budget");
    auto halt=check(m,stop,{0},0,64,13,0,2);
    need(halt.status==Status::halted&&halt.steps==1&&halt.highest==14,"in-budget halt");
    auto skipped=check(m,stop,{0},0,64,13,0,0);
    need(!skipped.read_any() && skipped.status==Status::budget,"zero budget");
    check(m,stop,{},5,5,5,1,0,5);
    std::string loop="1RB1RB_0LA0LA";
    bb::Overlap<> cyc(loop);
    for(U b=0;b<10;++b){
        auto r=check(cyc,loop,{0,0},10,99,63,0,b);
        need(r.status==(b>=3?Status::cycle:Status::budget),"cycle boundary");
        if(b>=3)need(r.period==2&&r.steps==3,"inexact local cycle");
    }
    // A long initial sweep enters a two-cell cycle exactly 68 moves in.
    std::string late="0RA1RB_0LA1LA";
    bb::Overlap<> delayed(late);
    for(U b=65;b<=73;++b){
        auto r=check(delayed,late,{0,U(1)<<14},1,127,10,0,b);
        need(r.status==(b>=70?Status::cycle:Status::budget),"cycle after many tiles");
        if(b>=70)need(r.steps==70&&r.period==2&&r.lowest==10&&r.highest==79,"late cycle extent");
    }
    check(delayed,late,{0,U(1)<<14},1,127,10,0,UINT64_MAX);
    // The following cycle is too wide to fit in one tile. Even a very
    // long run must respect the cap and may yield an inconclusive budget.
    std::string wide="0RA1LB_0LB1RA";
    bb::Overlap<> bounce(wide);
    auto wide_result=check(bounce,wide,{U(1)<<63,U(1)<<57},3,126,64,0,4096);
    need(wide_result.status==Status::budget&&wide_result.steps==4096,"wide cycle budget");
    std::string sweep="0LA1LA_1RB0RB";
    bb::Overlap<8> sw(sweep);
    for(U b=0;b<=194;++b){
        for(unsigned q=0;q<2;q++){
            check(sw,sweep,{0,~U(0),11},0,192,q?0:191,q,b);
            check(sw,sweep,{3,~U(0),42},INT64_MIN+1,INT64_MIN+192,INT64_MIN+128,q,b,INT64_MIN);
            check(sw,sweep,{3,~U(0),42},INT64_MAX-191,INT64_MAX,INT64_MAX-128,q,b,INT64_MAX-191);
        }
    }
    // A counter with a left marker. Its long stay inside a single tile
    // exercises the finite local cap, including exact budget cutoffs.
    std::string count="1LB0RC_0LD1RA_0RA1RA_0LB1LB";
    bb::Overlap<8> cm(count);
    for(U b:{1,8,121,254,255,256,257,511,512,513,1280,65535}){
        auto r=check(cm,count,{U(1)<<57,0},57,75,58,0,b);
        if(b<=513)need(r.status==Status::budget&&r.steps==b,"counter budget");
    }
}
#ifdef TEST_GUARD_PAGES
// Optional POSIX regression. Put each endpoint of storage against a
// protected page. An accidental load or store across that boundary faults.
void guard_pages() {
    long page=sysconf(_SC_PAGESIZE);
    need(page>=128,"page size");
    auto n=std::size_t(page);
    void *base=mmap(nullptr,3*n,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    need(base!=MAP_FAILED,"guard page allocation");
    auto *mid=static_cast<unsigned char*>(base)+n;
    need(mprotect(mid,n,PROT_READ|PROT_WRITE)==0,"test page permissions");
    bb::Overlap<> sweep("0LA1LA_1RB0RB");
    for(auto *ptr : {mid,mid+n-sizeof(U)}) {
        auto *p=new (ptr) U(0);
        for(I length=1;length<=64;++length)for(unsigned q=0;q<2;++q){
            for(I lo : {I(0),64-length}){
                I hi=lo+length;
                *p=0;
                auto r=sweep.run(p,1,lo,hi,q?lo:hi-1,q,128);
                need(r.status==(q?Status::right:Status::left)&&r.steps==U(length),"guarded sweep");
                need(r.lowest==lo&&r.highest==hi-1,"guarded read extent");
                U expected=(~U(0)>>(64-length))<<lo;
                need(*p==(q?expected:0),"guarded write extent");
            }
        }
    }
    need(munmap(base,3*n)==0,"guard page release");
}
#endif
void exhaustive() {
    // All two-state binary partial tables, all three-cell words, all starts.
    for(unsigned i=0;i<6561;++i){
        std::string code;
        unsigned p=i;
        for(int j=0;j<4;++j){
            if(j==2)code+='_';
            unsigned v=p%9;p/=9;
            if(v==8)code+="---";
            else {
                code+=char('0'+(v&1));
                code+=(v&2?'R':'L');
                code+=(v&4?'B':'A');
            }
        }
        bb::Overlap<3> m(code);
        for(unsigned v=0;v<8;++v)for(int x=0;x<3;++x)for(unsigned q=0;q<2;++q){
            check(m,code,{U(v)<<62,v>>2},62,65,x+62,q,59);
        }
    }
}
template<unsigned R>void fuzz(std::mt19937_64& rnd,unsigned cases,unsigned loops) {
    for(unsigned i=0;i<cases;++i){
        unsigned n=unsigned(2+rnd()%5);
        std::string code;
        for(unsigned a=0;a<n;++a){
            if(a)code+='_';
            for(int j=0;j<2;++j){
                if(rnd()%10==0)code+=(rnd()%2?"---":"HHH");
                else {
                    code+=char('0'+rnd()%2);
                    code+=rnd()%2?'L':'R';
                    code+=char('A'+rnd()%n);
                }
            }
        }
        bb::Overlap<R> m(code);
        need(m.states()==n,"states");
        for(unsigned j=0;j<loops;++j) {
            I lo=I(rnd()%248),hi=lo+1+I(rnd()%U(256-lo));
            I head=lo-1+I(rnd()%U(hi-lo+2));
            if(j%4==0)head=lo; else if(j%4==1)head=hi-1;
            I orig=I(rnd()%2048)-1024;
            std::vector<U> w={rnd(),rnd(),rnd(),rnd()};
            unsigned q=unsigned(rnd()%n);
            U b=(rnd()%(j%2?301:21));
            auto r=check(m,code,w,lo+orig,hi+orig,head+orig,q,b,orig);
            // Change all cells in the backing store outside the known interval.
            for(I z=0;z<256;++z)if(z<lo||z>=hi)w[U(z)/64]^=U(1)<<(z%64);
            auto u=check(m,code,w,lo+orig,hi+orig,head+orig,q,b,orig);
            need(r.status==u.status&&r.steps==u.steps&&r.x==u.x&&r.q==u.q&&
                 r.lowest==u.lowest&&r.highest==u.highest&&r.period==u.period,
                 "padding influenced result");
        }
    }
}
int main(){
    std::mt19937_64 rnd(0x43718fac);
#ifdef TEST_GUARD_PAGES
    guard_pages();
#endif
    specific();exhaustive();
    fuzz<2>(rnd,500,40);
    fuzz<4>(rnd,500,40);
    fuzz<6>(rnd,100,200);
    fuzz<8>(rnd,100,600);
    fuzz<10>(rnd,5,5000);
    fuzz<11>(rnd,1,5000);
    std::cout<<"PASS "<<trials<<" exact bounded walks. All 6561 two-state binary tables tested.\n";
}

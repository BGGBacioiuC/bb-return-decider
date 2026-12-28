#include "left.hpp"
#include "wall.hpp"
#include <fstream>
#include <iostream>

namespace recheck {
constexpr u64 hard_limit = 1000000000000ULL;
constexpr u64 default_events = 50000000;
constexpr int tile_width = 13;

ticks parse_number(std::string_view s, ticks limit) {
    require(!s.empty(), "missing number");
    ticks n = 0;
    for (char c : s) {
        require(c >= '0' && c <= '9', "expected an unsigned decimal");
        unsigned digit = unsigned(c-'0');
        require(digit <= limit && n <= (limit-digit)/10, "decimal out of range");
        n = n*10 + digit;
    }
    return n;
}
struct Tokens {
    std::string source;
    std::size_t p = 0;
    explicit Tokens(const char* path) {
        std::ifstream in(path, std::ios::binary);
        require(bool(in), "cannot open certificate");
        source.resize(1048577);
        in.read(source.data(), std::streamsize(source.size()));
        require(!in.bad() && in.eof(), "unreadable certificate or more than 1 MiB");
        source.resize(std::size_t(in.gcount()));
    }
    static bool space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
    bool more() {
        while (p<source.size() && space(source[p])) ++p;
        return p<source.size();
    }
    std::string take() {
        require(more(), "truncated certificate");
        std::size_t start=p;
        while (p<source.size() && !space(source[p])) ++p;
        require(p-start <= 256, "oversized token");
        return source.substr(start,p-start);
    }
    u64 number(u64 limit = hard_limit) { return u64(parse_number(take(),limit)); }
    ticks clock() { return parse_number(take(),tick_max); }
    std::string bits(std::size_t limit = 63) {
        std::string s = take();
        if (s == "-") return {};
        require(s.size() <= limit && s.find_first_not_of("01") == std::string::npos,
                "invalid or oversized binary word");
        return s;
    }
    int state(const Machine& m) {
        auto s = take();
        require(s.size()==1 && s.front()>='A' && s.front()<'A'+m.size, "invalid state");
        return s.front()-'A';
    }
};

struct Seed {
    std::vector<unsigned char> tape;
    std::size_t head, first;
    int state = 0;
    explicit Seed(const Machine& tm, u64 n, const Wall& wall, const std::string& cap, u64 k)
        : tape(2*n+1), head(n), first(n) {
        for (u64 i=0; i<n; ++i) {
            const auto& op=tm(state,tape[head]);
            require(op.next >= 0, "halt during boot");
            state=op.next;
            tape[head]=static_cast<unsigned char>(op.bit);
            if (op.dir>0) ++head; else --head;
            first=std::min(first,head);
        }
        const u64 known=tape.size()-head-1;
        require(wall.extent(cap,k) <= known, "initial right side extends beyond boot tape");
        for (u64 i=0; i<known; ++i)
            require(tape[head+1+i] == wall.at(cap,k,i), "incorrect initial right side");
    }
};

void check(const char* path, std::string_view expected, u64 budget, bool show_loop) {
    Tokens in(path);
    require(in.take()=="BRD1", "unknown certificate version");
    std::string table=in.take();
    require(table==expected, "machine does not match expected table");
    auto side=in.take();
    require(side=="L" || side=="R", "unknown orientation");
    const Machine tm(table,side=="L");
    u64 boot=in.number(10000000);
    Wall wall{in.bits(32),in.bits()};
    require(!wall.unit.empty(), "empty unit");
    auto seed_cap=in.bits();
    u64 k=in.number();
    const u64 prefix=in.number(), length=in.number(), width=in.number(1048576);
    const u64 gain=in.number(), shift=in.number();
    const ticks time1=in.clock(), time2=in.clock();
    require(length && width, "nonempty loop and suffix required");
    require(prefix+length <= budget, "event budget exceeded, use --max-events N for a longer replay");
    require(shift<=length && gain<=length*64, "impossible cut or counter change");
    require(time1 >= boot+prefix && time2 > time1 && time2-time1 >= length,
            "times do not allow positive-length events");
    u64 n=in.number(4096);
    require(n>0, "empty rule table");
    Dispatcher rules(tm.size);
    int cap=rules.intern(seed_cap);
    u64 right_work=20000000;
    for (u64 i=0; i<n; ++i) {
        auto type=in.take();
        require(type=="P" || type=="S" || type=="R" || type=="X", "invalid rule tag");
        int q=in.state(tm);
        auto w=in.bits();
        u64 guard=in.number(64);
        int id=rules.intern(w);
        if (type=="P" || type=="S") {
            auto a=peel_rule(rules,wall,q,w,guard,type=="S");
            rules.insert(id,q,a);
        } else {
            u64 j=type=="R" ? in.number() : 0;
            int next=in.state(tm);
            auto v=in.bits();
            u64 out=in.number(64);
            auto a=verify_right(tm,rules,wall,q,w,guard,type=="X",j,next,v,out,right_work);
            rules.insert(id,q,a);
        }
    }
    require(!in.more(), "extra certificate data");

    const Seed seed(tm,boot,wall,seed_cap,k);
    const TileTable<tile_width> cache(tm);
    Left<tile_width> left(cache, i64(seed.first)-i64(boot));
    for (auto i=seed.first; i<=seed.head; ++i) left.push(seed.tape[i]);
    int q=seed.state;
    ticks clock=boot;
    u64 tiles_left=budget*128+1048576;
    // Each ranged rule accepts any extra copies. The smallest slack
    // above its guard bounds how many copies can be removed uniformly.
    u64 slack=std::numeric_limits<u64>::max();
    auto run = [&](u64 count, bool loop) {
        i64 minimum=left.boundary();
        for (u64 i=0; i<count; ++i) {
            Exit e=left.serve(q);
            require(e.full_hops <= tiles_left, "left work budget exhausted");
            tiles_left -= e.full_hops;
            minimum=std::min(minimum,e.lowest);
            const auto& a=rules.find(cap,e.state,k);
            require(!loop || !gain || !a.exact, "exact rule used inside a growing loop");
            if (a.peel>=0) left.push(a.peel);
            u64 repeats=k-a.guard;
            if (loop && gain) slack=std::min(slack,repeats);
            account(clock, ticks(e.cost)+a.base+ticks(repeats)*a.slope);
            // The input and event bounds give k <= 10^12 + 64 * 10^12.
            k=repeats+a.out;
            q=a.state;
            cap=a.cap;
        }
        return minimum;
    };
    run(prefix,false);
    require(clock==time1, "wrong initial loop time");
    const int q0=q, cap0=cap;
    const i64 cut=left.boundary();
    const u64 k0=k;
    const auto suffix=left.suffix(width);
    i64 lowest=run(length,true);
    require(clock==time2, "wrong final loop time");
    require(lowest >= cut-i64(width), "loop read beyond the saved suffix");
    require(left.boundary()==cut+i64(shift), "incorrect cut shift");
    require(k==k0+gain, "incorrect counter gain");
    require(q==q0 && cap==cap0, "control or cap did not recur");
    require(left.suffix(width)==suffix, "left suffix did not recur");
    std::cout << "PASS nonhalting " << table << " side=" << side
              << " prefix=" << prefix << " loop=" << length
              << " width=" << width << " read=" << cut-lowest
              << " cut=" << cut << " shift=" << shift
              << " k=" << k0 << " gain=" << gain
              << " before=" << decimal(time1) << " after=" << decimal(time2) << '\n';
    if (show_loop) {
        const auto& front=rules.word(cap0);
        // BRL1 orders the stack from the scanned cell outwards, as in Rocq.
        std::cout << "BRL1 " << table << ' ' << side << ' ' << prefix << ' '
                  << length << ' ' << char('A'+q0) << ' ' << (front.empty()?"-":front)
                  << ' ' << (gain ? k0-slack : k0) << ' '
                  << std::string(suffix.rbegin(),suffix.rend()) << '\n';
    }
}
} // namespace recheck

int main(int argc, char** argv) {
    try {
        constexpr auto usage="usage: check CERT EXPECTED_TABLE [--max-events N] [--show-loop]";
        recheck::require(argc>=3,usage);
        bool show=false, limited=false;
        auto budget=recheck::default_events;
        for (int i=3;i<argc;++i) {
            std::string_view arg(argv[i]);
            if (arg=="--show-loop" && !show) show=true;
            else if (arg=="--max-events" && !limited && i+1<argc) {
                budget=recheck::u64(recheck::parse_number(argv[++i],recheck::hard_limit));
                limited=true;
            } else throw std::runtime_error(usage);
        }
        recheck::check(argv[1],argv[2],budget,show);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "REJECT " << e.what() << '\n';
        return 1;
    }
}

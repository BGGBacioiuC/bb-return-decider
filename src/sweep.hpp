#pragma once
#include "wall.hpp"
#include "overlap.hpp"

namespace brd {

// Keep the 2,048 cells immediately before the cut aligned in 16-bit tiles.
// The packed backing tape stays authoritative below this interval. A peel
// evicts one old bit to the backing tape and appends the incoming bit.
class Tape {
    U limit;
    I origin;
    std::vector<U> words;
    static constexpr int count=128, cells=16*count;
    using Tile=std::uint16_t;
    // The hot loop prefetches both neighbors. The two guard slots are never
    // selected as inputs to a transition, even at the edge of this cache.
    std::array<Tile,count+2> tiles{};
    friend class Sweep;

    void ensure(I x) {
        U index=U(x-origin)>>6;
        if (index>=words.size()) {
            if (index>=limit) throw Limit("tape memory limit");
            words.resize(std::min<U>(std::max<U>(index+1,2*words.size()),limit));
        }
    }
    void bit(I x,int b) {
        U i=U(x-origin);
        U& word=words[i>>6];
        word=(word & ~(U(1)<<(i&63))) | (U(b)<<(i&63));
    }
    U packed(I cut) const {
        U i=U(cut-origin-64), r=i&63;
        U bits=words[i>>6]>>r;
        return r ? bits | (words[(i>>6)+1]<<(64-r)) : bits;
    }
    U group(int i) const {
        return U(tiles[i])|(U(tiles[i+1])<<16)|(U(tiles[i+2])<<32)|(U(tiles[i+3])<<48);
    }
    void load(I cut) {
        for (int i=1;i<=count;i+=4) {
            U word=packed(cut-cells+(i+3)*16);
            for (int j=0;j<4;++j) tiles[i+j]=Tile(word>>(16*j));
        }
    }
    void store(I cut) {
        U offset=U(cut-origin-cells), shift=offset&63;
        U* dst=words.data()+(offset>>6);
        U keep=(U(1)<<shift)-1;
        U carry=*dst&keep;
        for (int i=1;i<=count;i+=4) {
            U word=group(i);
            *dst++=carry|(word<<shift);
            if (shift) carry=word>>(64-shift);
        }
        if (shift) *dst=(*dst&~keep)|carry;
    }
public:
    template<class Seed,class Options>
    Tape(const Seed& s,const Options& opts) :
        limit(opts.memory*(1u<<17)),
        origin(I(s.lo)-I(std::max<U>(opts.width+128,1u<<21))) {
        ensure(I(s.pos)+65536);
        for (int i=0;i<int(s.left.size());++i)
            if (s.left[i]=='1') bit(I(s.lo)+i,1);
        load(s.pos+1);
    }
    void push(I cut,int b) {
        ensure(cut);
        bit(cut-cells,tiles[1]&1);
        for (int i=1;i<count;++i)
            tiles[i]=Tile((tiles[i]>>1)|(unsigned(tiles[i+1])<<15));
        tiles[count]=Tile((tiles[count]>>1)|(unsigned(b)<<15));
    }
    // Snapshot word j, counting from the current cut towards the left.
    U suffix(I cut,U j) const {
        return j<count/4 ? group(count-3-4*int(j)) : packed(cut-I(64*j));
    }
};

// Runs start at cut-1. Shortcuts establish only an exact finite path.
// As with the fallback walker, a budget result is inconclusive, including
// for a cycle spanning multiple tiles.
class Sweep {
    const Machine& machine;
    bb::Overlap<> fallback;
    using Arc=std::uint32_t;
    std::vector<Arc> table;

    // The key holds the tile in bits 0..15, movement direction in bit 16
    // (1 means moving right), and state in bits 17..19. A result packs
    // the rewritten tile, exit direction and state in those same fields.
    // Bits 20..23 hold the lowest read offset and 24..31 the step count.
    // Zero entries are unknown. Cache only exact, positive-length exits.
    Arc compute(unsigned key) {
        unsigned word=key&65535, q=key>>17;
        int x=(key&65536)?0:15, low=x;
        for (unsigned t=1;t<=255;++t) {
            low=std::min(low,x);
            auto a=machine.read(int(q),(word>>x)&1);
            if (!a.dx) return 0;
            word=(word&~(1u<<x))|(unsigned(a.bit)<<x);
            x+=a.dx;
            q=unsigned(a.next);
            if (x<0 || x>=16) {
                unsigned next=(q<<17)|(unsigned(x>=16)<<16);
                return word|next|(unsigned(low)<<20)|(t<<24);
            }
        }
        return 0;
    }
    bool pass(unsigned state,int bit,int dx) const {
        auto a=machine.read(int(state),bit);
        return a.dx==dx && a.bit==bit && a.next==int(state);
    }
public:
    explicit Sweep(const Machine& m):machine(m),fallback(m.code),table(unsigned(m.states)<<17) {}
    bb::Walk run(Tape& tape,I cut,unsigned state,U budget) {
        if (state>=unsigned(machine.states)) throw std::invalid_argument("invalid entry state");
        auto* tiles=tape.tiles.data()+1;
        auto* cache=table.data();
        I pos=Tape::count-1, low=Tape::cells;
        U ticks=0;
        unsigned qs=state<<17;
        unsigned cell=tiles[pos];
        int bit=int(cell&1);
        // Skip a uniform suffix only when this state crosses it unchanged.
        // On the return trip we must check the outgoing state independently.
        if ((cell==65535||cell==0) && pass(state,bit,-1) && budget>=Tape::cells) {
            do { --pos; ticks+=16; } while (pos>0 && tiles[pos]==cell);
            cell=tiles[pos];
            low=16*(pos+1);
        }
        I end=pos+1;
        while (U(pos)<U(end)) {
            unsigned key=qs|cell;
            Arc a=cache[key];
            unsigned left=tiles[pos-1],right=tiles[pos+1];
            if (!a) {
                a=cache[key]=compute(key);
                if (!a) break;
            }
            if ((a>>24)>budget-ticks) break;
            tiles[pos]=Tape::Tile(a);
            low=std::min(low,16*pos+((a>>20)&15));
            pos+=(a&65536)?1:-1;
            cell=(a&65536)?right:left;
            qs=a&0xf0000u;
            ticks+=a>>24;
        }
        low+=cut-Tape::cells;
        if (pos==end) {
            U skipped=16*(Tape::count-end);
            if (!skipped || (skipped<=budget-ticks && pass(qs>>17,bit,1)))
                return {bb::Status::right,ticks+skipped,cut,qs>>17,low,cut-1,0};
        }
        // Unfinished tile, exit on the left, or a nonuniform return through
        // the skipped suffix. Resume the bounded walker at the exact head.
        tape.store(cut);
        I x=cut-Tape::cells+pos*16+((qs&65536)?0:15);
        auto w=fallback.run(tape.words.data(),tape.words.size(),tape.origin,cut,
                            x,qs>>17,budget-ticks,tape.origin);
        tape.load(cut);
        w.steps+=ticks;
        w.lowest=std::min(w.lowest,low);
        if (ticks) w.highest=cut-1;
        return w;
    }
};
}

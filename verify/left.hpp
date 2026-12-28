#ifndef RETURN_VERIFY_LEFT_HPP
#define RETURN_VERIFY_LEFT_HPP
#include "machine.hpp"

namespace recheck {
// First departures from fixed tiles. The tag is twice the state, plus one
// for rightward travel. On entry, even tags start on the rightmost bit.
// Each result carries the minimum offset read and the exact raw duration.
// Unsupported results use tag 255. They may never be used in a proof.
template<int K> class TileTable {
    static_assert(K >= 2 && K <= 16);
    const Machine& tm;
    mutable std::vector<u64> data;
    std::array<std::size_t,K+1> base{};
    static constexpr int fuel = 65535;
    static constexpr u64 bad = u64(255)<<16;
    static constexpr u64 work_limit = 200000000;
    mutable u64 built = 0;
    u64 build(int bits, int tag, unsigned word) const {
        int p = tag & 1 ? 0 : bits-1;
        int state = tag/2, lowest = p;
        int n = 0;
        while (p >= 0 && p < bits) {
            const auto& op = tm(state,(word >> p) & 1);
            if (op.next < 0 || n >= fuel) return bad;
            if (++built > work_limit) throw std::runtime_error("tile construction budget exhausted");
            lowest = std::min(lowest, p);
            word = (word & ~(1u<<p)) | (unsigned(op.bit)<<p);
            state = op.next;
            p += op.dir;
            ++n;
        }
        unsigned heading = unsigned(2*state + (p >= bits));
        return word | (u64(heading)<<16) | (u64(lowest)<<24) | (u64(n)<<32);
    }
public:
    explicit TileTable(const Machine& machine) : tm(machine) {
        std::size_t count = 0;
        for (int b = 1; b <= K; ++b) {
            base[b] = count;
            count += std::size_t(2*tm.size) << b;
        }
        data.resize(count);
    }
    // Zero is a sentinel. A valid excursion has at least one transition.
    // Only encountered tiles are compiled, including on machines whose
    // other tile configurations would cycle forever internally.
    u64 lookup(int bits, int tag, unsigned word) const {
        auto& op = data[base[bits] + (tag<<bits) + word];
        if (!op) op = build(bits, tag, word);
        return op;
    }
    int states() const { return tm.size; }
};

struct Exit {
    int state;
    i64 lowest; // exact normalized position read, inclusive
    u64 cost;
    u64 full_hops;
};

// Position c is the first cell of the right word. A left service starts on
// c-1 and stops on its first step to c. Bits in a tile are numbered with
// the leftmost bit at offset zero. Only the rightmost tile can be short.
template<int K> class Left {
    using Word = std::uint16_t;
    static constexpr std::size_t max_tiles = 1u<<27;
    static constexpr u64 max_hops = 1u<<23;
    const TileTable<K>& cache;
    std::vector<Word> cells;
    std::size_t top;
    int used;
    i64 cut;
    void grow() {
        const auto n = cells.size();
        require(n < max_tiles, "left storage exhausted");
        std::vector<Word> v(n*2);
        std::copy(cells.begin(), cells.end(), v.begin()+n/2);
        top += n/2;
        cells.swap(v);
    }
public:
    explicit Left(const TileTable<K>& table, i64 origin = 0)
        : cache(table), cells(4096,0), top(cells.size()/2), used(K), cut(origin) {
        require(origin >= -(i64(1)<<50) && origin <= (i64(1)<<50), "origin out of range");
    }
    i64 boundary() const { return cut; }
    void push(int b) {
        require(b == 0 || b == 1, "invalid pushed bit");
        if (used == K) {
            if (top+1 == cells.size()) grow();
            ++top; used=0; cells[top]=0;
        }
        cells[top] = Word(unsigned(cells[top]) | (unsigned(b)<<used));
        ++used; ++cut;
    }
    void append(std::string_view bits) {
        for (char c : bits) push(c-'0');
    }
    int peek(std::size_t distance = 0) const {
        if (distance < unsigned(used))
            return (cells[top] >> (used-1-distance)) & 1;
        const auto off = distance-used;
        if (off / K >= top) return 0;
        return (cells[top-1-off/K] >> (K-1-off%K)) & 1;
    }
    std::string suffix(std::size_t len) const {
        std::string s(len,'0');
        for (std::size_t i=0; i<len; ++i) s[len-1-i] += peek(i);
        return s;
    }

    Exit serve(int state) {
        require(state >= 0 && state < cache.states(), "invalid service state");
        int tag = 2*state;
        u64 hops = 0, duration = 0;
        i64 minimum = cut;
        const i64 ceiling = cut-used;
        for (;;) {
            u64 op = cache.lookup(used,tag,cells[top]);
            cells[top] = Word(op);
            duration += op>>32;
            tag = (op>>16)&255;
            minimum = std::min(minimum, ceiling + i64((op>>24)&255));
            require(tag != 255, "no verified first departure for short tile");
            if (tag&1) return Exit{tag/2, minimum, duration, hops};
            std::size_t depth=1;
            do {
                if (depth > top) grow();
                const auto j = top-depth;
                op = cache.lookup(K,tag,cells[j]);
                cells[j] = Word(op);
                duration += op>>32;
                tag = (op>>16)&255;
                minimum = std::min(minimum, ceiling - i64(K*depth) + i64((op>>24)&255));
                if (tag == 255 || ++hops >= max_hops)
                    throw std::runtime_error("unverified or overlong left service");
                depth = depth + 1 - 2*std::size_t(tag&1);
            } while (depth);
        }
    }
};
} // namespace recheck
#endif

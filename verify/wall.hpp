#ifndef RETURN_VERIFY_WALL_HPP
#define RETURN_VERIFY_WALL_HPP
#include "machine.hpp"
#include <map>
#include <utility>

namespace recheck {
struct Wall {
    std::string unit, tail;
    // The logical right tape is cap, k copies of unit, tail, then blank.
    // The extent is computed arithmetically to avoid expanding large k.
    u64 extent(const std::string& cap, u64 k) const {
        auto after_last = [](const std::string& s) -> u64 {
            auto pos = s.rfind('1');
            return pos == std::string::npos ? 0 : pos+1;
        };
        if (u64 n = after_last(tail)) return cap.size() + k*unit.size() + n;
        if (k) {
            if (u64 n = after_last(unit)) return cap.size() + (k-1)*unit.size() + n;
        }
        return after_last(cap);
    }
    int at(const std::string& cap, u64 k, u64 p) const {
        if (p < cap.size()) return cap[p]-'0';
        p -= cap.size();
        if (p < k*unit.size()) return unit[p % unit.size()]-'0';
        p -= k*unit.size();
        return p < tail.size() ? tail[p]-'0' : 0;
    }
};

// A compiled right-hand rule. Time is 'base + (k-guard)*slope' and
// the resulting counter is 'k - guard + out'. A peel changes only the cut.
struct Action {
    u64 guard = 0, out = 0, base = 0, slope = 0;
    int state = -1, cap = -1, peel = -1;
    bool exact = false;
};
struct Row {
    int ranged = -1;
    std::vector<std::pair<u64,int>> exact;
};

class Dispatcher {
    int states;
    std::map<std::string,int> ids;
    std::vector<Row> rows;
    std::vector<Action> actions;
public:
    explicit Dispatcher(int n) : states(n) {}
    int intern(const std::string& cap) {
        auto p = ids.emplace(cap, int(ids.size()));
        if (p.second) rows.resize(ids.size()*states);
        return p.first->second;
    }
    const std::string& word(int cap) const {
        for (const auto& item:ids)
            if (item.second==cap) return item.first;
        throw std::logic_error("unrecognized cap");
    }
    void insert(int cap, int state, const Action& a) {
        auto& row = rows[cap*states + state];
        int i = int(actions.size());
        for (auto entry : row.exact)
            require(a.exact ? a.guard != entry.first : a.guard > entry.first,
                    "overlapping right rules");
        if (row.ranged >= 0)
            require(a.exact && a.guard < actions[row.ranged].guard, "overlapping right rules");
        if (a.exact) row.exact.emplace_back(a.guard,i);
        else row.ranged = i;
        actions.push_back(a);
    }
    const Action& find(int cap, int state, u64 k) const {
        const auto& row = rows[cap*states + state];
        if (row.ranged >= 0 && k >= actions[row.ranged].guard) return actions[row.ranged];
        for (auto entry : row.exact)
            if (entry.first == k) return actions[entry.second];
        throw std::runtime_error("missing right rule for reached state, cap and counter");
    }
};

inline Action peel_rule(Dispatcher& rules, const Wall& wall, int q,
                        const std::string& cap, u64 guard, bool exact) {
    Action a;
    a.state = q;
    a.guard = a.out = guard; a.exact = exact;
    if (!cap.empty()) {
        a.cap = rules.intern(cap.substr(1));
        a.peel = cap[0]-'0';
    } else if (guard) {
        a.cap = rules.intern(wall.unit.substr(1));
        a.peel = wall.unit[0]-'0';
        --a.out;
    } else {
        require(exact && wall.tail.empty(), "zero peel requires an exact S and empty tail");
        a.cap = rules.intern("");
        a.peel = 0;
        a.exact = true;
    }
    return a;
}

// The cut j is the gap before cell j. Crossing sequences list the states
// *after* crossing. Every list alternates directions and begins rightward.
// At gap 0 the entry state counts as a crossing. Equal lists allow splicing
// the left trajectory at j+u to the right trajectory at j, duplicating one
// strip. Both words contain that strip within their periodic parts, so the
// input and output each gain one copy, even if the offset is not aligned.
inline Action verify_right(const Machine& tm, Dispatcher& rules, const Wall& wall,
                           int q, const std::string& cap, u64 guard, bool exact,
                           u64 j, int next, const std::string& newcap, u64 out,
                           u64& work_left) {
    const u64 u = wall.unit.size();
    if (!exact) {
        require(guard && out, "a repeated rule needs at least one unit on each side");
        require(j >= cap.size() && j <= cap.size() + u*(guard-1),
                "strip outside input units");
        require(j >= newcap.size() && j <= newcap.size() + u*(out-1),
                "strip outside output units");
    }
    const auto len = cap.size() + u*guard + wall.tail.size();
    std::vector<unsigned char> tape(len);
    for (u64 i=0; i<len; ++i) tape[i] = static_cast<unsigned char>(wall.at(cap,guard,i));

    Action a;
    a.guard = guard;
    a.out = out;
    a.exact = exact;
    a.state = next;
    a.cap = rules.intern(newcap);
    std::string first, second;
    if (!exact && !j) first += char('A'+q);
    i64 p = 0;
    do {
        require(work_left && a.base < 2000000, "right simulation budget exhausted");
        --work_left;
        if (u64(p) == tape.size()) tape.push_back(0);
        const auto& op = tm(q,tape[p]);
        require(op.next >= 0, "halt during right rule");
        tape[p] = static_cast<unsigned char>(op.bit);
        ++a.base;
        q = op.next;
        if (!exact) {
            if (j <= u64(p) && u64(p) < j+u) ++a.slope;
            u64 crossed = u64(p) + (op.dir>0);
            if (crossed == j) first += char('A'+q);
            if (crossed == j+u) second += char('A'+q);
        }
        p += op.dir;
    } while (p >= 0);
    require(q == next, "wrong right exit state");
    require(wall.extent(newcap,out) <= tape.size(), "right output extends beyond written tape");
    for (std::size_t i=0; i<tape.size(); ++i)
        require(tape[i] == wall.at(newcap,out,i), "wrong right output bits");
    require(exact || first == second, "unequal crossing sequences");
    return a;
}
} // namespace recheck
#endif

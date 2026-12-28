#ifndef RETURN_VERIFY_MACHINE_HPP
#define RETURN_VERIFY_MACHINE_HPP
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace recheck {
using u64 = std::uint64_t;
using i64 = std::int64_t;
using ticks = unsigned __int128;
inline constexpr ticks tick_max = ~ticks(0);

inline void require(bool test, const char* message) {
    if (!test) throw std::runtime_error(message);
}
inline std::string decimal(ticks n) {
    std::string s;
    do { s += char('0' + n % 10); n /= 10; } while (n);
    std::reverse(s.begin(), s.end());
    return s;
}
inline void account(ticks& n, ticks more) {
    require(tick_max - n >= more, "raw time overflow");
    n += more;
}

struct Rule {
    int bit = 0, dir = 0, next = -1;
};
struct Machine {
    int size = 0;
    Rule rules[26][2]{};

    explicit Machine(std::string_view text, bool reflect = false) {
        require(!text.empty() && text.size() <= 41 && text.size() % 7 == 6,
                "invalid machine length");
        size = int(text.size() + 1) / 7;
        for (int q = 0; q < size; ++q) {
            if (q) require(text[7*q-1] == '_', "missing machine separator");
            for (int x = 0; x != 2; ++x) {
                std::string_view token = text.substr(7*q+3*x, 3);
                if (token == "---" || token == "HHH") continue;
                require(token[0] == '0' || token[0] == '1', "invalid write bit");
                require(token[1] == 'L' || token[1] == 'R', "invalid direction");
                if (token[2] == 'Z') continue;
                require(token[2] >= 'A' && token[2] < 'A'+size, "invalid target state");
                int d = token[1] == 'L' ? -1 : 1;
                rules[q][x] = {token[0]-'0', reflect ? -d : d, token[2]-'A'};
            }
        }
    }
    const Rule& operator()(int q, int b) const { return rules[q][b]; }
};
} // namespace recheck
#endif

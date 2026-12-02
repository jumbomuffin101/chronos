#pragma once

#include "chronos/exchange/restricted_replay.hpp"

namespace golden_operations {
using Replay = chronos::exchange::RestrictedReplay;
inline Replay::Operation make(Replay::Kind kind, std::initializer_list<std::uint64_t> args) {
    Replay::Operation op{kind};
    std::copy(args.begin(), args.end(), op.args.begin());
    return op;
}
inline auto sequence() {
    return std::array{make(Replay::Kind::Open, {1}),
                      make(Replay::Kind::Open, {2}),
                      make(Replay::Kind::Risk, {1, 100, 1000000, 10000000, 100, 10000, 1000, 1, 1}),
                      make(Replay::Kind::Submit, {1, 1, 1, 1, 1, 0, 100, 3}),
                      make(Replay::Kind::Submit, {2, 1, 1, 1, 1, 0, 100, 2}),
                      make(Replay::Kind::Submit, {1, 2, 2, 1, 1, 0, 101, 4}),
                      make(Replay::Kind::Submit, {2, 2, 2, 1, 0, 1, 0, 6}),
                      make(Replay::Kind::Cancel, {1, 3, 2}),
                      make(Replay::Kind::Consume, {1, 1}),
                      make(Replay::Kind::Open, {3}),
                      make(Replay::Kind::Close, {3}),
                      make(Replay::Kind::Cancel, {1, 4, 999})};
}
} // namespace golden_operations

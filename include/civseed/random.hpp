#pragma once

#include <cstdint>
#include <string_view>

namespace civseed {
namespace detail { struct BatchItem; }

enum class Stream { map, game };

struct Draw {
    Stream stream;
    std::uint64_t call;
    std::string_view stage, label;
    std::int64_t bound;
    std::uint16_t effective;
    int result;
    std::uint32_t state;
};

// Optional synchronous observer. Each seed owns its streams and any observer.
struct Trace {
    virtual void record(const Draw& draw) = 0;
    virtual ~Trace() = default;
};

class Random {
public:
    explicit Random(std::uint32_t seed, Stream stream = Stream::map, Trace* trace = nullptr)
        : state_(seed), stream_(stream), trace_(trace) {}

    int get(std::int64_t bound, std::string_view label) {
        state_ = 1103515245u * state_ + 12345u;
        ++calls_;
        const auto effective = static_cast<std::uint16_t>(bound);
        const int result = static_cast<int>(((state_ >> 16) * effective) >> 16);
        if (trace_) trace_->record({stream_, calls_, stage_, label, bound, effective, result, state_});
        return result;
    }

    std::uint32_t state() const { return state_; }
    Random restarted(std::uint32_t seed) const { return Random(seed,stream_,trace_); }
    std::uint64_t calls() const { return calls_; }
    void set_stage(std::string_view name) { stage_ = name; }

private:
    friend struct detail::BatchItem;
    friend class Fractal;
    std::uint32_t state_;
    std::uint64_t calls_ = 0;
    Stream stream_;
    Trace* trace_;
    std::string_view stage_ = "initial";
};

struct Streams {
    Random map, game;
    Streams(std::uint32_t map_seed, std::uint32_t game_seed, Trace* trace = nullptr)
        : map(map_seed, Stream::map, trace), game(game_seed, Stream::game, trace) {}
};
} // namespace civseed

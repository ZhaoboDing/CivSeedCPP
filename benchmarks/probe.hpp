#pragma once
#include <array>
#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <string_view>

// The benchmark build runs the actual scan loop. Attribute nested wall time
// to the innermost active stage. Each worker flushes once per batch.
namespace probe {
using Clock = std::chrono::steady_clock;
struct Sample {
    long long ns = 0;
    long long calls = 0;
};
using Table = std::map<std::string_view, Sample>;
inline thread_local Table local;
inline Table total;
inline std::mutex guard;
inline thread_local bool active = false;

struct Timer {
    static inline thread_local Timer* top = nullptr;
    Timer* parent = nullptr;
    std::string_view name;
    Clock::time_point start;
    long long children = 0;
    explicit Timer(std::string_view label) : name(label) {
        if (!active) return;
        parent = top;
        top = this;
        start = Clock::now();
    }
    void finish() {
        auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
        auto& s = local[name];
        s.ns += elapsed - children;
        ++s.calls;
        if (parent) parent->children += elapsed;
    }
    void next(std::string_view label) {
        if (!active) return;
        finish();
        name = label;
        children = 0;
        start = Clock::now();
    }
    ~Timer() {
        if (!active) return;
        finish();
        top = parent;
    }
};
struct Evaluation {
    Evaluation() { active = true; }
    ~Evaluation() { active = false; }
};
inline void flush() {
    std::lock_guard lock(guard);
    for (auto [name, sample] : local) {
        total[name].ns += sample.ns;
        total[name].calls += sample.calls;
    }
    local.clear();
}
inline void report() {
    for (auto [name, sample] : total)
        std::fprintf(stderr,"%.*s,%lld,%lld\n",int(name.size()),name.data(),sample.calls,sample.ns);
}
} // namespace probe

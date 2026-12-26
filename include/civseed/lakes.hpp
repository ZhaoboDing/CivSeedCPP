#pragma once

#include "fractal.hpp"
#include "profile.hpp"

namespace civseed {
namespace detail { struct BatchItem; }

// XP2:Lakes.lua. Copy a checkpoint to branch a search.
// A trace, when supplied, must outlive the state and its copies.
class LakesPrefix {
public:
    int width, height;
    static constexpr std::array<std::string_view, 7> stages{
        "field1", "field2", "field3", "field4", "field5", "ridges4", "ridges5"
    };

    explicit LakesPrefix(std::uint32_t map_seed, std::uint32_t game_seed = 0,
                         Trace* trace = nullptr, MapOptions options = {});
    MapOptions options() const { return options_; }
    int temperature() const { return temperature_; }
    int age() const { return age_; }
    int water_shift() const { return water_shift_; }

    bool advance();
    void finish() { while (advance()) {} }
    std::size_t completed() const { return completed_; }
    const Streams& rng() const { return rng_; }
    Random& game_stream() { return rng_.game; }
    std::span<const Fractal> fields() const { return fields_; }

private:
    friend struct detail::BatchItem;
    Streams rng_;
    MapOptions options_;
    void resolve_options();
    int temperature_ = 0, age_ = 0, water_shift_ = 0;
    std::vector<Fractal> fields_;
    std::size_t completed_ = 0;
};

} // namespace civseed

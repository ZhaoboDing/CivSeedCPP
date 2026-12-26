#include "civseed/lakes.hpp"
#include <stdexcept>

namespace civseed {

void MapOptions::validate() const {
    for (int value : {world_age,temperature,sea_level,rainfall,resources})
        if (value < 1 || value > 4) throw std::invalid_argument("map option must be 1..4");
    if (start < 1 || start > 3) throw std::invalid_argument("start must be 1..3");
}

LakesPrefix::LakesPrefix(std::uint32_t map_seed, std::uint32_t game_seed, Trace* trace, MapOptions options)
    : rng_(map_seed,game_seed,trace), options_(options) {
    options.validate();
    fields_.reserve(5);
}

void LakesPrefix::resolve_options() {
    const auto& options = options_;
    rng_.map.set_stage("options");
    temperature_ = options.temperature == 4 ?
        1 + rng_.map.get(3,"Random Temperature- Lua") : options.temperature;
    // The random branch returns a raw age, bypassing the named preset mapping.
    constexpr int ages[] = {0,5,3,2};
    age_ = options.world_age == 4 ? 1 + rng_.map.get(3,"Random World Age - Lua") : ages[options.world_age];
    water_shift_ = options.sea_level == 4 ?
        rng_.map.get(9,"Random Sea Level - Lua") - 4 : 4*(2-options.sea_level);
}

bool LakesPrefix::advance() {
    constexpr std::array<FieldSpec, 5> specs{{
        {width, height, 3, wrap_x, 6, 5},
        {width, height, 4, wrap_x, 7, 6},
        {width, height, 5, wrap_x, 7, 6},
        {width, height, 3, wrap_x, 7, 6},
        {width, height, 3, wrap_x, 7, 6}
    }};
    if (completed_ == stages.size()) return false;
    if (completed_ == 0) resolve_options();
    rng_.map.set_stage(stages[completed_]);
    // All five initial fields consume their draws before either ridge pass.
    if (completed_ < specs.size()) {
        fields_.emplace_back(rng_.map, specs[completed_]);
    } else {
        fields_[3 + completed_ - specs.size()].build_ridges(rng_.map, {13, 1, 10, 5});
    }
    ++completed_;
    return true;
}

} // namespace civseed

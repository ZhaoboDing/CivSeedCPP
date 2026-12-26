#pragma once
#include <array>
#include <string_view>
#include <stdexcept>

namespace civseed {
enum class MapSize { duel, tiny, small, standard, large, huge };
struct SizeInfo {
    std::string_view name, key;
    int width, height, majors, minors, max_majors, max_minors, wonders, continents, plates;
};
inline constexpr std::array<SizeInfo,6> sizes{{
    {"duel","DUEL",44,26,2,3,4,6,2,1,3},
    {"tiny","TINY",60,38,4,6,6,10,3,2,3},
    {"small","SMALL",74,46,6,9,10,14,4,3,4},
    {"standard","STANDARD",84,54,8,12,14,18,5,4,4},
    {"large","LARGE",96,60,10,15,16,22,6,5,5},
    {"huge","HUGE",106,66,12,18,20,24,7,6,5}
}};
inline const SizeInfo& profile(MapSize size) { return sizes.at(static_cast<unsigned>(size)); }
inline MapSize parse_size(std::string_view key) {
    for (unsigned i=0;i<sizes.size();++i)
        if (key==sizes[i].name) return MapSize(i);
    throw std::invalid_argument("unknown size, expected duel/tiny/small/standard/large/huge");
}
enum class Script {
    lakes, continents, pangaea, continents_islands, seven_seas, highlands, archipelago,
    inlandsea, fractal, island_plates, primordial, small_continents, splintered_fractal,
    terra, tilted_axis, wetlands, shuffle, mirror
};
struct ScriptInfo {
    std::string_view name, file;
    unsigned major_fertility=150, minor_fertility=50;
    int sea_resources=3, border_percent=15;
    bool water_map=false, wraps=true;
};
inline constexpr std::array<ScriptInfo,18> scripts{{
    {"lakes","Lakes.lua"},
    {"continents","Continents.lua"},
    {"pangaea","Pangaea.lua",300,50,2},
    {"continents-islands","Continents_Islands.lua"},
    {"seven-seas","Seven_Seas.lua",110,25},
    {"highlands","Highlands_XP2.lua",150,50,1,5},
    {"archipelago","Archipelago_XP2.lua",50,5,4,15,true},
    {"inland-sea","InlandSea.lua",200,50,1,15,false,false},
    {"fractal","Fractal.lua",175,50,2},
    {"island-plates","Island_Plates.lua",85,5,4,15,true},
    {"primordial","Primordial.lua",175,50},
    {"small-continents","Small_Continents.lua",110,25,3,15,true},
    {"splintered-fractal","Splintered_Fractal.lua",175,50},
    {"terra","Terra.lua",25,5},
    {"tilted-axis","Tilted_Axis.lua",150,50,3,0,false,false},
    {"wetlands","Wetlands_XP2.lua"},
    {"shuffle","Shuffle.lua",100,25},
    {"mirror","Mirror.lua",300,50,2}
}};
inline const ScriptInfo& script_info(Script id) { return scripts.at(static_cast<unsigned>(id)); }
inline Script parse_script(std::string_view key) {
    for (unsigned i=0;i<scripts.size();++i)
        if (key==scripts[i].name || key==scripts[i].file) return Script(i);
    throw std::invalid_argument("unknown map script");
}

// Configuration IDs as shown by MapDump. Random (4) consumes map draws in script order.
struct MapOptions {
    int world_age = 1, temperature = 2, sea_level = 2, rainfall = 2, resources = 3, start = 3;
    bool apocalypse = false;
    MapSize size = MapSize::tiny;
    Script script = Script::lakes;
    void validate() const;
};

inline void MapOptions::validate() const {
    (void)profile(size);
    (void)script_info(script);
    for (int value : {world_age,temperature,sea_level,rainfall,resources})
        if (value < 1 || value > 4) throw std::invalid_argument("map option must be 1..4");
    if (script==Script::mirror && (size!=MapSize::tiny || start==3))
        throw std::invalid_argument("mirror requires tiny and start 1 (mirrored) or 2 (standard)");
    if (start < 1 || start > 3) throw std::invalid_argument("start must be 1..3");
}
} // namespace civseed

#include "civseed/scan.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
using namespace civseed;

std::int64_t seed_value(std::string_view text) {
    std::int64_t n{};
    const auto end = text.data() + text.size();
    auto [p, ec] = std::from_chars(text.data(), end, n);
    if (ec != std::errc{} || p != end || n < INT32_MIN || n > UINT32_MAX)
        throw std::invalid_argument("expected seed in [-2147483648, 4294967295]");
    return n;
}

int nonnegative(std::string_view text) {
    int n{};
    auto end = text.data()+text.size();
    auto [p, ec] = std::from_chars(text.data(),end,n);
    if (ec != std::errc{} || p != end || n < 0)
        throw std::invalid_argument("expected a nonnegative integer");
    return n;
}

RegionFilter parse_region(std::string_view text) {
    auto take=[&](char delim) {
        auto pos=text.find(delim);
        if (pos==text.npos) throw std::invalid_argument("expected ANCHOR:RADIUS:LAYER:ID=MIN");
        auto part=text.substr(0,pos);
        text.remove_prefix(pos+1);
        return part;
    };
    auto anchor=take(':');
    int radius=nonnegative(take(':'));
    auto layer=take(':');
    int id=nonnegative(take('='));
    using A=RegionFilter::Anchor;
    using L=RegionFilter::Layer;
    return {anchor=="wonder" ? A::wonder : anchor=="start" ? A::start :
                throw std::invalid_argument("region anchor must be wonder or start"),radius,
            layer=="resource" ? L::resource : layer=="feature" ? L::feature : layer=="terrain" ? L::terrain :
                throw std::invalid_argument("expected resource, feature or terrain"),id,nonnegative(text)};
}

class NewFile {
public:
    explicit NewFile(const char* path) : file_(path ? std::fopen(path, "wbx") : nullptr) {
        if (path && !file_) throw std::runtime_error(std::string("cannot create new file: ") + path);
    }
    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;
    ~NewFile() { if (file_) std::fclose(file_); }
    void write(std::string_view bytes) {
        if (std::fwrite(bytes.data(), 1, bytes.size(), file_) != bytes.size())
            throw std::runtime_error("write failed");
    }
    void close() {
        const int status = std::fclose(file_);
        file_ = nullptr;
        if (status != 0) throw std::runtime_error("flush failed");
    }
private:
    std::FILE* file_;
};

struct FileTrace final : Trace {
    NewFile file;
    explicit FileTrace(const char* path) : file(path) {
        if (path) file.write("stream\tcall\tstage\tlabel\tbound\teffective\tresult\tstate\n");
    }
    void record(const Draw& d) override {
        std::ostringstream row;
        row << (d.stream == Stream::map ? "map" : "game") << '\t' << d.call << '\t'
            << d.stage << '\t' << d.label << '\t' << d.bound << '\t' << d.effective
            << '\t' << d.result << '\t' << d.state << '\n';
        file.write(row.view());
    }
};

std::string report(std::int64_t seed, std::int64_t game_seed, const LakesPrefix& lakes) {
    std::ostringstream out;
    out << "{\"map_seed\":" << seed << ",\"game_seed\":" << game_seed
        << ",\"profile\":\"XP2:Lakes.lua/MAPSIZE_" << profile(lakes.options().size).key << "/world_age=1\""
        << ",\"width\":" << lakes.width << ",\"height\":" << lakes.height
        << ",\"calls\":" << lakes.rng().map.calls() << ",\"next_state\":" << lakes.rng().map.state()
        << ",\"game_calls\":" << lakes.rng().game.calls() << ",\"game_state\":" << lakes.rng().game.state()
        << ",\"heights\":[";
    bool first = true;
    for (const auto& f : lakes.fields()) {
        if (!first) out << ',';
        first = false;
        out << '[';
        for (int y = 0; y < f.height(); ++y) {
            if (y) out << ',';
            out << '[';
            for (int x = 0; x < f.width(); ++x) {
                if (x) out << ',';
                out << f.get_height(x,y);
            }
            out << ']';
        }
        out << ']';
    }
    out << "]}\n";
    return out.str();
}

std::string_view leader_name(Player human) {
    auto key = human.leader;
    if (key == "LEADER_VICTORIA_ALT") return "victoria";
    if (key == "LEADER_ABRAHAM_LINCOLN") return "lincoln";
    return key;
}

void write_players(std::ostream& out, const Roster& roster) {
    out << ",\"leader\":\"" << leader_name(roster.majors[0]) << "\",\"roster\":\""
        << (roster.fixed ? "fixed" : "random") << "\"";
    auto group = [&](std::string_view key, const auto& list) {
        out << ",\"" << key << "\":[";
        bool comma = false;
        for (auto p : list) {
            if (comma) out << ',';
            comma = true;
            out << "{\"civ\":\"" << p.civ << "\",\"leader\":\"" << p.leader << "\"}";
        }
        out << ']';
    };
    group("majors",roster.majors);
    group("minors",roster.minors);
    auto ids = [&](std::size_t first, std::size_t n) {
        out << '[';
        for (std::size_t i=0;i<n;++i) { if (i) out << ','; out << first+i; }
        out << ']';
    };
    out << ",\"ids\":{\"majors\":";
    ids(0,roster.majors.size());
    out << ",\"minors\":";
    ids(roster.majors.size(),roster.minors.size());
    out << "},\"barbarians\":true";
    out << ",\"hidden_city_state_slots\":[";
    if (!roster.fixed) {
        for (std::size_t i = 0; i < roster.hidden.size(); ++i) {
            if (i) out << ',';
            out << "{\"id\":" << i+roster.majors.size()+roster.minors.size() << ",\"civ\":\"" << roster.hidden[i].civ << "\"}";
        }
    }
    out << ']';
}

std::string map_json(const World& w, std::int64_t seed, std::int64_t game_seed, bool diagnostics,
                     std::string_view mode) {
    std::ostringstream out;
    out << "{\"map_seed\":" << seed << ",\"game_seed\":" << game_seed
        << ",\"profile\":\"XP2:" << script_info(w.options().script).file << "/MAPSIZE_" << w.size_info().key << "/world_age=" << w.options().world_age << "\"";
    const bool secret = w.resource_set() == ResourceSet::secret_societies;
    out << ",\"mode\":\"" << mode << "\""
        << ",\"resource_set\":\"" << (secret ? "ley-lines" : "standard") << "\"";
    write_players(out,w.players);
    const auto& cfg = w.options();
    out << ",\"temperature\":" << cfg.temperature << ",\"sea_level\":" << cfg.sea_level
        << ",\"rainfall\":" << cfg.rainfall << ",\"resources\":" << cfg.resources
        << ",\"start\":" << cfg.start << ",\"world_age\":" << cfg.world_age
        << ",\"width\":" << w.W << ",\"height\":" << w.H << ",\"stage\":\"" << w.stage() << "\""
        << ",\"calls\":" << w.rng.map.calls() << ",\"next_state\":" << w.rng.map.state()
        << ",\"game_calls\":" << w.rng.game.calls() << ",\"game_state\":" << w.rng.game.state();
    auto grid = [&](std::string_view name,const Grid& a) {
        out << ",\"" << name << "\":[";
        for (int i = 0; i < w.N; ++i) {
            if (i) out << ',';
            out << a[i];
        }
        out << ']';
    };
    grid("plots",w.plots);
    grid("terrain",w.terrain);
    grid("area",w.area);
    grid("continent",w.continent);
    grid("feature",w.feature);
    grid("river_w",w.river[0]);
    grid("river_nw",w.river[1]);
    grid("river_ne",w.river[2]);
    grid("river_w_flow",w.flow[0]);
    grid("river_nw_flow",w.flow[1]);
    grid("river_ne_flow",w.flow[2]);
    grid("cliff_w",w.cliff[0]);
    grid("cliff_nw",w.cliff[1]);
    grid("cliff_ne",w.cliff[2]);
    grid("coastal_lowland",w.lowland);
    grid("resource",w.resource);
    grid("resource_count",w.resource_count);
    grid("improvement",w.improvement);
    if (diagnostics) {
        auto derived = [&](std::string_view name, auto value) {
            auto values = w.grid();
            for (int i = 0; i < w.N; ++i) values[i] = value(i);
            grid(name,values);
        };
        derived("riverCross",[&](int i){ return w.river_crossings(i); });
        derived("impass",[&](int i){ return w.impassable(i); });
        derived("fert",[&](int i){ return w.plot_fertility(i); });
        derived("hills",[&](int i){ return w.is_hill(i); });
        derived("mountain",[&](int i){ return w.is_mountain(i); });
        derived("water",[&](int i){ return w.water(i); });
        derived("lake",[&](int i){ return w.lake(i); });
        derived("naturalWonder",[&](int i){ return w.wonder(w.feature[i]); });
        derived("coastalLand",[&](int i){ return w.coastal(i); });
    }
    out << ",\"starts\":[";
    bool comma = false;
    for (std::size_t i = 0; i < w.starts.size(); ++i) {
        if (w.starts[i] < 0) continue;
        if (comma) out << ',';
        out << '[' << i << ',' << w.starts[i] << ']';
        comma = true;
    }
    out << ']';
    out << "}\n";
    return out.str();
}
} // namespace

int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::cout << "CivSeedCPP " << CIVSEED_VERSION << '\n';
        return 0;
    }
    if (argc < 2 || std::string_view(argv[1]) == "--help") {
        std::cout << "Usage: civseed generate MAP_SEED [--map NAME] [--size SIZE] [--players N] [--city-states N]\n"
                     "       civseed --version\n"
                     "       civseed lakes MAP_SEED [--game-seed N] [--until STAGE]\n"
                     "       civseed players GAME_SEED [--count N]\n"
                     "       civseed lakes-prefix MAP_SEED\n"
                     "       civseed scan MAP_SEED --count N [--threads N] [--game-seed FIRST] [--games N]\n"
                     "       civseed scan-games MAP_SEED --game-seed FIRST --count N [--threads N]\n"
                     "                    [--max-distance D] [--min-horses N] [--min-iron N]\n"
                     "Options: [--out NEW_FILE] [--trace NEW_TSV (except scan)]\n"
                     "Roster: [--leader random|victoria|lincoln|LEADER_*] [--roster random|fixed]\n"
                     "Maps and scans: --mode standard (default) or comma-separated modes:\n"
                     "    secret-societies,apocalypse,zombies,dramatic-ages,heroes\n"
                     "Legacy spelling: --resource-set standard|ley-lines\n"
                     "Final maps: [--detail basic|mapdump] (basic by default)\n"
                     "Scan options: --backend cpu|gpu|auto|terrain|ridges|rivers|candidates|pipeline|resident|device --batch-size 1..512 --stats\n"
                     "    --wonder paititi|ID|none --min-land N --min-hills N --min-mountains N\n"
                     "    --min-terrain ID=N --min-river-tiles N --min-resource ID=N\n"
                     "    --region wonder|start:RADIUS:resource|terrain|feature:ID=MIN (repeatable, excludes center)\n"
                     "    --games N scans consecutive game seeds per map. --no-prune disables region bounds.\n"
                     "Scans emit CSV (default Paititi). scan-games varies the game seed on one map.\n"
                     "Sizes: duel tiny (default) small standard large huge\n"
                     "XP2 defaults: --world-age 1 --temperature 2 --sea-level 2\n"
                     "    --rainfall 2 --resources 3 --start 3 (1..3, 4=random except start)\n"
                     "Roster counts default to the map size. A named leader fixes slot 0.\n"
                     "--roster fixed selects the v0.2 test lineup. lakes-prefix ignores rosters.\n"
                     "lakes-prefix emits only the first five height fields.\n"
                     "Map stages (default goodies):";
        for (auto name : World::stages) std::cout << ' ' << name;
        std::cout << '\n';
        std::cout << "Maps (generate, scan, scan-games):";
        for (const auto& script : scripts) std::cout << ' ' << script.name;
        std::cout << '\n';
        return argc < 2 ? 2 : 0;
    }
    const bool generate = std::string_view(argv[1]) == "generate";
    const bool full = generate || std::string_view(argv[1]) == "lakes";
    const bool vary_game = std::string_view(argv[1]) == "scan-games";
    const bool scan = vary_game || std::string_view(argv[1]) == "scan";
    const bool players = std::string_view(argv[1]) == "players";
    if ((!full && !scan && !players && std::string_view(argv[1]) != "lakes-prefix") || argc < 3)
        throw std::invalid_argument("expected command and seed (see --help)");
    Search query;
    if (players) query.count = 1;
    std::string_view until = World::stages[std::size(World::stages)-1];
    const auto seed = seed_value(argv[2]);
    std::int64_t game_seed = 0;
    PlayerSetup setup;
    bool human_given = false;
    bool diagnostics = false, show_stats = false;
    bool mode_given = false;
    std::string_view mode = "standard";
    bool start_given = false;
    const char *output = nullptr, *trace_path = nullptr;
    for (int i=3; i<argc;) {
        std::string_view opt(argv[i++]);
        if (scan && opt=="--no-prune") {
            query.prune=false;
            continue;
        }
        if (scan && opt=="--stats") {
            show_stats=true;
            continue;
        }
        if (i == argc) throw std::invalid_argument("missing option value");
        const char* arg_value = argv[i++];
        if (opt == "--size") query.options.size = parse_size(arg_value);
        else if ((generate || scan) && opt == "--map") query.options.script = parse_script(arg_value);
        else if ((full || scan || players) && opt == "--players") setup.majors = nonnegative(arg_value);
        else if ((full || scan || players) && opt == "--city-states") setup.minors = nonnegative(arg_value);
        else if (opt == "--out") output = arg_value;
        else if (opt == "--trace" && !scan) trace_path = arg_value;
        else if (opt == "--backend" && scan) {
            std::string_view key(arg_value);
            if (key=="gpu") query.backend=Backend::gpu;
            else if (key=="cpu") query.backend=Backend::cpu;
            else if (key=="auto") query.backend=Backend::automatic;
            else if (key=="terrain") query.backend=Backend::terrain;
            else if (key=="ridges") query.backend=Backend::ridges;
            else if (key=="rivers") query.backend=Backend::rivers;
            else if (key=="candidates") query.backend=Backend::candidates;
            else if (key=="device") query.backend=Backend::device;
            else if (key=="resident") query.backend=Backend::resident;
            else if (key=="pipeline") query.backend=Backend::pipeline;
            else throw std::invalid_argument("expected cpu, gpu, auto, terrain, ridges, rivers, candidates, pipeline, resident or device");
        }
        else if (opt == "--batch-size" && scan) query.batch_size=nonnegative(arg_value);
        else if (opt == "--wonder" && scan) {
            std::string_view key(arg_value);
            query.wonder=key=="none" ? -1 : key=="paititi" ? World::paititi : nonnegative(key);
        }
        else if (opt == "--min-land" && scan) query.min_land=std::max(query.min_land,nonnegative(arg_value));
        else if (opt == "--min-hills" && scan) query.min_hills=std::max(query.min_hills,nonnegative(arg_value));
        else if (opt == "--min-mountains" && scan) query.min_mountains=std::max(query.min_mountains,nonnegative(arg_value));
        else if (opt == "--min-terrain" && scan) {
            std::string_view arg(arg_value);
            auto sep=arg.find('=');
            if (sep==arg.npos) throw std::invalid_argument("expected terrain ID=COUNT");
            int id=nonnegative(arg.substr(0,sep));
            if (id>World::deep) throw std::invalid_argument("invalid terrain ID");
            query.min_terrain[id]=std::max(query.min_terrain[id],nonnegative(arg.substr(sep+1)));
        }
        else if (opt == "--min-river-tiles" && scan)
            query.min_river_tiles=std::max(query.min_river_tiles,nonnegative(arg_value));
        else if (opt == "--min-resource" && scan) {
            std::string_view arg(arg_value);
            auto sep=arg.find('=');
            if (sep==arg.npos) throw std::invalid_argument("expected resource ID=COUNT");
            int id=nonnegative(arg.substr(0,sep)), n=nonnegative(arg.substr(sep+1));
            if (id>World::ley_line) throw std::invalid_argument("invalid resource ID");
            query.filters.push_back({"starts",[id,n](const World& w) {
                return std::count(w.resource.begin(),w.resource.end(),id)>=n;
            }});
        }
        else if (opt=="--games" && scan && !vary_game) query.games=nonnegative(arg_value);
        else if (opt=="--region" && scan) query.regions.push_back(parse_region(arg_value));
        else if (opt == "--threads" && scan) query.threads = nonnegative(arg_value);
        else if (opt == "--count" && (scan || players)) query.count = nonnegative(arg_value);
        else if (opt == "--max-distance" && scan) query.max_distance = nonnegative(arg_value);
        else if (opt == "--min-horses" && scan) query.min_horses = nonnegative(arg_value);
        else if (opt == "--min-iron" && scan) query.min_iron = nonnegative(arg_value);
        else if (opt == "--game-seed" && !players) game_seed = seed_value(arg_value);
        else if (opt == "--until" && full) until = arg_value;
        else if ((full || scan) && opt == "--world-age") query.options.world_age = nonnegative(arg_value);
        else if ((full || scan) && opt == "--temperature") query.options.temperature = nonnegative(arg_value);
        else if ((full || scan) && opt == "--sea-level") query.options.sea_level = nonnegative(arg_value);
        else if ((full || scan) && opt == "--rainfall") query.options.rainfall = nonnegative(arg_value);
        else if ((full || scan) && opt == "--resources") query.options.resources = nonnegative(arg_value);
        else if ((full || scan) && opt == "--start") { start_given=true; query.options.start = nonnegative(arg_value); }
        else if (opt == "--detail" && full) {
            std::string_view value(arg_value);
            if (value != "basic" && value != "mapdump")
                throw std::invalid_argument("expected basic or mapdump detail");
            diagnostics = value == "mapdump";
        }
        else if ((opt == "--mode" || opt == "--resource-set") && (full || scan)) {
            if (mode_given) throw std::invalid_argument("specify only one map mode");
            mode_given = true;
            std::string_view value(arg_value);
            if (opt == "--resource-set") {
                if (value == "ley-lines") value = "secret-societies";
                else if (value != "standard") throw std::invalid_argument("unknown resource set");
            }
            mode = value;
            if (mode == "standard") continue;
            constexpr std::string_view supported[] = {
                "secret-societies","apocalypse","zombies","dramatic-ages","heroes"
            };
            bool seen[std::size(supported)]{};
            for (;;) {
                auto end = value.find(',');
                auto name = value.substr(0,end);
                auto it = std::find(std::begin(supported),std::end(supported),name);
                if (it == std::end(supported)) throw std::invalid_argument("unknown map mode");
                if (seen[it-supported]) throw std::invalid_argument("duplicate map mode");
                seen[it-supported] = true;
                if (name == "secret-societies") query.resource_set = ResourceSet::secret_societies;
                if (name == "apocalypse") query.options.apocalypse = true;
                if (end == value.npos) break;
                value.remove_prefix(end+1);
            }
        }
        else if (opt == "--leader" && (full || scan || players)) {
            setup.human = arg_value;
            human_given = true;
        }
        else if (opt == "--roster" && (full || scan || players)) {
            std::string_view value(arg_value);
            if (value != "random" && value != "fixed")
                throw std::invalid_argument("expected random or fixed roster");
            setup.fixed = value == "fixed";
        }
        else throw std::invalid_argument("unknown option (see --help)");
    }

    if (query.options.script==Script::mirror && !start_given) query.options.start=1;
    if (setup.fixed && !human_given) setup.human = "lincoln";
    if (diagnostics && until != "goodies")
        throw std::invalid_argument("mapdump detail requires the final stage");
    if (scan || players) {
        query.first = seed;
        query.game_seed = game_seed;
        query.vary_game = vary_game;
        query.setup = setup;
        query.validate();
        if (players && trace_path && query.count != 1)
            throw std::invalid_argument("trace requires a single game seed");
        if (output && trace_path && std::string_view(output) == trace_path)
            throw std::invalid_argument("output and trace need separate paths");
        NewFile file(output);
        auto write = [&](std::string_view row) {
            if (output) file.write(row);
            else if (!(std::cout << row)) throw std::runtime_error("failed writing CSV");
        };
        if (players) {
            FileTrace trace(trace_path);
            for (auto g = seed; g < seed+query.count; ++g) {
                Random rng(static_cast<std::uint32_t>(g),Stream::game,trace_path ? &trace : nullptr);
                auto roster = resolve_players(rng,setup,query.options.size);
                std::ostringstream row;
                row << "{\"game_seed\":" << g;
                write_players(row,roster);
                row << ",\"game_calls\":" << rng.calls() << ",\"game_state\":" << rng.state() << "}\n";
                write(row.view());
            }
            if (output) file.close();
            if (trace_path) trace.file.close();
            return 0;
        }
        write("map_seed,game_seed,leader,start,x,y,distance,horses,iron\n");
        auto stats=scan_seeds(query,[&](const Hit& hit) {
            std::ostringstream row;
            row << hit.seed << ',' << hit.game_seed << ',' << leader_name(hit.human) << ','
                << hit.start << ',' << hit.start%profile(query.options.size).width << ',' << hit.start/profile(query.options.size).width << ','
                << hit.distance << ',' << hit.horses << ',' << hit.iron << '\n';
            write(row.view());
        });
        if (!stats.fallback.empty()) std::cerr << "GPU fallback to CPU: " << stats.fallback << '\n';
        if (show_stats) {
            std::cerr << "inputs=" << query.count << " matched=" << stats.matched << " gpu_maps=" << stats.gpu_maps;
            if (query.games>1)
                std::cerr << " pairs=" << std::int64_t(query.count)*query.games
                          << " games_evaluated=" << stats.games_evaluated
                          << " pool_rejected=" << stats.pool_rejected;
            if (stats.gpu_region_rejected) std::cerr << " gpu_region_rejected=" << stats.gpu_region_rejected;
            if (stats.terrain_maps) std::cerr << " terrain_maps=" << stats.terrain_maps
                << " gpu_rejected=" << stats.gpu_rejected << " upload_bytes=" << stats.upload_bytes
                << " readback_bytes=" << stats.readback_bytes;
            if (stats.device_maps) std::cerr << " device_maps=" << stats.device_maps;
            if (query.gpu_rivers() || query.gpu_candidates() || stats.device_maps)
                std::cerr << " river_maps=" << stats.river_maps << " candidate_maps=" << stats.candidate_maps
                          << " river_rejected=" << stats.river_rejected << " candidate_rejected=" << stats.candidate_rejected
                          << " post_upload=" << stats.post_upload << " post_readback=" << stats.post_readback;
            if (query.fused() || stats.device_maps)
                std::cerr << " feature_maps=" << stats.feature_maps << " placement_maps=" << stats.placement_maps
                          << " placement_rejected=" << stats.placement_rejected;
            for (std::size_t i=0;i<stats.rejected.size();++i)
                if (stats.rejected[i]) std::cerr << " rejected_" << World::stages[i] << '=' << stats.rejected[i];
            std::cerr << '\n';
        }
        if (output) file.close();
        return 0;
    }
    if (output && trace_path && std::string_view(output) == trace_path)
        throw std::invalid_argument("output and trace need separate paths");
    if (full && std::find(std::begin(World::stages),std::end(World::stages),until) == std::end(World::stages))
        throw std::invalid_argument("unknown stage (see --help)");
    FileTrace trace(trace_path);
    auto map = static_cast<std::uint32_t>(seed), game = static_cast<std::uint32_t>(game_seed);
    Trace* log = trace_path ? &trace : nullptr;
    std::string data;
    if (full) {
        data = map_json(World::generate(map,game,setup,until,log,query.resource_set,query.options),
                        seed,game_seed,diagnostics,mode);
    } else {
        LakesPrefix lakes(map,game,log,query.options);
        lakes.finish();
        data = report(seed,game_seed,lakes);
    }
    if (trace_path) trace.file.close();
    if (output) {
        NewFile file(output);
        file.write(data);
        file.close();
    } else {
        std::cout << data;
        if (!std::cout) throw std::runtime_error("failed writing JSON");
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << "civseed: " << e.what() << '\n';
    return 1;
}

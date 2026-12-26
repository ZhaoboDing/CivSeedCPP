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
                     "       civseed scan MAP_SEED --count N [--threads N] [--game-seed N]\n"
                     "       civseed scan-games MAP_SEED --game-seed FIRST --count N [--threads N]\n"
                     "                    [--max-distance D] [--min-horses N] [--min-iron N]\n"
                     "Options: [--out NEW_FILE] [--trace NEW_TSV (except scan)]\n"
                     "Roster: [--leader random|victoria|lincoln|LEADER_*] [--roster random|fixed]\n"
                     "Maps and scans: --mode standard (default) or comma-separated modes:\n"
                     "    secret-societies,apocalypse,zombies,dramatic-ages,heroes\n"
                     "Legacy spelling: --resource-set standard|ley-lines\n"
                     "Final maps: [--detail basic|mapdump] (basic by default)\n"
                     "Both scans emit CSV for Paititi. scan-games varies the game seed on one map.\n"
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
    bool diagnostics = false;
    bool mode_given = false;
    std::string_view mode = "standard";
    bool start_given = false;
    const char *output = nullptr, *trace_path = nullptr;
    for (int i = 3; i < argc; i += 2) {
        if (i+1 == argc) throw std::invalid_argument("missing option value");
        std::string_view opt(argv[i]);
        if (opt == "--size") query.options.size = parse_size(argv[i+1]);
        else if ((generate || scan) && opt == "--map") query.options.script = parse_script(argv[i+1]);
        else if ((full || scan || players) && opt == "--players") setup.majors = nonnegative(argv[i+1]);
        else if ((full || scan || players) && opt == "--city-states") setup.minors = nonnegative(argv[i+1]);
        else if (opt == "--out") output = argv[i+1];
        else if (opt == "--trace" && !scan) trace_path = argv[i+1];
        else if (opt == "--threads" && scan) query.threads = nonnegative(argv[i+1]);
        else if (opt == "--count" && (scan || players)) query.count = nonnegative(argv[i+1]);
        else if (opt == "--max-distance" && scan) query.max_distance = nonnegative(argv[i+1]);
        else if (opt == "--min-horses" && scan) query.min_horses = nonnegative(argv[i+1]);
        else if (opt == "--min-iron" && scan) query.min_iron = nonnegative(argv[i+1]);
        else if (opt == "--game-seed" && !players) game_seed = seed_value(argv[i+1]);
        else if (opt == "--until" && full) until = argv[i+1];
        else if ((full || scan) && opt == "--world-age") query.options.world_age = nonnegative(argv[i+1]);
        else if ((full || scan) && opt == "--temperature") query.options.temperature = nonnegative(argv[i+1]);
        else if ((full || scan) && opt == "--sea-level") query.options.sea_level = nonnegative(argv[i+1]);
        else if ((full || scan) && opt == "--rainfall") query.options.rainfall = nonnegative(argv[i+1]);
        else if ((full || scan) && opt == "--resources") query.options.resources = nonnegative(argv[i+1]);
        else if ((full || scan) && opt == "--start") { start_given=true; query.options.start = nonnegative(argv[i+1]); }
        else if (opt == "--detail" && full) {
            std::string_view value(argv[i+1]);
            if (value != "basic" && value != "mapdump")
                throw std::invalid_argument("expected basic or mapdump detail");
            diagnostics = value == "mapdump";
        }
        else if ((opt == "--mode" || opt == "--resource-set") && (full || scan)) {
            if (mode_given) throw std::invalid_argument("specify only one map mode");
            mode_given = true;
            std::string_view value(argv[i+1]);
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
            setup.human = argv[i+1];
            human_given = true;
        }
        else if (opt == "--roster" && (full || scan || players)) {
            std::string_view value(argv[i+1]);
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
        scan_paititi(query,[&](const Hit& hit) {
            std::ostringstream row;
            row << hit.seed << ',' << hit.game_seed << ',' << leader_name(hit.human) << ','
                << hit.start << ',' << hit.start%profile(query.options.size).width << ',' << hit.start/profile(query.options.size).width << ','
                << hit.distance << ',' << hit.horses << ',' << hit.iron << '\n';
            write(row.view());
        });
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

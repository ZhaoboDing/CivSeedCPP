#include "civseed/world.hpp"
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

using namespace civseed;

namespace {
std::uint64_t digest(const World& w, bool live) {
    std::uint64_t value = 14695981039346656037ull;
    auto mix = [&](std::uint32_t word) { value = (value ^ word)*1099511628211ull; };
    if (!live) mix(std::uint32_t(w.rng.map.calls()));
    for (auto g : {&w.terrain,&w.area,&w.continent,&w.feature,
                   &w.river[0],&w.river[1],&w.river[2],&w.flow[0],&w.flow[1],&w.flow[2],
                   &w.cliff[0],&w.cliff[1],&w.cliff[2],&w.lowland,&w.resource,
                   &w.resource_count,&w.improvement}) {
        if (int(g->size())!=w.N) throw std::runtime_error("grid shape mismatch");
        for (int x : *g) mix(x);
    }
    for (std::size_t i=0;i<w.starts.size();++i) if (w.starts[i]>=0) {
        if (w.starts[i]>=w.N) throw std::runtime_error("invalid start");
        mix(std::uint32_t(i));
        mix(w.starts[i]);
    }
    if (live) {
        // Additional MapDump fields, followed by the full randomized slot list.
        Grid starts(w.N,0);
        for (int i : w.starts) if (i>=0) starts[i]=1;
        for (int i=0;i<w.N;++i) {
            mix(w.river_crossings(i));
            mix(w.impassable(i));
            mix(w.plot_fertility(i));
            mix(w.is_hill(i));
            mix(w.is_mountain(i));
            mix(w.water(i));
            mix(w.lake(i));
            mix(w.wonder(w.feature[i]));
            mix(w.coastal(i));
            mix(starts[i]);
        }
        auto text = [&](std::string_view s) {
            for (unsigned char c : s) mix(c);
            mix(0);
        };
        unsigned slot=0;
        for (auto list : {&w.players.majors,&w.players.minors}) {
            for (const auto& p : *list) {
                mix(slot++);
                text(p.civ);
                text(p.leader);
            }
        }
        for (const auto& p : w.players.hidden) {
            mix(slot++);
            text(p.civ);
        }
    }
    return value;
}
}

int main(int argc, char** argv) try {
    bool live = argc==3 && std::string_view(argv[2])=="--live";
    if (!live && argc!=2) throw std::invalid_argument("expected a reference digest file");
    std::ifstream in(argv[1]);
    if (!in) throw std::runtime_error("cannot read reference digests");
    std::string script, size;
    std::uint64_t expected;
    std::set<std::pair<Script,MapSize>> seen;
    int mismatches=0;
    std::set<std::uint32_t> seeds;
    while (in>>script) {
        std::uint32_t seed=12345;
        if (!(in>>size) || (live && !(in>>std::dec>>seed)) || !(in>>std::hex>>expected))
            throw std::runtime_error("malformed profile");
        MapOptions cfg;
        cfg.size=parse_size(size);
        cfg.script=parse_script(script);
        if (cfg.script==Script::mirror) cfg.start=live ? 1 : 2;
        if (live && !seeds.insert(seed).second) throw std::runtime_error("duplicate map seed");
        if (!seen.emplace(cfg.script,cfg.size).second && !(live && cfg.script==Script::mirror))
            throw std::runtime_error("duplicate profile");
        auto w=World::generate(seed,seed-1,PlayerSetup{},"goodies",nullptr,ResourceSet::secret_societies,cfg);
        auto actual=digest(w,live);
        if (actual!=expected) {
            std::cerr<<script<<' '<<size<<" seed "<<std::dec<<seed<<" expected "<<std::hex<<expected<<" got "<<actual<<'\n';
            ++mismatches;
        }
    }
    if (!in.eof() || seen.size()!=(scripts.size()-1)*sizes.size()+1)
        throw std::runtime_error("incomplete reference matrix");
    if (live && seeds.size()!=seen.size()+1) throw std::runtime_error("expected two mirrored checks");
    std::cout<<seen.size()<<" profiles, "<<mismatches<<" differences\n";
    return mismatches ? 1 : 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}

#include "civseed/scan.hpp"
#include <atomic>
#include <future>
#include <optional>
#include <stdexcept>

namespace civseed {
namespace {
Grid paititi(const World& world) {
    Grid tiles;
    for (int i = 0; i < world.N; ++i)
        if (world.feature[i] == World::paititi) tiles.push_back(i);
    return tiles;
}

std::optional<Hit> evaluate(const Search& q, std::int64_t value, const World* saved) {
    auto seed = saved ? q.first : value;
    auto game = saved ? value : q.game_seed;
    auto world = saved ? *saved : World::generate(static_cast<std::uint32_t>(seed),
                        static_cast<std::uint32_t>(game),q.setup,"wonders",nullptr,q.resource_set,q.options);
    if (saved) world.reroll(static_cast<std::uint32_t>(game),q.setup);
    auto tiles = paititi(world);
    if (tiles.empty()) return std::nullopt;

    // Legendary starts may add or remove resources. Only apply resource filters afterwards.
    world.run_until();
    int start = world.starts[0];
    if (start < 0) return std::nullopt;
    Hit hit{seed,game,world.players.majors[0],start,world.N,0,0};
    std::vector<bool> seen(world.N);
    for (int i : tiles) {
        hit.distance = std::min(hit.distance,world.distance(i,start));
        for (int j : world.neighbors(i)) {
            if (j < 0 || seen[j] || world.feature[j] == World::paititi) continue;
            seen[j] = true;
            hit.horses += world.resource[j] == 42;
            hit.iron += world.resource[j] == 43;
        }
    }
    if (hit.distance > q.max_distance || hit.horses < q.min_horses || hit.iron < q.min_iron)
        return std::nullopt;
    return hit;
}
} // namespace

void Search::validate() const {
    setup.validate(options);
    if (count < 1 || first < INT32_MIN || first > UINT32_MAX ||
        game_seed < INT32_MIN || game_seed > UINT32_MAX ||
        (vary_game ? game_seed : first) + count - 1 > UINT32_MAX)
        throw std::invalid_argument("expected a positive count within the seed range");
    if (vary_game && setup.fixed) throw std::invalid_argument("scan-games requires a random roster");
    if (threads < 1 || threads > 256 || max_distance < 0 || min_horses < 0 || min_iron < 0)
        throw std::invalid_argument("expected 1..256 threads and nonnegative filters");
}

void scan_paititi(const Search& q, const std::function<void(const Hit&)>& emit) {
    q.validate();
    std::optional<World> saved;
    if (q.vary_game) {
        saved = World::generate(static_cast<std::uint32_t>(q.first),
                                static_cast<std::uint32_t>(q.game_seed),q.setup,"wonders",nullptr,q.resource_set,q.options);
        if (paititi(*saved).empty()) return;
        saved->run_until("resources");
    }
    const auto begin = q.vary_game ? q.game_seed : q.first;
    // Limit pending results even when enumerating millions of seeds.
    for (std::int64_t first = begin; first < begin + q.count; ) {
        int size = static_cast<int>(std::min<std::int64_t>(q.threads * 64, begin + q.count - first));
        std::vector<std::optional<Hit>> results(size);
        std::atomic<int> next{0};
        auto worker = [&] {
            for (;;) {
                int index = next.fetch_add(1,std::memory_order_relaxed);
                if (index >= size) return;
                results[index] = evaluate(q,first+index,saved ? &*saved : nullptr);
            }
        };
        std::vector<std::future<void>> jobs;
        for (int i = 1; i < std::min(q.threads,size); ++i)
            jobs.push_back(std::async(std::launch::async,worker));
        worker();
        for (auto& job : jobs) job.get();
        for (const auto& result : results) if (result) emit(*result);
        first += size;
    }
}

} // namespace civseed

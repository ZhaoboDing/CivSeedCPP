#include "civseed/players.hpp"
#include <algorithm>
#include <stdexcept>

namespace civseed {
namespace {
struct Alias { std::string_view a,b; };
#include "player_data.inc"

Player named(std::string_view name) {
    if (name == "victoria") name = "LEADER_VICTORIA_ALT";
    if (name == "lincoln") name = "LEADER_ABRAHAM_LINCOLN";
    for (const auto& p : majors) if (p.leader == name) return p;
    throw std::invalid_argument("unknown leader: "+std::string(name));
}

bool eligible(Player candidate, std::span<const Player> selected) {
    for (Player p : selected) {
        if (candidate.civ == p.civ || candidate.leader == p.leader) return false;
        for (const auto& [a,b] : aliases)
            if ((candidate.leader == a && p.leader == b) ||
                (candidate.leader == b && p.leader == a)) return false;
    }
    return true;
}

Player pick(Random& game, std::span<const Player> selected) {
    // Compress eligible combinations into contiguous civilization groups. Never
    // weight a civilization by the number of leaders it happens to have.
    std::array<Player,std::size(majors)> pool{};
    std::array<int,std::size(majors)+1> offsets{};
    int n = 0, groups = 0;
    for (Player p : majors) if (eligible(p,selected)) {
        if (!n || pool[n-1].civ != p.civ) offsets[groups++] = n;
        pool[n++] = p;
    }
    if (!groups) throw std::logic_error("no eligible civilization");
    offsets[groups] = n;
    int group = game.get(groups,"Choose random civilization");
    int count = offsets[group+1]-offsets[group];
    return pool[offsets[group]+game.get(count,"Choose random civilization/leader combo")];
}

auto shuffle_states(Random& game) {
    auto pool = std::to_array(minors);
    for (std::size_t i = 0; i < pool.size(); ++i) {
        auto j = i + game.get(pool.size()-i,"Unknown");
        std::swap(pool[i],pool[j]);
    }
    return pool;
}
} // namespace

std::span<const Bias> start_biases() { return biases; }

Roster resolve_players(Random& game, const PlayerSetup& setup) {
    Roster result;
    result.fixed = setup.fixed;
    if (setup.fixed) {
        Player human = named(setup.human);
        if (human != named("lincoln") && human != named("victoria"))
            throw std::invalid_argument("fixed roster requires lincoln or victoria");
        result.majors = {human,named("LEADER_ALEXANDER"),named("LEADER_AMANITORE"),named("LEADER_AMBIORIX")};
        auto sorted = std::to_array(minors);
        std::sort(sorted.begin(),sorted.end(),[](auto a,auto b){return a.civ < b.civ;});
        std::copy_n(sorted.begin(),result.minors.size(),result.minors.begin());
        return result;
    }
    game.set_stage("leaders");
    for (std::size_t i = 0; i < result.majors.size(); ++i) {
        if (!i && setup.human != "random") result.majors[i] = named(setup.human);
        else result.majors[i] = pick(game,std::span(result.majors).first(i));
    }
    // The initial shuffle fills pre-existing random slots (none for Lakes).
    // Resolving CITY_STATE_COUNT independently shuffles the original pool again.
    game.set_stage("random-city-states");
    shuffle_states(game);
    game.set_stage("city-state-count");
    auto order = shuffle_states(game);
    static_assert(std::size(minors) == result.minors.size()+result.hidden.size());
    std::copy_n(order.begin(),result.minors.size(),result.minors.begin());
    std::copy(order.begin()+result.minors.size(),order.end(),result.hidden.begin());
    return result;
}
} // namespace civseed

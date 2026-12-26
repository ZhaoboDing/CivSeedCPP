#pragma once
#include "random.hpp"
#include "profile.hpp"
#include <vector>
#include <array>
#include <span>
#include <string>

namespace civseed {
enum class Leader { lincoln, victoria }; // Legacy fixed test profiles.
struct PlayerSetup {
    // "random", "lincoln", "victoria" or the exact LEADER_* key.
    std::string human = "random";
    bool fixed = false;
    int majors = -1, minors = -1;
    void validate(MapSize size) const;
    void validate(const MapOptions& options) const {
        options.validate();
        validate(options.size);
        if (options.script==Script::mirror && (majors>4 || minors>6))
            throw std::invalid_argument("mirror supports up to four players and six city-states");
    }
    static PlayerSetup legacy(Leader leader) {
        return {leader == Leader::victoria ? "victoria" : "lincoln",true};
    }
};

struct Player {
    std::string_view civ, leader;
    bool operator==(const Player&) const = default;
};

struct Roster {
    std::vector<Player> majors;
    std::vector<Player> minors;
    // Remaining definitions, assigned after the active slots.
    std::vector<Player> hidden;
    bool fixed = false;
    bool operator==(const Roster&) const = default;
};

enum class BiasKind { resource, feature, terrain, river };
struct Bias {
    std::string_view civ;
    int tier;
    BiasKind kind;
    int index;
};

std::span<const Bias> start_biases();
Roster resolve_players(Random& game, const PlayerSetup& setup = {}, MapSize size = MapSize::tiny);
} // namespace civseed

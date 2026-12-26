#pragma once
#include "random.hpp"
#include <array>
#include <span>
#include <string>

namespace civseed {
enum class Leader { lincoln, victoria }; // Legacy fixed test profiles.
struct PlayerSetup {
    // "random", "lincoln", "victoria" or the exact LEADER_* key.
    std::string human = "random";
    bool fixed = false;
    static PlayerSetup legacy(Leader leader) {
        return {leader == Leader::victoria ? "victoria" : "lincoln",true};
    }
};

struct Player {
    std::string_view civ, leader;
    bool operator==(const Player&) const = default;
};

struct Roster {
    std::array<Player,4> majors{};
    std::array<Player,6> minors{};
    // Remaining definitions, assigned to inactive slots 10..51.
    std::array<Player,42> hidden{};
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
Roster resolve_players(Random& game, const PlayerSetup& setup = {});
} // namespace civseed

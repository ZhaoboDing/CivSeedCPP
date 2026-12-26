"""Emit portable test digests only from validated first-turn Secret Societies MapDump v3 data."""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_mapdump import MAP_OPTIONS, SIZES, profile, reference, require

GRIDS = ("terrain area continent feature river_w river_nw river_ne river_w_flow river_nw_flow "
         "river_ne_flow cliff_w cliff_nw cliff_ne coastal_lowland resource resource_count improvement").split()
DERIVED = "riverCross impass fert hills mountain water lake naturalWonder coastalLand".split()


def digest(capture):
    data, mode = reference(capture, direct_setup=True)
    meta = capture["meta"]
    script, size, width, height = profile(meta)
    require(mode == "secret-societies", "wrong mode")
    require(meta["game_seed"] == meta["map_seed"]-1, "wrong game seed")
    n = list(SIZES).index(size)+1
    require(len(data["majors"]) == 2*n and len(data["minors"]) == 3*n, "wrong player counts")
    g = capture["gameplay"]
    opts = [g["kv"]["MAPCFG."+k]["value"] for k in MAP_OPTIONS]
    require(opts == [1,3,1 if script == "Mirror.lua" else 3,2,2,2], "wrong options")
    value = 14695981039346656037

    def mix(word):
        nonlocal value
        value = ((value ^ (word & 0xffffffff))*1099511628211) & 0xffffffffffffffff

    def text(s):
        for c in s.encode("ascii"):
            mix(c)
        mix(0)

    for field in GRIDS:
        for tile in data[field]:
            mix(tile)
    for player, tile in data["starts"]:
        mix(player)
        mix(tile)
    for i in range(width*height):
        for field in DERIVED:
            mix(data[field][i])
        mix(g["plots_by_column"]["startplot"][i])
    for group in ("majors","minors"):
        for slot, player in zip(data["ids"][group], data[group]):
            mix(slot)
            text(player["civ"])
            text(player["leader"])
    for player in data["hidden_city_state_slots"]:
        mix(player["id"])
        text(player["civ"])
    return script, size, meta["map_seed"], f"{value:016x}"


def pre_draw(log):
    """Read the most recent setup per seed, before the game fills random slots."""
    setups = {}
    with log.open(encoding="utf-8-sig", errors="replace") as stream:
        for line in stream:
            if line.strip() == "Pre-resolved Configuration":
                row = json.loads(next(stream))
                seed = row["MAP_ROOT"]["value"]["RANDOM_SEED"]["value"]
                setups[seed] = row
    return setups


def validate_setup(cap, row):
    meta = cap["meta"]
    players = cap["gameplay"]["players_alive"]
    game, world = row["GAME_ROOT"]["value"], row["MAP_ROOT"]["value"]
    require(game["GAME_SYNC_RANDOM_SEED"]["value"] == meta["game_seed"], "wrong game seed")
    require(game["CITY_STATE_COUNT"]["value"] == len(players["MINOR"]), "wrong minor count")
    require(game["GAMEMODE_SECRETSOCIETIES"]["value"] is True, "Secret Societies disabled")
    require(world["MAP_SCRIPT"]["value"] == meta["script"], "wrong script")
    require(world["MAP_SIZE"]["value"] == cap["gameplay"]["kv"]["MAPCFG.MAP_SIZE"]["value"],
            "wrong size")
    pool = row["PLAYER_0"]["value"]["LEADER_VALUES"]["value"]
    require(len(set(pool.split(","))) == 79, "expected 76 leaders and 3 random options")
    for i in range(len(players["MAJOR"])):
        slot = row[f"PLAYER_{i}"]["value"]
        require(slot["SLOT_STATUS"]["value"] == (3 if i == 0 else 1), f"wrong slot type {i}")
        require(not slot["LEADER_TYPE_NAME"]["value"] and
                slot.get("LEADER_VALUES", {}).get("value") == pool, f"wrong random pool in slot {i}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--config-log", type=Path, help="check GameCoreAppConfig.log before random draws")
    args = parser.parse_args()
    setups = pre_draw(args.config_log) if args.config_log else None
    rows = []
    for path in args.directory.rglob("capture.json"):
        cap = json.loads(path.read_text(encoding="utf-8"))
        try:
            if setups is not None:
                validate_setup(cap, setups[cap["meta"]["map_seed"]])
            rows.append(digest(cap))
        except (KeyError, ValueError) as error:
            raise ValueError(f"{path}: {error}") from error
    expected = [tuple(line.split()[:2]) for line in
                Path(__file__).with_name("profiles.txt").read_text(encoding="ascii").splitlines()]
    require(sorted(row[:2] for row in rows) == sorted(expected+[("Mirror.lua","tiny")]),
            "expected the complete map matrix and one more mirrored start")
    for row in sorted(rows, key=lambda row: (expected.index(row[:2]), row[2])):
        print(*row)


if __name__ == "__main__":
    main()

"""Check first-turn MapDump v3 captures against the standalone generator."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

SIZES = dict(duel=(44,26), tiny=(60,38), small=(74,46), standard=(84,54), large=(96,60), huge=(106,66))
SCRIPTS = {line.split()[0].lower(): line.split()[0] for line in
           Path(__file__).with_name("profiles.txt").read_text(encoding="ascii").splitlines()}


def profile(meta):
    script = meta["script_spec"]
    size = meta["map_size_type"]
    require(script.startswith("XP2:") and size.startswith("MAPSIZE_"), "expected XP2 profile")
    script = SCRIPTS[script[4:].lower()]
    size = size[8:].lower()
    width, height = SIZES[size]
    return script, size, width, height

# C++ key -> MapDump column. Check raw area IDs, empty counts and absent flows too.
COLUMNS = {
    "terrain": "terrain", "area": "areaid", "continent": "continent", "feature": "feature",
    "river_w": "wRiver", "river_nw": "nwRiver", "river_ne": "neRiver",
    "river_w_flow": "eFlow", "river_nw_flow": "seFlow", "river_ne_flow": "swFlow",
    "cliff_w": "wCliff", "cliff_nw": "nwCliff", "cliff_ne": "neCliff",
    "resource": "resource", "resource_count": "rescount", "improvement": "improvement",
}
for name in "riverCross impass fert hills mountain water lake naturalWonder coastalLand".split():
    COLUMNS[name] = name
# Numeric identifiers are meaningful only with the same index -> type mapping.
TABLES = ("Terrains", "Continents", "Resources", "Features", "Improvements")
TABLE_HASH = {
    "apocalypse,secret-societies": "b9630c280b4b0843f9197866d3b6cc4142b0619baa8fd4de56f34e22518f3776",
    "dramatic-ages,heroes": "9ee8157b82e3225beee39e68b7069e1e9b0281f8248183bf49277be82e633590",
    "dramatic-ages,zombies": "5290c7b6fbcb94a3156ceec4ae3f7b98c45c1b1ff9a925c6e57a13423a1dda6b",
    "standard": "9ee8157b82e3225beee39e68b7069e1e9b0281f8248183bf49277be82e633590",
    "secret-societies": "5f20db1ecbdaaef811ba75eb8187539d6e89ab800a770a3cc826f25b95f9cc9e",
    "apocalypse,zombies": "90724237883bf0a5ee51a0e773248353ca95b5f8867df92dc79386200f80602e",
}
MODES = {"APOCALYPSE":"apocalypse", "TOWERDEFENSE":"zombies", "DRAMATICAGES":"dramatic-ages",
         "HEROES":"heroes", "SECRETSOCIETIES":"secret-societies"}
MAP_OPTIONS = ("world_age","resources","start","temperature","rainfall","sea_level")
SECRET = "GAMEMODE_SECRETSOCIETIES"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def lowlands(columns, ui, width, height):
    rows = ui["other"]["LOWLAND"]
    require(len(rows) == height, "incomplete UI lowland grid")
    values = []
    for y, (index, row) in enumerate(rows):
        parts = row.split(",")
        require(index == str(y) and len(parts) == width, f"invalid lowland row {y}")
        require(all(part in ("-1","0","1","2") for part in parts), f"invalid UI lowland at row {y}")
        values.extend(map(int, parts))
    for i, level in enumerate(columns["coastal_lowland"]):
        require(type(level) is int and level == values[i],
                f"lowland ({i%width},{i//width}) gameplay={level} ui={values[i]}")
    return values


def reference(cap, allow_legacy=False, direct_setup=False):
    meta, g = cap["meta"], cap["gameplay"]
    require(cap["format"] == "v3" and meta["map_source_ctx"] == "gameplay", "expected gameplay v3")
    complete = {b["ctx"] for b in meta["blocks_seen"]
                if b["status"] == "complete" and b["blk"] in meta["blocks_used"]}
    require({"gameplay", "ui", "loaddigest"} <= complete, "incomplete capture")
    digest = meta["load_vs_dump"]
    require(digest["feature_checksum_equal"] and digest["resource_checksum_equal"]
            and not digest["watched_plots_changed"], "map changed between load and dump")
    for section in (g, cap["ui"]):
        require(not section["errors"], f"MapDump errors: {section['errors']}")
        header = section["header"]
        for key in ("sid", "map_seed", "game_seed", "turn", "start_turn"):
            require(header[key] == meta[key], f"inconsistent {key}")
    require(meta["turn"] == meta["start_turn"] == 1, "expected first turn")
    script, size_name, width, height = profile(meta)
    tile_count = width * height
    wrap = int(script not in ("InlandSea.lua", "Tilted_Axis.lua"))
    majors = len(g["players_alive"]["MAJOR"])
    minors = g["kv"]["GAMECFG.CITY_STATE_COUNT"]["value"]
    require(majors >= 2 and type(minors) is int and minors >= 0, "invalid roster counts")
    for key, value in dict(width=width, height=height, plot_count=tile_count, wrap_x=wrap, wrap_y=0).items():
        require(meta["grid"][key] == g["grid"][key] == value, f"wrong grid {key}")
    ui = cap["ui"]
    require(meta["script"].replace("\\","/").split("/")[-1].lower() == script.lower(),
            "script name disagrees with profile")
    require(g["grid"]["map_size_type"] == "MAPSIZE_"+size_name.upper(), "wrong map size")
    for key in ("MAP_SCRIPT", "MAP_SIZE", "RANDOM_SEED"):
        require(g["kv"]["MAPCFG."+key]["value"] == ui["params"]["Map."+key]["value"],
                f"gameplay/UI {key} differs")
    for key in ("CITY_STATE_COUNT", "GAME_SYNC_RANDOM_SEED"):
        require(g["kv"]["GAMECFG."+key]["value"] == ui["params"]["Game."+key]["value"],
                f"gameplay/UI {key} differs")
    secret = ui["params"]["Game."+SECRET]["value"]
    require(type(secret) is bool, "missing secret societies setting")
    enabled = set()
    for key, param in ui["params"].items():
        if key.startswith("Game.GAMEMODE_"):
            require(type(param["value"]) is bool, f"invalid mode {key}")
            if param["value"]:
                enabled.add(key[len("Game.GAMEMODE_"):])
    require(enabled <= MODES.keys(), f"unsupported modes {enabled - MODES.keys()}")
    mode = ",".join(sorted(MODES[k] for k in enabled)) or "standard"
    names = g["kv"]["GAMECFG.GAMEMODES_ENABLED_NAMES"]["value"]
    # The built-in Play Now setup omits the Advanced Setup display string.
    # Check the gameplay secret flag and Apocalypse feature against the UI.
    # The exact mode-specific GameInfo fingerprint is still required below.
    if direct_setup and names is None:
        require(enabled in ({"SECRETSOCIETIES"}, {"APOCALYPSE", "SECRETSOCIETIES"})
                and g["kv"]["GAMECFG."+SECRET]["value"] is True
                and ("FEATURE_COMET_LAKE" in g["gameinfo"]["Features"].values()) == ("APOCALYPSE" in enabled),
                "expected direct Secret Societies setup")
    else:
        listed = json.loads(names) if names is not None else []
        require(sorted(list(obj) for obj in listed) == sorted([f"LOC_GAMEMODE_{k}_NAME"] for k in enabled),
                "gameplay/UI mode lists differ")
    extended = ("GAMECFG."+SECRET in g["kv"] or "coastal_lowland" in g["plots_by_column"]
                or "LOWLAND" in ui["other"])
    if extended:
        require(g["kv"]["GAMECFG."+SECRET]["value"] is secret, "gameplay/UI modes differ")
    else:
        require(allow_legacy and not secret, "missing lowlands (old standard v3 needs --allow-legacy)")
    options = {
        "MAPCFG.RANDOM_SEED": meta["map_seed"], "GAMECFG.GAME_SYNC_RANDOM_SEED": meta["game_seed"],
        "GAMECFG.RULESET": "RULESET_EXPANSION_2", "MAPCFG.MAP_SCRIPT": meta["script"],
        "GAMECFG.NO_DUPLICATE_LEADERS": True, "GAMECFG.NO_DUPLICATE_CIVILIZATIONS": True,
        "GAMECFG.GAME_NO_BARBARIANS": False, "GAMECFG.GAME_NO_GOODY_HUTS": False,
        "GAMECFG.EXCLUDE_NATURAL_WONDERS": None,
        "GAMECFG.EXCLUDE_CITY_STATES": None, "GAMECFG.LEADER_POOL_1": None, "GAMECFG.LEADER_POOL_2": None,
        "API.Locale.GetCurrentLanguage": "zh_Hans_CN",
    }
    for name in MAP_OPTIONS:
        value = g["kv"]["MAPCFG."+name]["value"]
        require(type(value) is int and 1 <= value <= (3 if name == "start" else 4),
                f"invalid {name}={value}")
        require(ui["params"]["Map."+name]["value"] == value, f"gameplay/UI {name} differs")
    for key, value in options.items():
        got = g["kv"][key]["value"]
        require(got == value, f"{key}={got!r}, expected {value!r}")
    require(g["kv"]["GAMECFG.GAME_START_ERA"]["resolved"] == "Eras:ERA_ANCIENT", "wrong era")
    require(g["kv"]["GAMECFG.GAME_SPEED_TYPE"]["resolved"] == "GameSpeeds:GAMESPEED_STANDARD",
            "wrong game speed")
    tables = {k: g["gameinfo"][k] for k in TABLES}
    require(mode in TABLE_HASH, f"no verified GameInfo reference for {mode}")
    require(hashlib.sha256(json.dumps(tables,sort_keys=True).encode()).hexdigest() == TABLE_HASH[mode],
            f"GameInfo indices differ from XP2 {mode}")
    columns = g["plots_by_column"]
    for key, values in columns.items():
        require(len(values) == tile_count, f"{key} length {len(values)} != {tile_count}")
    for i in range(tile_count):
        require((columns["i"][i], columns["x"][i], columns["y"][i]) == (i, i%width, i//width),
                f"misordered plot {i}")
    require(all(owner == -1 for owner in columns["owner"]), "expected unclaimed initial map")
    require(g["fert_available"], "missing plot fertility")
    data = {key: columns[col] for key,col in COLUMNS.items()}
    if extended:
        data["coastal_lowland"] = lowlands(columns, cap["ui"], width, height)
    slots = {s["id"]: s for s in g["slots"]}
    data["ids"], data["starts"] = {}, []
    for name, kind, size in (("majors","MAJOR",majors), ("minors","MINOR",minors)):
        rows = sorted(g["players_alive"][kind], key=lambda r:r["pos"])
        require(len(rows) == size, f"wrong {kind} count")
        data[name] = [{"civ": r["civ"], "leader": r["leader"]} for r in rows]
        data["ids"][name] = [r["id"] for r in rows]
        for row in rows:
            pid, plot = row["id"], row["start_plot"]
            slot = slots[pid]
            require(slot["team"] == pid and slot["human"] == int(pid == 0), f"unsupported slot {pid}")
            require(0 <= plot < tile_count and (slot["startPlot"],slot["startX"],slot["startY"]) ==
                    (plot,plot%width,plot//width), f"inconsistent start for slot {pid}")
            data["starts"].append([pid,plot])
    data["starts"].sort()
    data["hidden_city_state_slots"] = [{"civ":slots[i]["civ"],"id":i} for i in range(majors+minors,majors+48)]
    return data, mode


def check(path, cli, leader, show_digest, allow_legacy, direct_setup=False):
    cap = json.loads(path.read_text(encoding="utf-8"))
    ref, mode = reference(cap, allow_legacy, direct_setup)
    grids = list(COLUMNS)
    if "coastal_lowland" in ref:
        grids.append("coastal_lowland")
        print("lowlands 0/1/2", [ref["coastal_lowland"].count(v) for v in range(3)],
              "ley lines", ref["resource"].count(54))
    else:
        print("Legacy v3: no lowland coverage")
    m = cap["meta"]
    script, size, width, height = profile(m)
    tile_count = width * height
    print(m["sid"], script, size, mode, "leader option", leader)
    # The offline test projects the same keys in this order. Never hash CLI data as the oracle.
    if show_digest:
        fields = "".join(json.dumps(v,sort_keys=True,separators=(",",":")) for v in ref.values())
        print("reference SHA256", hashlib.sha256(fields.encode()).hexdigest())
    cfg = {k:cap["gameplay"]["kv"]["MAPCFG."+k]["value"] for k in MAP_OPTIONS}
    flags = [arg for k,v in cfg.items() for arg in ("--"+k.replace("_","-"),str(v))]
    print(" ".join(flags))
    out = json.loads(subprocess.check_output([cli,"generate",str(m["map_seed"]),
                                             "--map",script,"--size",size,
                                             "--players",str(len(ref["majors"])),
                                             "--city-states",str(len(ref["minors"])),"--game-seed",
                                             str(m["game_seed"]),"--leader",leader,"--mode",mode,
                                             *flags,"--detail","mapdump"]))
    require(all(out[k] == v for k,v in cfg.items()), "wrong map options")
    require(out["profile"].startswith(f"XP2:{script}/MAPSIZE_{size.upper()}/"), "wrong CLI script or size")
    for key in ("map_seed","game_seed"):
        require(out[key] == m[key], f"wrong {key}")
    resource_set = "ley-lines" if "secret-societies" in mode.split(",") else "standard"
    require(out["stage"] == "goodies" and out["resource_set"] == resource_set and out["mode"] == mode and
            (out["width"],out["height"]) == (width,height), "wrong CLI profile")
    failed = False
    for key in ref.keys() - set(grids):
        if ref[key] != out[key]:
            print(f"  {key} game={ref[key]} cpp={out[key]}")
            failed = True
    ref["startplot"] = cap["gameplay"]["plots_by_column"]["startplot"]
    starts = {plot for pid,plot in out["starts"]}
    out["startplot"] = [int(i in starts) for i in range(tile_count)]
    changed = set()
    for key in [*grids,"startplot"]:
        require(len(out[key]) == tile_count, f"wrong CLI length for {key}")
        diff = [i for i in range(tile_count) if ref[key][i] != out[key][i]]
        if diff:
            i = diff[0]
            print(f"  {key}: {len(diff)} differences, first i={i} ({i%width},{i//width}) "
                  f"game={ref[key][i]} cpp={out[key][i]}")
            changed.update(diff)
    ok = not (failed or changed)
    print("PASS" if ok else "FAIL", f"{len(changed)}/{tile_count} differing tiles, {len(grids)+1} columns, "
          f"{sum(ref['resource_count'])} resources, {ref['improvement'].count(9)} huts, "
          f"{len(ref['starts'])} active and {len(ref['hidden_city_state_slots'])} inactive slots")
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", type=Path, nargs="+", help="capture.json files or capture directories")
    parser.add_argument("--cli", default="build/civseed.exe")
    parser.add_argument("--leader", default="random", help="initial selection, before the game draws players")
    parser.add_argument("--digest", action="store_true", help="print CTest reference digests")
    parser.add_argument("--allow-legacy", action="store_true", help="also check old standard v3 without lowlands")
    parser.add_argument("--direct-setup", action="store_true",
                        help="allow an absent display list on direct XP2 Secret Societies launches")
    args = parser.parse_args()
    failures = 0
    for source in args.captures:
        files = sorted(source.rglob("capture.json")) if source.is_dir() else [source]
        if not files:
            parser.error(f"no capture.json in {source}")
        for path in files:
            try:
                failures += not check(path,args.cli,args.leader,args.digest,args.allow_legacy,args.direct_setup)
            except (OSError,ValueError,KeyError,IndexError,TypeError,subprocess.CalledProcessError) as exc:
                print(f"{path}: {exc}",file=sys.stderr)
                failures += 1
    return int(failures != 0)


if __name__ == "__main__":
    sys.exit(main())

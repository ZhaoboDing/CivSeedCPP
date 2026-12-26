"""Development only: capture observed boundaries of an installed XP2 Lakes session."""
import argparse
import gzip
import json
import os
from pathlib import Path
import sys

HOOKS = """
local function observe(owner, key, name)
  if not owner or not owner[key] then return end
  local f = owner[key]
  owner[key] = function(...)
    local result = f(...)
    Snapshot(name)
    return result
  end
end
local createTerrain = GenerateTerrainTypes
GenerateTerrainTypes = function(plots, ...)
  SavePlots(plots)
  Snapshot("plots")
  return createTerrain(plots, ...)
end
observe(_G,"ApplyBaseTerrain","base")
observe(TerrainBuilder,"StampContinents","continents")
observe(_G,"AddTerrainFromContinents","volcanoes")
observe(_G,"AddRivers","rivers")
observe(_G,"AddLakes","lakes")
observe(_G,"AddFeatures","features")
observe(_G,"AddCliffs","cliffs")
observe(NaturalWonderGenerator,"Create","wonders")
observe(_G,"AddFeaturesFromContinents","fissures")
observe(_G,"MarkCoastalLowlands","lowlands")
observe(ResourceGenerator,"Create","resources")
for _, name in ipairs({"__SetStartMajor", "__SetStartMinor"}) do
  local original = AssignStartingPlots[name]
  local key = name
  AssignStartingPlots[name] = function(...)
    local chosen = original(...)
    Selection(key, chosen and chosen:GetIndex() or -1)
    return chosen
  end
end
observe(AssignStartingPlots,"Create","starts")
observe(_G,"AddGoodies","goodies")
"""


def capture(args):
    os.environ["MAPGEN_NO_FASTNATIVES"] = "1"
    sys.path.insert(0, str(args.reference / "seedscout/mapgen"))
    import session
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from session_trace import ObserveHost, roster, resource_set
    s = session.Session("XP2:Lakes.lua", "MAPSIZE_TINY", args.seed, args.game_seed,
                        players=roster(args.leader),
                        map_cfg=dict(resources=3, start=3, world_age=1), post_mods="none",
                        city_state_defaults="config_db", native_fractal=True)
    observer = ObserveHost(s)
    s.frac_host = observer
    s.build_lua()
    s.L.run_file(s.script_path)
    stages, plots, picks = {}, [], []
    previous = {}
    def snapshot(name):
        snap = {"calls": s.rng.map.calls, "next_state": s.rng.map.seed,
                "game_calls": s.rng.game.calls, "game_state": s.rng.game.seed}
        for field, arr in s.world.snapshot().items():
            data = arr.astype(int).tolist()
            if data != previous.get(field):
                snap[field] = data
                previous[field] = data
        stages[name] = snap
    s.L.register("Snapshot", snapshot)
    s.L.register("Selection", lambda key, i: picks.append([key, int(i), s.rng.map.calls]))
    s.L.register("SavePlots", lambda p: plots.extend(int(p.get(i, -1)) for i in range(60*38)))
    s.L.run(HOOKS)
    s.rng.map.seed = args.seed & 0xffffffff
    s.rng.trace.clear()
    s.L.call("GenerateMap")
    if not stages.get("goodies"):
        raise ValueError("incomplete capture")
    stages["plots"]["plots"] = plots
    stages["starts"]["starts"] = sorted((int(k),int(v)) for k,v in s.setup.start_plot.items())
    # The first seven steps have a separate native trace test.
    prefix = observer.stages[6][2]
    calls = [row[:6] for row in s.rng.trace[prefix:]]
    return dict(seed=args.seed, game_seed=args.game_seed, leader=args.leader, resource_set=resource_set(s),
                prefix=prefix, stages=stages, trace=calls,
                picks=picks, major=s.regions_major, minor=s.regions_minor)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("seed", type=int)
    parser.add_argument("game_seed", type=int)
    parser.add_argument("out", type=Path)
    parser.add_argument("--leader", choices=["lincoln","victoria"], default="lincoln")
    parser.add_argument("--reference", type=Path,
                        default=Path(__file__).resolve().parents[2] / "civ6-seed-scout")
    args = parser.parse_args()
    data = capture(args)
    with gzip.open(args.out, "xt", compresslevel=2) as fp:
        json.dump(data, fp, separators=(",", ":"))
    print("captured", data["seed"], [(name, st["calls"]) for name, st in data["stages"].items()])

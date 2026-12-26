"""Create an instrumented MapDump v3 copy. Never edit the reference tree in place."""
import argparse
from pathlib import Path
import shutil

SOURCE = Path(__file__).resolve().parents[2] / "civ6-seed-scout/seedscout/mapgen/capture/MapDump"
# Some game versions only expose TerrainManager in UI. Record that context too.
UI_ROWS = """
  Section(e, "coastal_lowland", function(out)
    local width, height = Map.GetGridSize()
    for y = 0, height - 1 do
      local row = {}
      for x = 0, width - 1 do
        local p = Map.GetPlotByIndex(y * width + x)
        local v = TerrainManager.GetCoastalLowlandType(p)
        assert(type(v) == "number" and v >= -1 and v <= 2, "invalid coastal lowland")
        row[x + 1] = tostring(v)
      end
      out:rec("LOWLAND", y, table.concat(row, ","))
    end
  end)
"""
EDITS = {
    '  { "owner", function(p) return p:GetOwner() end },': """
  { "coastal_lowland", function(p)
      if TerrainManager and TerrainManager.GetCoastalLowlandType then
        return TerrainManager.GetCoastalLowlandType(p)
      end
      return "NA"
    end },""",
    '  { "GAMECFG.GAMEMODES_ENABLED_NAMES", GC("GAMEMODES_ENABLED_NAMES") },':
        '\n  { "GAMECFG.GAMEMODE_SECRETSOCIETIES", GC("GAMEMODE_SECRETSOCIETIES") },',
    '  Section(e, "ui_slots", M.SecUISlots)': UI_ROWS,
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--source", type=Path, default=SOURCE)
    parser.add_argument("--repeat-seeds", action="store_true",
                        help="capture identical seed pairs again on a new game load in the same process")
    args = parser.parse_args()
    lua = (args.source / "MapDump.lua").read_text(encoding="utf-8")
    if '"LOWLAND"' in lua or '"coastal_lowland"' in lua:
        parser.error("source is already instrumented")
    for anchor, addition in EDITS.items():
        if lua.count(anchor) != 1:
            parser.error(f"incompatible source at {anchor}")
        lua = lua.replace(anchor, anchor + addition)
    if args.repeat_seeds:
        # ExposedMembers persists across games. Only reset the capture flags
        # at gameplay script startup, not on the subsequent UI events.
        anchor = "    if x ~= nil then x.pending = true end"
        if lua.count(anchor) != 1:
            parser.error("incompatible gameplay session flags")
        lua = lua.replace(anchor, """    if x ~= nil then
      x.gameplayDone, x.uiDone, x.loadDigestDone = nil, nil, nil
      x.pending = true
    end""")
    shutil.copytree(args.source, args.output)
    (args.output / "MapDump.lua").write_bytes(lua.encode("utf-8"))


if __name__ == "__main__":
    main()

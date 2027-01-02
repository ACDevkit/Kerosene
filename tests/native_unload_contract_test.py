"""Check actual script-loop integration points; the game isn't loaded in CI."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
main = (root / "src/main.cpp").read_text(encoding="utf-8")
undo = (root / "src/undo.cpp").read_text(encoding="utf-8")

inactive = re.search(r"perf::frameEnd\(now\);\s*\} else \{(.*?)\n\s*\}\s*WAIT\(0\);", main, re.S)
assert inactive and re.search(r"undo::tick\(now\);[^\n]*\n\s*native_station::update\(now\);", inactive[1]), "Unload Kerosene stops pumping a deferred radio removal"
unload = re.search(r"void unload\(\) \{(.*?)takeOut\(", undo, re.S)
assert unload and "native_station::prepareUnload();" in unload[1], "undo::unload can reach stationOff before the terminal signal"
print("2 native unload integration checks passed")

"""Regenerate Kerosene's two picture key headers from a local PSIN catalog and UI store.

See tools/re/README.md. Reads only the store index, never writes artwork.
"""
import argparse
import bisect
from collections import defaultdict
from pathlib import Path
import re
import struct
import sys

from dec import Doc
from wardrobe_audit.scripts.npc_kits import name64

ROOT = Path(__file__).resolve().parents[2]
ICON, PHOTO = 0xAB4B056D, 0x7AFDA43C


def read_exact(f, n):
    data = f.read(n)
    if len(data) != n:
        raise ValueError("truncated UI store")
    return data


def texture_index(path):
    """Match the BC formats and chunk codecs in src/ttpf.cpp (level 0 only)."""
    with path.open("rb") as f:
        magic, count, _, offset = struct.unpack("<4sIQI4x", read_exact(f, 24))
        if magic != b"RDS5" or not 2 <= count <= 1_000_000:
            raise ValueError("invalid RDS5 chunk table")
        chunks = list(struct.iter_unpack("<II", read_exact(f, 8 * count)))
        starts = [(a >> 30) | ((b & 0xFFFFF) << 2) for a, b in chunks[:-1]]  # last entry is a sentinel
        if starts != sorted(starts):
            raise ValueError("unordered RDS5 chunks")
        f.seek(offset << 8)
        magic, size = struct.unpack("<4s4xI4x", read_exact(f, 16))
        if magic != b"ETPF" or not 0 < size <= 1_000_000:
            raise ValueError("invalid ETPF index")
        descriptors = read_exact(f, 16 * size)
        keys = read_exact(f, 8 * size)

    supported = set()
    for (key,), (_, flags, page, _) in zip(struct.iter_unpack("<Q", keys),
                                         struct.iter_unpack("<IIII", descriptors)):
        dxgi = (flags >> 3) & 0x7F
        if dxgi not in (70, 71, 72, 97, 98, 99):
            continue
        if ((flags >> 21) & 3) != 1 or ((flags >> 10) & 0x7FF) or ((flags >> 24) & 15) > 3:
            continue
        i = bisect.bisect_right(starts, page & 0x1FFFFF) - 1
        if not 0 <= i < count - 1:
            continue
        codec = (chunks[i][0] >> 24) & 0x3C
        # Raw and zlib support both formats. BCPack is format-specific.
        if codec in (0, 0x20) or codec == (0x04 if dxgi <= 72 else 0x1C):
            supported.add(key)
    if not any(name64("grid_sml_l_veh_" + name) in supported for name in ("emerus", "furia", "tempesta")):
        raise ValueError("no known vehicle pictures; use the main UI store, not a pack layer")
    return supported


def rows(name):
    for line in (ROOT / "data" / (name + ".txt")).read_text(encoding="utf-8-sig").splitlines():
        if line.strip() and not line.startswith("#"):
            yield line.split("|")


def aliases():
    result = {"animal": {}, "wildlife": {}}
    path = Path(__file__).with_name("picture_species.tsv")
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if not line or line.startswith("#"):
            continue
        group, label, target = line.split("\t")
        if group not in result or label in result[group] or not re.fullmatch(r"0x[0-9A-F]{16}|[a-z0-9_]+", target):
            raise ValueError(f"invalid or duplicate alias at {path}:{number}")
        result[group][label] = target
    return result["animal"], result["wildlife"]


def species_key(suffix):
    if suffix.startswith("0x"):
        return int(suffix, 16)
    return name64("grid_sml_l_anml_" + suffix)


def species(ui, items):
    animal_alias, wildlife_alias = aliases()
    photos = defaultdict(set)
    animals, wildlife = {}, {}
    for fields in rows("peds"):
        if not fields[0].startswith("Animals/"):
            continue
        model = fields[1]
        stem = re.sub(r"_[mf]_\d+$", "", model[4:])
        suffix = animal_alias.get(model, animal_alias.get(stem, stem))
        texture = species_key(suffix)
        if texture not in ui:
            continue
        label = fields[3].split("name=")[-1]
        note = f"{model} ({label}, visually verified)" if suffix.startswith("0x") else f"{model} -> {suffix}"
        animals[name64(model)] = texture, note
        photos[re.sub(r" (\(Male\)|\(Female\)|\d+)$", "", label)].add(texture)

    for key, fields in items.items():
        if fields[2] != "Hunting & Wildlife":
            continue
        group = fields[3]
        if group in wildlife_alias:
            texture = species_key(wildlife_alias[group])
        elif len(photos[group]) == 1:
            texture = next(iter(photos[group]))
        else:
            continue
        if texture in ui:
            wildlife[key] = texture
    return animals, wildlife


def wardrobe():
    text = (ROOT / "src/wardrobe_catalog.inc").read_text(encoding="utf-8-sig")

    def block(name):
        return text.split(name + "[] = {", 1)[1].split("};", 1)[0]

    categories = re.findall(r'^\s*\{"([^"]+)"', block("kCats"), re.M)
    return {int(key, 16): categories[int(index)] for key, index in
            re.findall(r"^\s*\{0x([0-9a-fA-F]+)u, (\d+),", block("kItems"), re.M)}


def item_rows(name):
    return {int(fields[0], 16): fields for fields in rows(name) if fields[0].startswith("0x")}


def build_tables(catalog, ui, base_only=False):
    data = Doc(catalog).root(0x756E62E7)
    if not data:
        raise ValueError("expected catalog_sp.zmt (PSIN root 756E62E7)")
    items = item_rows("items")
    animals, wildlife = species(ui, items)
    clothes = {} if base_only else wardrobe()
    models = {name64(fields[1]): fields[1] for fields in rows("objects")}
    pictures = defaultdict(dict)
    for record in data["50b297c8"]:
        item = record["6098a50e"]
        for entry in record["063fa3f2"]["a26a72dd"]:
            kind, texture = entry["3165b05d"], entry["5000f2ee"]
            if texture in ui and kind in (ICON, PHOTO):
                pictures[item][kind] = texture

    def icons(source):
        return {key: pictures[key][ICON] for key in source if ICON in pictures.get(key, {})}

    styles, tattoos, category_icons = {}, {}, {}
    for item, category in clothes.items():
        art = pictures.get(item, {})
        if PHOTO in art:
            target = tattoos if category == "Tattoos" else styles
            target[item] = art[PHOTO]
        elif ICON in art:
            category_icons[item] = art[ICON]

    model_icons, part_photos = defaultdict(set), defaultdict(set)
    for record in data["0622eda3"]["c53812ff"]:
        item, meta = record["6098a50e"], record["063fa3f2"]
        art = pictures.get(item, {})
        model = meta["a56a5dfc"]
        part = meta["6c42f444"]  # h40 in cat.py
        if model in models and ICON in art:
            model_icons[model].add(art[ICON])
        if not base_only and part and item not in clothes and PHOTO in art:
            part_photos[part].add(art[PHOTO])

    # Different inventory IDs may describe one model or part. Only keep a unique match.
    props = {key: (next(iter(values)), models[key]) for key, values in model_icons.items() if len(values) == 1}
    parts = {key: next(iter(values)) for key, values in part_photos.items() if len(values) == 1}
    tables = dict(animals=animals, weapons=icons(item_rows("weapons")), items=icons(items), props=props)
    if not base_only:
        tables.update(vehicleParts=parts, styles=styles, tattoos=tattoos, categoryIcons=category_icons, wildlife=wildlife)
    return tables


# Header text is independent of previous output. Both files can be built from scratch.
MAIN = """// Generated by tools/re/gen_picture_keys.py for GTA VI {build} (afkarxyz, #151).
// The row key is the model hash (animals/props) or catalog item ID (weapons/items).
// The second key is the texture in the UI store. Only the keys are shipped.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace picture_keys {{
struct Binding {{ uint64_t row, texture; }};

template<size_t N>
inline uint64_t lookup(const Binding (&rows)[N], uint64_t id) {{
    const auto it = std::lower_bound(rows, rows + N, id, [](const Binding& b, uint64_t key) {{ return b.row < key; }});
    return it != rows + N && it->row == id ? it->texture : 0;
}}

"""
EXTRA = """// {build} catalog_sp.zmt. Photo entries use 7AFDA43C, common icons AB4B056D.
// Vehicle parts use the part ID (h40 in tools/re/gen_vehicle_data.py).
// Wardrobe uses the inventory ID. Only IDs are included, no artwork.
#pragma once
#include "picture_keys.h"

namespace picture_keys {{
"""
NOTES = {
    "animals": """// peds.txt model -> GRID_SML_L_ANML_<suffix>. The game shares species art
// across some sexes, coats and numbered variants. No human ped fallback.
""",
    "weapons": """// catalog_sp.zmt map 50b297c8, item ID -> A26A72DD entry of type
// AB4B056D -> 5000F2EE. Excludes silhouettes and variant-only rows.
""",
    "props": """// Object model A56A5DFC in 0622EDA3/C53812FF -> item ID -> same icon
// lookup as above. Exclude models associated with conflicting icons.
""",
    "categoryIcons": "// Multiple item IDs can share a category pictogram. Keep these separate.\n",
    "wildlife": "// Hunting & Wildlife inventory groups use species art, shared by quality tiers.\n",
}


def header(prefix, names, tables, build):
    lines = [prefix.format(build=build)]
    for name in names:
        rows = tables[name]
        if not rows:
            raise ValueError(f"empty {name} table; check the catalog, game build and menu lists")
        lines.append(NOTES.get(name, "") + f"inline constexpr Binding {name}[] = {{\n")
        for key, value in sorted(rows.items()):
            if name in ("animals", "props"):
                texture, note = value
                row = f"0x{key:016X}ull"
                comment = f"  // {note}"
            else:
                texture = value
                row = f"0x{key:08X}u"
                comment = ""
            if not key or not texture:
                raise ValueError(f"null ID in {name}")
            lines.append(f"    {{{row}, 0x{texture:016X}ull}},{comment}\n")
        lines.append("};\n\n")
    return "".join(lines) + "}  // namespace picture_keys\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", required=True, type=Path, help="extracted catalog_sp.zmt")
    parser.add_argument("--store", required=True, type=Path, help="main data/ttdb/ui/ttdb_ui.ttpf")
    parser.add_argument("--build", default="1.0.2.1", help="game version printed in generated headers")
    parser.add_argument("--out", type=Path, default=ROOT / "src", help="output directory (default: src)")
    parser.add_argument("--base-only", action="store_true", help="generate only picture_keys.h (0.14.2)")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="fail if an output is missing or differs")
    mode.add_argument("--write", action="store_true", help="write the selected headers")
    args = parser.parse_args()
    if not re.fullmatch(r"\d+(?:\.\d+)+", args.build):
        parser.error("--build must be a dotted version number")
    try:
        tables = build_tables(args.catalog, texture_index(args.store), args.base_only)
        files = {"picture_keys.h": header(MAIN, ("animals", "weapons", "items", "props"), tables, args.build)}
        if not args.base_only:
            if tables["items"].keys() & tables["wildlife"].keys():
                raise ValueError("wildlife rows overlap inventory icons; review the new catalog")
            extra = ("vehicleParts", "styles", "tattoos", "categoryIcons", "wildlife")
            files["extra_picture_keys.h"] = header(EXTRA, extra, tables, args.build)
        print(", ".join(f"{name}: {len(table)}" for name, table in tables.items()))
        if args.write:
            args.out.mkdir(parents=True, exist_ok=True)
        ok = True
        for name, text in files.items():
            path = args.out / name
            if args.write:
                path.write_bytes(text.encode("utf-8"))
                print("Wrote", path)
            elif not path.is_file() or path.read_text(encoding="utf-8") != text:
                print("Missing or stale:", path, file=sys.stderr)
                ok = False
            else:
                print("OK", path)
        return 0 if ok else 1
    except (OSError, KeyError, IndexError, ValueError, struct.error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    sys.exit(main())

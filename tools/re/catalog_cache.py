"""Build a local, non-distributable cache using the player's installed game.

Use --reader with a local vicerpf executable. --hud is an existing PNG export
of textures/ui/ui_hud.rpf/blips.ztd. --digits optionally points at glyphs
0.png..9.png rasterized at 22 px from gfxfontlib_efigs.gfx's
gta_art_deco_condensed_bold_monospaced. Without them the menu draws digits.
Output must be a new staging directory. Copy its contents to Kerosene/cache/catalog.
"""
from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import struct
import subprocess
import xml.etree.ElementTree as ET

# The two original text archives for each supported language, see research/wardrobe/NOTES.md.
ARCHIVES = {
    "en-US": [
        "8410e9bb60b98d7e",
        "4c1f373f979f756c"
    ],
    "zh-CN": [
        "41ae4b784153eee6",
        "0405099303746447"
    ],
    "zh-TW": [
        "0e8470e5b16f8949",
        "05a2dcbe4c0a0b53"
    ],
    "fr-FR": [
        "e545f7a2abc3d827",
        "bb0a680f74cbc517"
    ],
    "de-DE": [
        "fca18b796e4f082d",
        "d1b5e9e495077cef"
    ],
    "it-IT": [
        "171e842fc8904b0a",
        "8fefaa5512dd40a1"
    ],
    "es-ES": [
        "cc84237a2f2ac362",
        "1dfdafd547a8b675"
    ],
    "es-MX": [
        "0c8f5ad65275e37d",
        "39cfba6b4cf5028e"
    ],
    "pt-BR": [
        "661a07b6b851a2b6",
        "4e7045bf72e7a731"
    ],
    "pl-PL": [
        "7d7a577c510459de",
        "eaa7edd666888de9"
    ],
    "ru-RU": [
        "8a9c24ad5a127dc9",
        "ec97d654b1df3e44"
    ],
    "ja-JP": [
        "b02ce5b0b8c589ea",
        "d297daa4fe93e1f8"
    ],
    "ko-KR": [
        "b2e07982db85140e",
        "5141cd1de39048d8"
    ]
}
BASE = ('0691181643bace08', '260f103c8ed87f72', '78e15e94a3da6455', '8756a159d58e61f7', 'c11ebd63d0a3bdd6', '76d37ac7102e7fff', '8c3a9fb17b18160b', '8e82e9fcbe64b36e', '14c6b910a4897c53')
STORY = ('df44a587f3e5b1e8', 'fecaab049a6e926f', '692226f9f64c8ab8', 'cbf67eaa8ed6bfe7', '2d2a4eda23f0858f')


def parse(b):
        def n(off):return struct.unpack_from('<I',b,off)[0]
        def ptr(off):return n(off)-0x50000000
        table=ptr(56)
        assert 0<table<len(b) and b[16:20]==b'0DRP'
        regions={n(off):(ptr(off+8),n(off+4)) for off in range(table,table+(n(76) & 65535)*16,16)}
        pages=[(ptr(i+8),n(i+4)) for i in range(table,table+(n(76)&65535)*16,16) if n(i)==16]
        ref,size=regions[257]
        assert ref>=0 and ref+size<=len(b)
        def get(pos):
            loc,sz=pages[b[pos]-4]
            start=loc+(n(pos+1)>>12)
            assert loc<=start<loc+sz
            return b[start:b.index(b'\0',start,loc+sz)].decode('utf8')
        out={}
        for pos in range(ref,ref+size,16):
            if (pos-ref)%272==0 or b[pos+8] not in [1,5,6,7,8,9]:continue
            index=n(pos+11)&0xffffff
            key=n(pos)
            if not key:continue
            if b[pos+8]==1:
                base,count=regions[2823260297]
                assert index*16<count
                value=get(base+index*16+8)
            else:
                base,count=regions[2506792437]
                assert index*16<count
                index=n(base+index*16+19)&0xffffff
                base,count=regions[268917062]
                assert index*16<count
                value=get(base+index*16)
            out['0x%08X'%key]=value
        assert len(out)==n(regions[2570260617][0]+4),(len(out),n(ptr(8)+28))
        return out

def catalog_keys(root):
    """Derive the label index from the routes, never from model or texture IDs."""
    keys = set()
    def add(text):
        keys.update(int(k, 16) for k in re.findall(r'\b0x([0-9A-F]{8})u?\b', text))

    table = ''
    for line in (root / 'catalog_routes.inc').read_text('ascii').splitlines():
        if line.startswith('inline constexpr'):
            table = re.search(r'(\w+)(?:\[\])?\s*(?:=|\{\{)', line)[1]
            if table == 'decks':
                add(line.rsplit('"', 1)[-1])
        elif line.startswith('    {'):
            if table == 'details':
                add(line.split('{')[2].split('}')[0])
            elif table in ('themes', 'models', 'versions', 'vehicleClasses'):
                add(line.rsplit('"', 1)[-1])
            elif table in ('standouts', 'extraPresets'):
                add(line.rsplit('ull,', 1)[-1])
    for line in (root / 'catalog_extra.inc').read_text('ascii').splitlines():
        if line.startswith('    {'):
            add(line.partition(',')[2])
    for line in (root / 'treasure_series.h').read_text('ascii').splitlines():
        if line.startswith('inline constexpr Series '):
            add(line)
    for line in (root / 'catalog_cards.cpp').read_text('utf8').splitlines():
        if 'text(0x' in line or ' keys[]=' in line:
            add(line)
    return sorted(keys)



def main():
    args = ArgumentParser(description=__doc__)
    for arg in ("reader", "game", "out", "hud", "digits", "names"):
        args.add_argument("--" + arg, type=Path, required=arg in ("reader", "game", "out"))
    opt = args.parse_args()
    opt.out.mkdir(parents=True, exist_ok=False)
    keys = catalog_keys(Path(__file__).resolve().parents[2] / "src")
    if not keys or len(keys) > 8000 or not __debug__:
        raise ValueError("Need a valid route table and Python checks enabled")

    def read(path):
        cmd = [str(opt.reader), "--exe", str(opt.game / "game_scarlett_master.exe")]
        if opt.names:
            cmd += ["--names", str(opt.names)]
        return subprocess.check_output(cmd + ["cat", (opt.game / path).as_posix()])

    def language(code):
        base, story = ARCHIVES[code]
        labels = {}
        for path, tables in ((f"data.rpf/{base}.rpf", BASE),
                             (f"pack/story000/story000.rpf/{story}.rpf", STORY)):
            for table in tables:
                labels.update(parse(read(f"{path}/{table}.zldbmt")))
        rows = []
        for k in keys:
            value = labels.get(f"0x{k:08X}", "").encode("utf8")
            if not value.strip():
                if code == "en-US":
                    raise ValueError(f"Missing English key {k:08X}")
                continue
            if b"\0" in value or len(value)>4096:
                raise ValueError(f"Invalid {code} key {k:08X}")
            rows.append(struct.pack("<IH", k, len(value)) + value)
        (opt.out / (code + ".bin")).write_bytes(struct.pack("<4sI", b"KCL1", len(rows)) + b"".join(rows))
        print(code, len(rows), flush=True)

    with ThreadPoolExecutor(3) as pool:
        list(pool.map(language, ARCHIVES))
    xml = ET.fromstring(read("common.rpf/data/vehicles/performance/vehicleratingsandestimatesbase.meta"))
    records = []
    for m in xml.findall("Map/Item"):
        key = m.attrib["key"].lower().encode("ascii")
        if not key or len(key)>=32:
            raise ValueError(key)
        road, off, *metrics = [float(m.find(k).attrib["value"]) for k in (
            "ratingsRoad/fOverallRating", "ratingsOffroad/fOverallRating",
            "ratingsRoad/fSpeedRating", "ratingsRoad/fAccelerationRating",
            "ratingsRoad/fHandlingRating", "ratingsOffroad/fHandlingRating", "fStrengthRating")]
        if min(road, off)<=10:
            continue
        scores = [int(road), int(off)] + [int(v/10) for v in metrics[:4]] + [int(metrics[-1]*100)]
        records.append(struct.pack("<32s7H", key, *scores))
    if not records:
        raise ValueError("No base ratings")
    (opt.out / "base.bin").write_bytes(struct.pack("<4sI", b"KVR1", len(records)) + b"".join(records))
    print("Base ratings", len(records))

    def icon(path):
        data = path.read_bytes()
        if not data.startswith(b"\x89PNG\r\n\x1a\n"):
            raise ValueError(path)
        (opt.out / path.name).write_bytes(data)
    if opt.hud:
        for part in ("sight", "muzzle", "mag", "grip", "stock", "accessory"):
            icon(opt.hud / f"blip_weapon_mod_{part}_on.png")
        for kind in ("doubloons", "meteorite"):
            path = opt.hud / f"blip_ambient_collectible_{kind}.png"
            if path.is_file():
                icon(path)
        for part in ("offroad", "street"):
            icon(opt.hud / f"blip_activity_racing_class_{part}.png")
    if opt.digits:
        for k in range(10):
            icon(opt.digits / f"{k}.png")


if __name__ == "__main__":
    main()

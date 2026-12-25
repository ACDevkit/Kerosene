"""NPC colours: the other colours and prints the game's NPCs wear of the pieces Extra Pieces lists (kind 4), written to
src/wardrobe_colours.inc for the Wardrobe's Style rows.

npc_kits.py lists the items that hold a record (a drawable and its materials). Most outfits put on a child of such an item:
no record of its own, but a palette (c4d75d79, f4fb3dec, ab5d2a85: three palette rows; 0 0 0 and 255 255 255 mean none),
a design (e13ebaf8: one hash shared by every piece in that print or colourway) and a colour tag (group e60617ae). In game
(1.0.2.1) such an item goes on by its own key like any other, those with a design or a tag alone included.

One entry per piece, material and colour: the same colour in another cut (tucked in, open, the hood up...) isn't listed
again. An item's packs are its cuts, and any pack its record has goes on, worn by an NPC or not: the cut is the one nearest to
the piece's first row, so a row's styles are worn the same way, the hood down. Colours a listed piece already has are left out.

usage: python3 npc_colours.py KIT_DIR npc_kit_items.json metaped_categories.txt wardrobe_catalog.inc names.txt[.gz] OUT.inc
"""
import collections
import gzip
import json
import multiprocessing
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npc_kits as N  # noqa: E402
import piece_names as PN  # noqa: E402

COLOUR, PATTERN, PRINT = 0xE60617AE, 0x4E31124A, 0xC38B05C5  # tag groups
NO_PALETTE = {(0, 0, 0), (255, 255, 255)}


# What takes the hood down in the game's own wardrobe (Lucia's, 1.0.2.1), by drawable, and the catalog's pieces by name
# (their kits aren't ped kits). Helmets and headphones are categories of their own, a cap worn backwards is a pack.
NO_HOOD = re.compile(r'hat(bucket|fedora|cowboy|campaign|sun|boater|tophat|novelty)_|helmet|masksnovelty_')
NO_HOOD_NAMES = re.compile(r'(Bucket|Cowboy|Boonie|Fedora|Sun|Straw) Hat$|^Andres. Hat$|^(Old Person|Creepy Woman|Hockey|Bigness) Mask$')


def read(path):
    """({item: (parent, category, palette, design, tags, [(pack, drawable, materials)])}, [(item, pack)] the outfits use)."""
    root = N.Kit(path).root()
    defs, used = {}, []
    for g in root.get('05269a03', []):
        for d in g['593bc9c3']:
            recs = []
            for x in d['ebacf18c']:
                a = x['e7cb9e1b']
                tex = tuple(sorted((m['6098a50e'], str(m['063fa3f2'])) for m in a['b70a22c1']))
                recs.append((x['3eaddcd7'], a['41acf8eb'], (a['d689b17f'], a['9d1000d8'], tex)))
            tags = {m['6098a50e']: tuple(m['063fa3f2']) for m in d['12f85293']}
            defs[d['65121749']] = (d['080eec39'], d['b53667be'], (d['c4d75d79'], d['f4fb3dec'], d['ab5d2a85']), d['e13ebaf8'],
                                   tuple(tags.get(t) for t in (COLOUR, PATTERN, PRINT)), recs)
    for g in root.get('9bcf5f90', []):
        for o in g['593bc9c3']:
            used += {(e['65121749'], e['3eaddcd7']) for e in o['fb5bb20d']}
    return os.path.basename(path).split('.')[0], defs, used


def main():
    kit_dir, items_json, cats_txt, inc, names, out_path = sys.argv[1:]
    listed = json.load(open(items_json))
    mcat = N.load_categories(cats_txt)
    catalog, extras = N.load_catalog(inc)
    text = open(inc, encoding='utf-8').read()
    rows4 = {(int(i, 16), int(p, 16)) for i, p in re.findall(r'\{0x(\w{8})u, 0x(\w{8})u, -?\d+, \d+, \d+, \d+, 4\}', text)}
    pinned = collections.Counter(int(m, 16) for m in re.findall(r'\{0x\w{8}u, 0x(\w{16})ull\}', text))

    defs, worn, definers, size = {}, collections.Counter(), collections.defaultdict(set), collections.Counter()
    files = sorted(os.path.join(d, f) for d, _, fs in os.walk(kit_dir) for f in fs if f.endswith('kit'))
    with multiprocessing.Pool() as pool:
        for f, d, used in pool.imap(read, files, 8):
            # a kit file is named by its model's key, a few by the model's name itself
            key = int(f, 16) if re.fullmatch(r'[0-9a-f]{16}', f) else N.name64(f)
            for i, v in d.items():
                defs.setdefault(i, v)
                definers[i].add(key)
            size[key] = len(d)
            worn.update(used)

    def chain(item):
        seen = []
        while item in defs and item not in seen:
            seen.append(item)
            item = defs[item][0]
        return seen

    def record(item, pack):
        """The record (item, pack) loads: its own, or its nearest ancestor's that has any."""
        for i in chain(item):
            if defs[i][5]:
                return next((r for r in defs[i][5] if r[0] == pack), None)
        return None

    def drawable(item, pack):
        for i in chain(item):
            recs = defs[i][5]
            r = next((r for r in recs if r[0] == pack), None) or next((r for r in recs if r[0] == N.BASE_PACK), None)
            if r and r[1]:
                return r[1]
        return 0

    def colour(item):
        _, _, palette, design, tags, _ = defs[item]
        palette = None if palette in NO_PALETTE else palette
        return (palette, design) if palette or design else ('tags',) + tags

    keys = [k for k in sorted(worn) if k[0] in defs and k[0] not in catalog]
    wanted = {r[1] for k in keys for i in chain(k[0]) for r in defs[i][5]} | {drawable(*k) for k in keys} | {drawable(i, p or N.BASE_PACK) for i, p in rows4 | extras}
    records = {r[1] for d in defs.values() for r in d[5]}
    dnames = {}
    with (gzip.open if names.endswith('.gz') else open)(names, 'rt', encoding='utf-8', errors='replace') as f:
        for line in f:
            b = line.strip().lower().rsplit('/', 1)[-1]
            if N.DRAWABLE.match(b.split('.')[0].split('+')[0]):
                for c in {b.split('.')[0], b.split('.')[0].split('+')[0]}:
                    dnames.setdefault(N.name64(c), c)
    allnames = dnames
    up = {h for h in records if '_hu_' in dnames.get(h, '') + '_'}  # tops with the hood up
    dnames = {h: dnames[h] for h in wanted if h in dnames}
    names_of = {h: allnames[h] for h in records if h in allnames}
    hoods, no_hood = [], set()
    for i in defs:
        recs = next((defs[c][5] for c in chain(i) if defs[c][5]), [])
        for r in recs:
            if r[1] in up:  # with the pack that has the same cut with the hood down (0: none)
                a = set(names_of[r[1]].split('_')) - {'hu'}
                down = [(len(a ^ (set(names_of[q[1]].split('_')) - {'hd'})), q[0]) for q in recs if '_hd_' in names_of.get(q[1], '')]
                hoods.append((i, r[0], min(down)[1] if down else 0))
        if any(NO_HOOD.match(names_of.get(r[1], '')) for r in recs):
            no_hood.add(i)
    hoods.sort()
    strs = re.findall(r'"((?:[^"\\]|\\.)*)"', text[text.index('kStr['):text.index('};', text.index('kStr['))])
    for i, n in re.findall(r'\{0x(\w{8})u, \d+, (\d+), \d+, \d+, \d+, \d+\}', text):
        if NO_HOOD_NAMES.search(strs[int(n)]):
            no_hood.add(int(i, 16))

    def piece(h):  # (family, body, number) of a drawable: what a Style row stands for
        m = N.DRAWABLE.match(dnames.get(h, ''))
        return (PN.own_family(m['family']), m['body'], m['index']) if m else None

    # The listed pieces: their first row (as the menu lists them) and the colours they already come in.
    first, have = {}, set()
    by_row = {(int(r['item'], 16), int(r['pack'], 16)): r for r in listed}
    for r in sorted(listed, key=lambda r: N.NAT(r['variant'])):
        k = (int(r['item'], 16), int(r['pack'], 16))
        p = piece(drawable(*k)) if k in rows4 and k[0] in defs else None
        if p and 'costume head' not in r['variant']:
            first.setdefault(p, k)
    def look(item, pack):
        r = record(item, pack)
        return (piece(drawable(item, pack)), r[2] if r else None, colour(item))
    for i, p in set(by_row) | extras:
        if i in defs:
            have.add(look(i, p or N.BASE_PACK))
    for i in catalog:
        if i in defs:
            have.update(look(i, r[0]) for q in chain(i) for r in defs[q][5])

    def nearest(p, item, pack):
        """The pack item is listed in: the one worn if it's the best cut already, else the one with the best cut."""
        a = set(dnames.get(drawable(*first[p]), '').split('_'))

        def cut(q):
            b = set(dnames.get(drawable(item, q), '').split('_'))
            return 'hu' in b, 'alt' in b, len(a ^ b)
        recs = next(defs[i][5] for i in chain(item) if defs[i][5])
        packs = [r[0] for r in recs if r[1] and piece(r[1]) == p]
        best = min(packs, key=lambda q: (cut(q), q != N.BASE_PACK, q), default=pack)
        return best if cut(best) < cut(pack) else pack

    skipped, looks = collections.Counter(), collections.defaultdict(list)
    listed_items = {i for i, _ in rows4 | extras}
    listed_rows = rows4 | extras
    for i, p in keys:
        if defs[i][5]:
            skipped['holds a record (npc_kits.py)'] += 1
        elif i in listed_items:
            skipped['listed'] += 1
        elif not record(i, p):
            skipped['no record'] += 1
        elif piece(drawable(i, p)) not in first:
            skipped['not a listed piece'] += 1
        else:
            n = worn[(i, p)]
            p = nearest(piece(drawable(i, p)), i, p)
            k = look(i, p)
            if k in have or (i, p) in listed_rows:
                skipped['a colour a listed piece has'] += 1
            else:
                looks[k].append((n, p == N.BASE_PACK, -i, p))
    models = collections.defaultdict(list)
    for k, v in looks.items():
        n, _, i, p = max(v)
        tags = defs[-i][4]
        models[first[k[0]]].append((tuple(t or (0,) for t in tags), -sum(x[0] for x in v), -i, p))
    # Kits: one the catalog's pieces are already pinned by first, then the one that defines the most items.
    kits, rows = {}, []
    for m in sorted(models):
        rows.append((m, [(i, p, max(definers[i], key=lambda f: (pinned[f] > 0, size[f], f))) for _, _, i, p in sorted(models[m])]))
    for f in sorted({f for _, v in rows for _, _, f in v}):
        kits[f] = len(kits)
    # The game's kit table lists each color of a hat as a piece of its own; kKitAlts says which share a model, but for these.
    table = [(int(i, 16), int(p, 16)) for i, p in re.findall(r'\{0x(\w{8})u, 0x(\w{8})u, -?\d+, \d+, \d+, \d+, 2\}', text)]
    alts = {}
    for i, p, a in re.findall(r'\{0x(\w{8})u, 0x(\w{8})u, 0x(\w{8})u\}', text):
        alts.setdefault((int(i, 16), int(p, 16)), int(a, 16))
    holders = {alts[k] for k in table if k in alts}
    same = []
    for i, p in table:
        up_ = [a for a in chain(i)[1:] if a in defs and drawable(a, p) == drawable(i, p)] if (i, p) not in alts else []
        if up_:
            same.append((i, p, next((a for a in up_ if a in holders), up_[-1])))
    same.sort()
    total = sum(len(v) for _, v in rows)
    print(len(files), 'kits,', len(rows), 'pieces,', total, 'colours,', len(kits), 'kits to pin,', len(hoods), 'hoods up,', len(no_hood), 'pieces for no hood,', len(same), 'kit pieces by model; skipped', dict(skipped), file=sys.stderr)
    with open(out_path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('// GENERATED by tools/re/wardrobe_audit/scripts/npc_colours.py from the game\'s ped kits. Do not edit by hand.\n'
                '// %d colours and prints NPCs wear of %d Extra Pieces. {item, pack of the piece\'s first row in kExtras, its colours}\n' % (total, len(rows)))
        f.write('static const ColourModel kColourModels[] = {\n')
        for (i, p), v in rows:
            f.write('    {0x%08Xu, 0x%08Xu, %d},\n' % (i, p, len(v)))
        f.write('};\n// {item, pack, the kit that defines it (kColourKits)}, piece by piece in the order above\nstatic const ExtraColour kColours[] = {\n')
        flat = ['{0x%08Xu, 0x%08Xu, %d}' % (i, p, kits[k]) for _, v in rows for i, p, k in v]
        for n in range(0, len(flat), 4):
            f.write('    ' + ', '.join(flat[n:n + 4]) + ',\n')
        f.write('};\nstatic const uint64_t kColourKits[] = {\n')
        ks = ['0x%016Xull' % k for k in kits]
        for n in range(0, len(ks), 5):
            f.write('    ' + ', '.join(ks[n:n + 5]) + ',\n')
        f.write('};\n// {item, pack} of every top worn with its hood up, and the pack with it down (0: none)\nstatic const HoodUp kHoodsUp[] = {\n')
        flat = ['{0x%08Xu, 0x%08Xu, 0x%08Xu}' % k for k in hoods]
        for n in range(0, len(flat), 4):
            f.write('    ' + ', '.join(flat[n:n + 4]) + ',\n')
        f.write('};\n// headwear the game wears no hood up over (hats with a brim, masks of the whole head), by item\nstatic const uint32_t kNoHood[] = {\n')
        flat = ['0x%08Xu' % i for i in sorted(no_hood)]
        for n in range(0, len(flat), 10):
            f.write('    ' + ', '.join(flat[n:n + 10]) + ',\n')
        f.write('};\n// {item, pack, the item whose model it is} of the kit table pieces kKitAlts has no other item for\nstatic const KitAlt kKitModels[] = {\n')
        flat = ['{0x%08Xu, 0x%08Xu, 0x%08Xu}' % k for k in same]
        for n in range(0, len(flat), 4):
            f.write('    ' + ', '.join(flat[n:n + 4]) + ',\n')
        f.write('};\n')


if __name__ == '__main__':
    main()

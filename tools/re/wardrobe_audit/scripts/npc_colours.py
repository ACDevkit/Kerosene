"""NPC colours: the colours and prints the game's NPCs wear and neither the catalog nor Extra Pieces has, written to
src/wardrobe_colours.inc for the Wardrobe's Style rows.

They're styles of the piece Extra Pieces lists: an NPC kit piece (kind 4) or, when there is none, a hat or glasses of the
game's kit table (kind 2). A piece it doesn't list at all, or only the catalog does (whose rows go into the wardrobe for
good), gets a row of its own (kNewPieces).

npc_kits.py lists the items that hold a record (a drawable and its materials), one per drawable: the same drawable with other
materials is left to this script. Most outfits put on a child of such an item:
no record of its own, but a palette (c4d75d79, f4fb3dec, ab5d2a85: three palette rows; 0 0 0 and 255 255 255 mean none),
a design (e13ebaf8: one hash shared by every piece in that print or colourway), a colour tag (group e60617ae) and a tag for
the picture or text on it (group d9f1087b). In game
(1.0.2.1) such an item goes on by its own key like any other, those with a design or a tag alone included.

One entry per piece and colour: the same piece in another cut (tucked in, open, the hood up...) isn't listed again. An item's
packs are its cuts, and any pack it or the items it's made from have a record for goes on, worn by an NPC or not: the cut is the
one nearest to the piece's first row, so a row's styles are worn the same way, the hood down. In another pack an item can also
be another piece (a tote bag with a second strap): that one has an entry of its own. Looks a listed piece already has are left out.

What no outfit wears is listed too, a piece's own plain colour included, from the ped kits and from Jason's and Lucia's own
(character_kits_streamed.zmt). Not listed: what the shops sell (the catalog), templates (nothing shows), and the headbands that
are part of a barber's hairstyle. An item only their own kits define needs no ped kit registered (kit 65535).

What's left out is counted by reason and by family, so that nothing goes missing unseen: read it after a run.

usage: python3 npc_colours.py KIT_DIR npc_kit_items.json metaped_categories.txt wardrobe_catalog.inc names.txt[.gz] OUT.inc
                              character_kits_streamed.zmt
"""
import collections
import gzip
import json
import multiprocessing
import os
import re
import sys

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')]
import npc_kits as N  # noqa: E402
import piece_names as PN  # noqa: E402
import psin  # noqa: E402

COLOUR, PATTERN, PRINT = 0xE60617AE, 0x4E31124A, 0xC38B05C5  # tag groups
# The picture or text on it (STF, POLICE or SHERIFF on one black vest, a star or SHERIFF on one cap): two pieces alike in
# everything else, the design hash included, show different ones (in game, 2026-12-26).
GRAPHIC = 0xD9F1087B
TEMPLATE = 0xD2288F458AC8C7E2  # the material of the records other items only inherit from (research/wardrobe/NOTES.md)
# Packs that put on the left one or the right one of a pair (a watch: on the other wrist), with the pair's own drawable. 0.15.0
# lists hundreds of single shoes, gloves and earrings; that's not the pair.
ONE_SIDE = {0x6FA34840, 0xB8CCC339}
PAIRS = {'shoes', 'boots', 'gloves', 'socks', 'piercings'}  # MetaPed categories
NO_PALETTE = {(0, 0, 0), (255, 255, 255)}


# What takes the hood down in the game's own wardrobe (Lucia's, 1.0.2.1), by drawable, and the catalog's pieces by name
# (their kits aren't ped kits). Helmets and headphones are categories of their own, a cap worn backwards is a pack.
NOT_WORN = re.compile(r'(player_\w+?_)?(mannequin|chingoatee)')  # shop window dummies, a beard
# The headbands of the barber's hairstyles (Twin Bun & Tied Headband...): they bring hair of their own, so the game takes the
# character's hair off for one, and it doesn't come back. The hairstyles are in Hair & Body.
HAIRSTYLE_PART = (0x5438003C, 'bandanaheadband_')  # MetaPed category (hair accessories), drawable
# Pieces in no color of their own that went on in game and showed nothing, twice; their other colors do show. Nothing in the
# kits tells them from the 1,400 like them that show.
SHOWS_NOTHING = {0x016E474B, 0x21913940, 0x3B2C7C94, 0x44C03DB6, 0x56FE96C3, 0x5C3F1439, 0x67CEEB4C}
# Kits of models the game's model list doesn't have (IS_MODEL_VALID, all kits listed asked in game): the game can't load them.
NO_MODEL = {0x2A45CF89E1C8B2F4}
# Clothes NPCs wear that no list has: the children's, the hidden stand-ins, and models with no name.
CHILD = re.compile(r'(\w+?)_m[ki]1_(\d{3})')
CHILDREN = " (children's)"
TODDLER = {N.name64(m): True for m in ('cs_tomas_toddler', 'cs_tomas_baby', 'cs_kat_baby')}
KIND_NAMES = {'tshirts': 'T-Shirt', 'shorts': 'Shorts', 'hats': 'Hat', 'shoes': 'Shoes', 'socks': 'Socks', 'bodysuits': 'Bodysuit'}
BODYSUITS = 0x908852AF  # MetaPed category with no name: bodysuits by their models
HIDDEN = re.compile(r'invisible_(\w+?)_[mf]')
NO_HOOD = re.compile(r'hat(bucket|fedora|cowboy|campaign|sun|boater|tophat|novelty)_|helmet|masksnovelty_')
NO_HOOD_NAMES = re.compile(r'(Bucket|Cowboy|Boonie|Fedora|Sun|Straw) Hat$|^Andres. Hat$|^(Old Person|Creepy Woman|Hockey|Bigness) Mask$')


def definitions(root):
    """{item: (parent, category, palette, design, tags, [(pack, drawable, materials, template)])} of a kit file's root."""
    defs = {}
    for g in root.get('05269a03', []):
        for d in g['593bc9c3']:
            recs = []
            for x in d['ebacf18c']:
                a = x['e7cb9e1b']
                tex = tuple(sorted((m['6098a50e'], str(m['063fa3f2'])) for m in a['b70a22c1']))
                recs.append((x['3eaddcd7'], a['41acf8eb'], (a['d689b17f'], a['9d1000d8'], a['ead733fc'], tex), a['ead733fc'] == TEMPLATE))
            tags = {m['6098a50e']: tuple(m['063fa3f2']) for m in d['12f85293']}
            defs[d['65121749']] = (d['080eec39'], d['b53667be'], (d['c4d75d79'], d['f4fb3dec'], d['ab5d2a85']), d['e13ebaf8'],
                                   tuple(tags.get(t) for t in (COLOUR, PATTERN, PRINT, GRAPHIC)), recs)
    return defs


def read(path):
    """(file name, its definitions, [(item, pack)] the outfits use)."""
    root = N.Kit(path).root()
    used = [(e['65121749'], e['3eaddcd7']) for g in root.get('9bcf5f90', []) for o in g['593bc9c3'] for e in o['fb5bb20d']]
    return os.path.basename(path).split('.')[0], definitions(root), used


def read_shop(path):
    """The definitions of Jason's and Lucia's own kits (character_kits_streamed.zmt), what the shops sell and more: the same
    structures in another container, read by the same code so that their materials compare."""
    kit = object.__new__(N.Kit)
    kit.d, kit.S, kit.B, _ = psin.load(path)
    return definitions(kit.struct(0x8DCB4CF5, next(b[1] for b in kit.B if b[0] == 0x8DCB4CF5)))


def main():
    kit_dir, items_json, cats_txt, inc, names, out_path, shop_zmt = sys.argv[1:]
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
            if key in NO_MODEL:
                continue
            for i, v in d.items():
                defs.setdefault(i, v)
                definers[i].add(key)
            size[key] = len(d)
            worn.update(used)

    # Jason's and Lucia's own kits: what the shops sell, and pieces and colours of those no shop has. definers has no ped
    # kit for the items only they define, and none is needed.
    for i, v in read_shop(shop_zmt).items():
        defs.setdefault(i, v)

    def chain(item):
        seen = []
        while item in defs and item not in seen:
            seen.append(item)
            item = defs[item][0]
        return seen

    def record(item, pack):
        """The record (item, pack) loads: its own, or its nearest ancestor's that has that pack. An item's own records can
        be for some of its packs only (a hoodie's for the hood up), so the first ancestor with any isn't enough."""
        return next((r for i in chain(item) for r in defs[i][5] if r[0] == pack), None)

    def packs_of(item):
        """The packs an item has, but for those only a template has."""
        return sorted({r[0] for i in chain(item) for r in defs[i][5] if r[1] and not record(item, r[0])[3]})

    def shown(item, pack):
        """(drawable, materials) of (item, pack): an item whose own record is empty takes its parent's, and a pack it
        doesn't have is its plain one. A template's only when there is nothing else."""
        recs = [r for i in chain(item) for r in defs[i][5] if r[1]]
        for r in sorted(recs, key=lambda r: (r[3], r[0] != pack, r[0] != N.BASE_PACK))[:1]:
            if r[0] in (pack, N.BASE_PACK):
                return r[1], r[2]
        return 0, None

    def drawable(item, pack):
        return shown(item, pack)[0]

    def colour(item):
        """Its own. An item that sets none of that and has no record either shows the one of the item it's made from; with a
        record of its own it's the plain piece (in game, 2026-12-26)."""
        for i in chain(item):
            _, _, palette, design, tags, _ = defs[i]
            palette = None if palette in NO_PALETTE else palette
            if palette or design:
                return palette, design, tags[3]
            if any(tags):
                return ('tags',) + tags
            if defs[i][5]:
                break
        return ('tags',) + (None,) * 4

    def own(item):
        """Not one that only shows another item's colour: thousands of hats and glasses are such a copy for one outfit, with two
        amounts of its own (field 9a289423, 0-255 each), so the item itself is the style."""
        _, _, palette, design, tags, recs = defs[item]
        return bool(recs or design or any(tags) or palette not in NO_PALETTE)

    keys = [k for k in sorted(worn) if k[0] in defs and k[0] not in catalog]
    names4 = re.findall(r'\{"([^"]*)", \d, "', text[text.index('kCats[] = {'):text.index('kStr[')])  # the Wardrobe's categories
    wanted = {r[1] for k in keys for i in chain(k[0]) for r in defs[i][5]} | {drawable(*k) for k in keys} | {drawable(i, p or N.BASE_PACK) for i, p in rows4 | extras}
    records = {r[1] for d in defs.values() for r in d[5]}
    wanted |= records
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
    # A model with no name in the list isn't in the game's files: a piece with one goes on and shows nothing (in game, 28 of
    # 28 with one of them and 2 of 2 with the other).
    names_of = {h: allnames[h] for h in records if h in allnames}
    hoods, no_hood = [], set()
    for i in defs:
        recs = [(q, drawable(i, q)) for q in packs_of(i)]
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

    def clothing(item, h):
        """Whether a drawable is a piece to wear, by npc_kits.py's rules."""
        m = N.DRAWABLE.match(dnames.get(h, ''))
        cat = next((defs[i][1] for i in chain(item) if defs[i][1]), 0)
        return bool(m) and m['body'] not in ('mk1', 'mi1') and N.is_clothing(dnames[h], mcat.get(cat, ''))
    # The listed pieces: their first row (as the menu lists them) and the colours they already come in.
    first, have = {}, set()
    by_row = {(int(r['item'], 16), int(r['pack'], 16)): r for r in listed}
    for r in sorted(listed, key=lambda r: N.NAT(r['variant'])):
        k = (int(r['item'], 16), int(r['pack'], 16))
        p = piece(drawable(*k)) if k in rows4 and k[0] in defs else None
        if p and 'costume head' not in r['variant']:
            first.setdefault(p, k)
    # then the game's kit table: hats and glasses only it has (not its unnamed "Kit Piece" rows, on a page of their own)
    kit_rows = [(int(i, 16), int(p, 16) or N.BASE_PACK) for i, p in re.findall(r'\{0x(\w{8})u, 0x(\w{8})u, \d+, \d+, \d+, \d+, 2\}', text)]
    for i, p in kit_rows:
        q = piece(drawable(i, p)) if i in definers or i in defs and p == N.BASE_PACK else None
        if q:
            first.setdefault(q, (i, p))

    def look(item, pack):
        h, materials = shown(item, pack)
        return (piece(h), materials, colour(item))

    def single(item, pack):
        """One of a pair that goes on as a pair too."""
        cat = next((defs[c][1] for c in chain(item) if defs[c][1]), 0)
        return pack in ONE_SIDE and re.sub('^(alt|proxy|base)', '', mcat.get(cat, '')) in PAIRS and drawable(item, N.BASE_PACK) == drawable(item, pack)
    for i, p in set(by_row) | extras:
        if i in defs and single(i, p):
            continue
        # one shoe of a pair, or a row with no name of its own (Kit Piece 80), isn't the piece
        if i in definers or p == N.BASE_PACK and (i, p) in kit_rows:
            have.add(look(i, p))
    for i in catalog:
        if i in defs:
            have.update(look(i, q) for q in packs_of(i))

    def nearest(p, item, pack):
        """The pack item is listed in: the one worn if it's the best cut already, else the one with the best cut."""
        a = set(dnames.get(drawable(first[p][0], first[p][1] or N.BASE_PACK) if p in first else drawable(item, N.BASE_PACK), '').split('_'))

        def cut(q):
            b = set(dnames.get(drawable(item, q), '').split('_'))
            return 'hu' in b, 'alt' in b, len(a ^ b)
        packs = [q for q in packs_of(item) if piece(drawable(item, q)) == p]
        best = min(packs, key=lambda q: (cut(q), q != N.BASE_PACK, q), default=pack)
        return best if cut(best) < cut(pack) else pack

    # What no outfit wears: every other piece and colour the kits define. An item can be another piece in another of its
    # packs (a tote bag with a second kind of strap), and have none of its own in the plain one, so every pack is looked at.
    strs_of = {int(i, 16): strs[int(n)] for i, n in re.findall(r'\{0x(\w{8})u, \d+, (\d+), \d+, \d+, \d+, \d+\}', text)}
    sold_as = {}
    for i, n in strs_of.items():
        p = piece(drawable(i, N.BASE_PACK)) if i in defs else None
        if p and p[0].startswith('piercinginv'):
            sold_as.setdefault(p, n)  # the parlours' own name for it
    asked = {(i, piece(drawable(i, p))) for i, p in keys if not (record(i, p) or (0, 0, 0, True))[3]}
    for i in sorted(defs, reverse=True):
        for q in sorted(packs_of(i), key=lambda q: (q != N.BASE_PACK, q)) if i not in catalog else []:
            k = (i, piece(drawable(i, q)))
            if k not in asked and not NOT_WORN.match(dnames.get(drawable(i, q), '')):
                asked.add(k)
                keys.append((i, q))
    skipped, looks, other = collections.Counter(), collections.defaultdict(list), collections.Counter()
    listed_rows = rows4 | extras
    listed_pieces = {(i, piece(drawable(i, p or N.BASE_PACK))) for i, p in listed_rows if i in defs and not single(i, p)}
    seen = collections.Counter()
    for i, p in keys:
        n = worn.get((i, p), 0)
        if not record(i, p) and record(i, N.BASE_PACK):
            p = N.BASE_PACK  # worn in a cut the piece doesn't have: the game takes its plain one
        if (i, piece(drawable(i, p))) in listed_pieces:
            skipped['listed'] += 1
        elif not record(i, p):
            skipped['no record'] += 1
        elif record(i, p)[3]:
            skipped['a template'] += 1
        elif not drawable(i, p):
            skipped['no model at all (skin layers, make-up)'] += 1
        elif not dnames.get(drawable(i, p)) and any(dnames.get(r[1]) or allnames.get(r[1]) for c in chain(i) for r in defs[c][5]):
            skipped['a model the game has no file for'] += 1
        elif not dnames.get(drawable(i, p)):
            skipped["not named as a person's piece (animals, heads, eyes)"] += 1
            other[mcat.get(next((defs[c][1] for c in chain(i) if defs[c][1]), 0), '?')] += 1
        elif not clothing(i, drawable(i, p)):
            skipped['not clothing (hair, beards, nails...)'] += 1
        elif i in SHOWS_NOTHING:
            skipped['shows nothing in game'] += 1
        elif dnames[drawable(i, p)].startswith(HAIRSTYLE_PART[1]) and HAIRSTYLE_PART[0] == next((defs[c][1] for c in chain(i) if defs[c][1]), 0):
            skipped["part of a barber's hairstyle"] += 1
        else:
            if p in ONE_SIDE and drawable(i, N.BASE_PACK) == drawable(i, p):
                p = N.BASE_PACK
            p = nearest(piece(drawable(i, p)), i, p)
            k = look(i, p)
            if k in have:
                skipped['a colour a listed piece has'] += 1
            else:
                seen['worn' if n else 'not worn'] += 1
                looks[k].append((own(i), n, p == N.BASE_PACK, -i, p))
    same_name, by_name = {}, {}  # the parlours have both Earlobe Studs under one name: one row here too
    for p in sorted(sold_as):
        same_name[p] = by_name.setdefault((sold_as[p], p[1]), p)
    models = collections.defaultdict(list)
    for k, v in looks.items():
        _, _, _, i, p = max(v)
        tags = defs[-i][4]
        models[first.get(k[0]) or same_name.get(k[0], k[0])].append((tuple(t or (0,) for t in tags), -sum(x[1] for x in v), -i, p))
    # Kits: one the catalog's pieces are already pinned by first, then the one that defines the most items.
    kits, rows = {}, []
    for m in sorted(models, key=lambda m: (len(m), m)):  # the listed pieces, then the new ones
        rows.append((m, [(i, p, max(definers[i], key=lambda f: (pinned[f] > 0, size[f], f), default=None)) for _, _, i, p in sorted(models[m])]))
    for f in sorted({f for _, v in rows for _, _, f in v if f is not None}):
        kits[f] = len(kits)
    # The game's kit table lists each color of a hat as a piece of its own; kKitAlts says which share a model, but for these.
    table = [(int(i, 16), int(p, 16)) for i, p in re.findall(r'\{0x(\w{8})u, 0x(\w{8})u, -?\d+, \d+, \d+, \d+, 2\}', text)]
    alts = {}
    for i, p, a in re.findall(r'\{0x(\w{8})u, 0x(\w{8})u, 0x(\w{8})u\}', text):
        alts.setdefault((int(i, 16), int(p, 16)), int(a, 16))
    holders = {alts[k] for k in table if k in alts}
    same = []
    for i, p in table:
        if not definers.get(i):
            continue
        up_ = [a for a in chain(i)[1:] if a in defs and drawable(a, p) == drawable(i, p)] if (i, p) not in alts else []
        if up_:
            same.append((i, p, next((a for a in up_ if a in holders), up_[-1])))
    same.sort()
    # Listed styles the game takes and shows nothing of: a template, by its own item and by every other one kKitAlts has.
    shows = {(i, r[0]) for i, d in defs.items() for r in d[5] if not r[3]}
    others = collections.defaultdict(list)
    for i, p, a in re.findall(r'\{0x(\w{8})u, 0x(\w{8})u, 0x(\w{8})u\}', text):
        others[(int(i, 16), int(p, 16))].append(int(a, 16))
    blank = sorted(k for k in rows4 if not any((i, k[1]) in shows for i in [k[0]] + others[k]))
    total = sum(len(v) for _, v in rows)
    new = [(m, v) for m, v in rows if len(m) == 3]
    rows_ = [(m, v) for m, v in rows if len(m) == 2]
    skipped['defined in no ped kit'] = sum(k[0] not in defs and k[0] not in catalog for k in worn)
    skipped['in the catalog'] = sum(k[0] in catalog for k in worn)
    print("not named as a person's piece, by category:", dict(other), file=sys.stderr)
    print(len(rows_), 'listed pieces,', sum(len(v) for m, v in rows_ if m in rows4), 'colours on NPC kit pieces,', sum(len(v) for m, v in rows_ if m not in rows4),
          'on kit table pieces,', len(new), 'new pieces with', sum(len(v) for _, v in new), 'colours', file=sys.stderr)
    print(len(files), 'kits,', len(rows), 'pieces,', total, 'colours,', len(kits), 'kits to pin,', len(hoods), 'hoods up,', len(no_hood), 'pieces for no hood,', len(same), 'kit pieces by model,', len(blank), 'styles that never show; listed', dict(seen), 'skipped', dict(skipped), file=sys.stderr)
    # Names for Wearing Now: NPCs wear many listed styles by another item, one no list has, and a
    # few items are another piece in another pack. Each such (item, pack) gets the listed
    # style with the same model, materials and colour: first one that has the same tags too, then any, then the same piece in
    # another cut (a style is listed in one cut only). What has no listed style (children's clothes) is named by its model.
    alt_of = {a for v in others.values() for a in v}
    has_name = catalog | {i for i, _ in listed_rows} | alt_of | {i for _, v in rows for i, _, _ in v}
    blank_ = set(blank)

    def inherited(item):
        return tuple(next((defs[c][4][t] for c in chain(item) if defs[c][4][t]), None) for t in range(4))

    def alike(item, pack):
        """What two items share when they're one style, the closest likeness first."""
        k = shown(item, pack) + (colour(item),)
        return (k + (defs[item][4], inherited(item)), k + (defs[item][4],), k, look(item, pack))
    by_like = ({}, {}, {}, {})
    named_rows = [k for k in sorted(rows4) if k not in blank_] + kit_rows + [(i, p) for _, v in rows for i, p, _ in v]
    named_rows += [k for k in sorted(extras) if k[0] in defs and k not in kit_rows]  # Jason's and Lucia's story clothes
    ones = [k for k in named_rows if k[0] in defs and single(*k)]  # last: a pair isn't named by one shoe of it
    order = [(i, p, p) for i, p in named_rows if (i, p) not in ones]
    order += [(i, 0, q) for i in sorted(catalog & set(defs)) for q in packs_of(i)]  # the catalog has no packs
    for i, p, q in order + [(i, p, p) for i, p in ones]:
        if i in defs and drawable(i, q) in dnames:
            for d, k in zip(by_like, alike(i, q)):
                d.setdefault(k, (i, p))

    styles, first_row = set(named_rows), {}
    for i, p in re.findall(r'\{0x(\w{8})u, 0x(\w{8})u, -?\d+, \d+, \d+, \d+, \d\}', text) + [('%08X' % i, '%08X' % p) for _, v in rows for i, p, _ in v]:
        first_row.setdefault(int(i, 16), int(p, 16) or N.BASE_PACK)

    def style_of(item, pack):
        return next((d[k] for d, k in zip(by_like, alike(item, pack)) if k in d), None)
    worn_as, worn_named, how = [], {}, collections.Counter()
    for i, p in sorted(worn):
        if i not in defs or i in catalog or (i, p) in styles or i in has_name and (i not in first_row or piece(drawable(i, p)) == piece(drawable(i, first_row[i]))):
            continue  # an item with a row can be another piece in another pack (work pants, and the boilersuit they're part of)
        h = drawable(i, p)
        name = dnames.get(h) or allnames.get(h) or ''
        cat = next((defs[c][1] for c in chain(i) if defs[c][1]), 0)
        kind = 'bodysuits' if cat == BODYSUITS else re.sub('^(alt|proxy|base)', '', mcat.get(cat, ''))
        m, gone = None if i in has_name else CHILD.match(name), None if i in has_name else HIDDEN.match(name)
        if h in dnames and clothing(i, h):
            as_ = style_of(i, p)
            as_ = as_ or style_of(i, nearest(piece(h), i, p))
            if as_:
                worn_as.append((i, p) + as_)
                how['a style'] += 1
            else:
                how['by its model'] += 1
                worn_named[i] = PN.piece_name(piece(h)[0], piece(h)[2])
        elif m and N.is_clothing(m[1] + '_mr1_' + m[2], kind):
            how["children's"] += 1
            worn_named[i] = PN.piece_name(m[1], m[2]) + CHILDREN
        elif gone and PN.family_known(gone[1]):
            how['invisible'] += 1
            worn_named[i] = PN.family_name(gone[1]) + ' (invisible)'
        elif not name and kind in KIND_NAMES and i not in has_name:
            how['a model with no name'] += 1
            worn_named[i] = KIND_NAMES[kind] + (CHILDREN if all(TODDLER.get(f) for f in definers[i]) else '')
        else:
            how['not clothing'] += 1
            if kind in N.METAPED_TO_WARDROBE:
                how['not clothing, category ' + kind] += 1
    print('worn by an item no list has:', len({r[0] for r in worn_as}), 'items named by a style,', len(worn_named), 'by their model;', dict(how), file=sys.stderr)
    with open(out_path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('// GENERATED by tools/re/wardrobe_audit/scripts/npc_colours.py from the game\'s ped kits. Do not edit by hand.\n'
                '// %d colours and prints NPCs wear of %d Extra Pieces. {item, pack of the piece\'s first row in kExtras, its colours}\n' % (total, len(rows)))
        f.write('// Rows of the game\'s kit table (kind 2) are in here too: their piece has no NPC kit row.\n')
        f.write('static const ColourModel kColourModels[] = {\n')
        for (i, p), v in rows_:
            f.write('    {0x%08Xu, 0x%08Xu, %d},\n' % (i, p, len(v)))
        f.write('};\n// Pieces NPCs wear that had no row in Extra Pieces. {name, variant (its place in kStr), Wardrobe category, gender, its colours}\n'
                'static const NewPiece kNewPieces[] = {\n')
        for (fam, body, idx), v in new:
            cat = N.wardrobe_category(mcat.get(next((defs[c][1] for c in chain(v[0][0]) if defs[c][1]), 0), ''), fam)
            f.write('    {"%s", %d, %d, %d, %d},\n' % (sold_as.get((fam, body, idx)) or PN.piece_name(fam, idx), strs.index(N.BODY_NOTE.get(body, '')), names4.index(cat), 1 if body[0] == 'm' else 2, len(v)))
        f.write('};\n// {item, pack, the kit that defines it (kColourKits; 65535: Jason\'s and Lucia\'s own, always there)}, piece by piece: kColourModels\', then kNewPieces\'\nstatic const ExtraColour kColours[] = {\n')
        flat = ['{0x%08Xu, 0x%08Xu, %d}' % (i, p, kits.get(k, 0xFFFF)) for _, v in rows for i, p, k in v]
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
        f.write('};\n// {item, pack} of the listed styles that never show: templates the game only makes other items from\nstatic const KitStyle kBlank[] = {\n')
        flat = ['{0x%08Xu, 0x%08Xu}' % k for k in blank]
        for n in range(0, len(flat), 6):
            f.write('    ' + ', '.join(flat[n:n + 6]) + ',\n')
        f.write('};\n// {item, pack} NPCs wear that no list has, and the listed style it is (pack 0: a catalog piece). Only its name comes from here\nstatic const WornAs kWornAs[] = {\n')
        flat = ['{0x%08Xu, 0x%08Xu, 0x%08Xu, 0x%08Xu}' % k for k in worn_as]
        for n in range(0, len(flat), 3):
            f.write('    ' + ', '.join(flat[n:n + 3]) + ',\n')
        f.write('};\n// the same for what has no listed style: {item, name}\nstatic const WornNamed kWornNamed[] = {\n')
        for i, n in sorted(worn_named.items()):
            f.write('    {0x%08Xu, "%s"},\n' % (i, n))
        f.write('};\n')


if __name__ == '__main__':
    main()

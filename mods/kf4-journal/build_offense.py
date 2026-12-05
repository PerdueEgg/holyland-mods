"""Builds journal_offense.json: the most each enemy deals of each damage type, for the Bestiary's Offense list.

Reads the game's param/chr.prm (each type's attacks) and param/magic.prm (the spells' hits) from an extracted disc:

    python3 build_offense.py <extracted disc>/dat/param journal.json journal_offense.json

An attack's numbers are its strengths: what reaches the player before their defense and stats take their share
(Attack_HitPlayer: damage = strength^2 / (strength + 1.3 * defense + (power or magic + 1) / 3)). Each type gets the
highest strength of each of the nine damage types over every attack it can use:

- melee: the three melee records (EntityParams.melee_attacks), each of their three hit parts that is active
  (first_frame not 0); a record is used when its weight is not 0, or when the type's own code uses it anyway
  (FORCED_MELEE)
- ranged: the three ranged records' launches (frame not 0), when the record's weight is not 0, each launch a spell of
  magic.prm whose hit checks that can hit the player count (target bit 1)
- spells the type's own code launches whatever the records say (CODE_SPELLS)

The special cases come from the decompilation's enemy code (src/game/enemy/*.c), by entity type handler
(EntityParams.entity_type, entity_type_handlers in entity/entity_types.c).
"""
import json
import struct
import sys

TYPES = 243
RECORD = 0x450
ELEMENTS = ["slash", "blunt", "stab", "fire", "earth", "wind", "water", "light", "dark"]

# handler -> melee records its code uses whatever their weight
FORCED_MELEE = {
    25: [1],  # Critter: part 0 of record 1 in its leap (critter.c)
    33: [1],  # Sentinel: record 1 when the player is behind it (sentinel.c, Sentinel_MeleeAttack1)
    56: [2],  # Greater Demon: the third record as it dives at the player (greater_demon.c)
    76: [1],  # Giant Beetle: record 1 in its ranged attack 0, when that is used (giant_beetle.c)
}
# handler -> spells (magic.prm entries) its code launches: numbers, or a field of the type's record
CODE_SPELLS = {
    32: ["pitch_limit_deg"],             # Lava Face (lava_face.c)
    80: ["pitch_limit_deg", 0xCD],       # Fadin (fadin.c)
    79: ["pitch_limit_deg"],             # Master Fadin (master_fadin.c)
    53: [0xCA, 0xC9],                   # Dark Sorcerer (dark_sorcerer.c)
    65: [0xD0],                         # Skull (skull.c)
    18: ["type_param_1"],                # Acid Crawler (acid_crawler.c)
    52: ["ranged0_unk10"],               # Dark Puppet (dark_puppet.c)
    47: ["ranged0_unk10"],               # Ice Golem (ice_golem.c), in its ranged attack 0
    61: ["ranged0_launch0"],             # Ancient King (ancient_king.c)
}
# handler -> extra strengths its code gives its melee records while it runs: element, field of the record
CODE_MELEE_EXTRA = {
    64: [("dark", "far_distance")],      # Dark Knight: dark on its sword while powered (dark_knight.c)
}


def s16s(data, at, n):
    return list(struct.unpack_from("<%dh" % n, data, at))


def main():
    folder, journal_path, out_path = sys.argv[1:4]
    chr_prm = open(folder + "/chr.prm", "rb").read()
    magic = open(folder + "/magic.prm", "rb").read()
    journal = json.load(open(journal_path))

    def spell(entry):
        best = [0] * 9
        if not 0 <= entry < 256:
            return best
        for k in range(3):
            at = entry * 0x110 + 0x34 + k * 0x28
            if magic[at + 0x23] & 1:  # (can hit the player)
                best = [max(a, b) for a, b in zip(best, s16s(magic, at, 9))]
        return best

    def offense(t):
        base = t * RECORD
        handler = chr_prm[base + 2]
        fields = {
            "pitch_limit_deg": struct.unpack_from("<h", chr_prm, base + 0x430)[0],
            "far_distance": struct.unpack_from("<h", chr_prm, base + 0x438)[0],
            "type_param_1": struct.unpack_from("<h", chr_prm, base + 0x43C)[0],
            "ranged0_unk10": chr_prm[base + 0x3D8 + 0x10],
            "ranged0_launch0": chr_prm[base + 0x3D8 + 0x10],
        }
        best = [0] * 9
        ranged_weights = [chr_prm[base + 0x3D8 + r * 0x1C] for r in range(3)]
        for r in range(3):
            record = base + 0x240 + r * 0x88
            used = chr_prm[record] != 0 or r in FORCED_MELEE.get(handler, [])
            if handler == 76 and r == 1:
                used = ranged_weights[0] != 0
            if not used:
                continue
            for p in range(3):
                part = record + 0x10 + p * 0x28
                first_frame = struct.unpack_from("<H", chr_prm, part + 0x24)[0]
                if first_frame == 0 and not (handler == 25 and r == 1):
                    continue
                strengths = s16s(chr_prm, part, 9)
                if any(strengths):
                    for element, field in CODE_MELEE_EXTRA.get(handler, []):
                        i = ELEMENTS.index(element)
                        strengths[i] = max(strengths[i], fields[field])
                best = [max(a, b) for a, b in zip(best, strengths)]
        for r in range(3):
            if ranged_weights[r] == 0:
                continue
            for launch in range(3):
                entry, _bone, frame = struct.unpack_from("<BBH", chr_prm, base + 0x3D8 + r * 0x1C + 0x10 + launch * 4)
                if frame != 0:
                    best = [max(a, b) for a, b in zip(best, spell(entry))]
        for source in CODE_SPELLS.get(handler, []):
            entry = fields[source] if isinstance(source, str) else source
            best = [max(a, b) for a, b in zip(best, spell(entry))]
        return best

    types = sorted({e["type"] for e in journal["bestiary"]})
    out = {"_about": "The most each enemy type deals of each damage type, before the player's defense "
                     "(build_offense.py, from param/chr.prm and param/magic.prm). Order: " + ", ".join(ELEMENTS),
           "offense": {}}
    for t in types:
        out["offense"][str(t)] = offense(t)
    with open(out_path, "w") as f:
        json.dump(out, f, indent=1)
        f.write("\n")


if __name__ == "__main__":
    main()

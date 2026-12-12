"""
Damage calculation for Shin Megami Tensei: Devil Summoner (Saturn), rewritten from
observed behaviour of the game's own routine (COMBAT.BIN 0x06030150), verified
against it in an emulator (see check_damage.py).

All game constants are READ FROM YOUR OWN extracted files at run time; none are
stored in this repository.

Covered: plain physical, physical skill with power, magic; stat-stage buffs and
debuffs; moon-phase behaviour type; elemental resistance lookup for demon
defenders; the "defending" halving.
Also covered (resist_lookup): human defenders' resistances taken from worn
equipment, the status overrides, and the outcome byte (none / null / drain / repel).
Also covered: the hit check (hit_threshold), the game's random number generator
(lcg_next) and the random spread applied to damage (spread).
Not covered yet: the second hit-check variant (COMBAT.BIN 0x0602FE30, used when the
battle flag byte at 0x06080820 has bit 0x40 set) and what sets the damage
multiplier byte at 0x0607C228.
"""
import os
import struct

BASE = 0x06020000


def f32(x):
    return struct.unpack(">f", struct.pack(">f", x))[0]


def idiv(a, b):
    if b == 0:
        return 0
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


class Tables:
    """Reads the lookup tables the game keeps inside COMBAT.BIN and DVLMAP.BIN."""

    def __init__(self, extracted_dir):
        combat = open(os.path.join(extracted_dir, "COMBAT.BIN"), "rb").read()
        self.devils = open(os.path.join(extracted_dir, "DEVILS.BIN"), "rb").read()
        self.dvlmap = open(os.path.join(extracted_dir, "DVLMAP.BIN"), "rb").read()
        self.magtbl = open(os.path.join(extracted_dir, "MAGTBL.BIN"), "rb").read()
        p = os.path.join(extracted_dir, "ITEMTBL.BIN")
        self.itemtbl = open(p, "rb").read() if os.path.exists(p) else b""

        def at(addr, n):
            return combat[addr - BASE: addr - BASE + n]

        self.stage = list(at(0x0602EDE0, 8))                      # eighths
        raw = at(0x0602EEC1, 15 * 9)                              # sixteenths
        self.moon = [list(raw[i * 9:(i + 1) * 9]) for i in range(15)]
        self.aff = list(at(0x0602EEB4, 13))                       # code -> byte
        self.resist_off = 0x20EF00 - 0x20B000

    def spell_power(self, row):
        return self.magtbl[row * 8 + 1]

    def moon_type(self, demon_id):
        return self.devils[demon_id * 44 + 23]

    def resist_profile(self, demon_id):
        return self.devils[demon_id * 44 + 24]

    def affinity_tenths(self, demon_id, element):
        p = self.resist_profile(demon_id)
        b = self.dvlmap[self.resist_off + p * 10 + (element >> 1)]
        code = (b & 15) if (element & 1) else (b >> 4)
        return self.aff[code] & 63


    def profile_nibble(self, profile, element):
        b = self.dvlmap[self.resist_off + profile * 10 + (element >> 1)]
        return (b & 15) if (element & 1) else (b >> 4)

    def item_profile(self, equip_byte):
        """Resistance profile an equipped item gives: byte 3 of its ITEMTBL row.
        The stored equipment byte is (item number - 20); row = byte - 1."""
        i = (equip_byte - 129 + 128) * 8 + 3
        return self.itemtbl[i] if 0 <= i < len(self.itemtbl) else 0

    def resist_lookup(self, element, kind, demon_id=0, flags=0, equip=(0, 0, 0, 0),
                      status_word=0):
        """Port of COMBAT.BIN 0x0603D1C4.
        kind: defender flag 0x00 human, 0x40 enemy demon, 0x80 party demon, 0xC0 other.
        demon_id: the demon's record number (kinds 0x40/0x80).
        flags: the fighter's status word at +20 (demons) / +24 (humans).
        equip: the four worn-item bytes of a human (+69..+72).
        status_word: the side's barrier bits (word at 0x0609FA54 + 2*side).
        Returns (table byte, outcome, barrier bits that get used up).
        outcome: 0 normal, 0x40 no damage, 0x80 repel, 0xC0 drain (top two bits of
        the byte; confirmed against the game's own description text, see docs)."""
        used = 0
        if kind == 0xC0:
            code = self.profile_nibble(0, element)
        elif kind == 0:
            if flags & 0x400:
                code = self.profile_nibble(32, element)
            elif flags & 0x200:
                code = self.profile_nibble(33, element)
            else:
                code = 0xFF
                for b in equip:
                    if b:
                        code = min(code, self.profile_nibble(self.item_profile(b), element))
                if code == 0xFF:
                    code = 6 if element == 7 else 10
        else:
            prof = self.resist_profile(demon_id)
            if flags & 0x400:
                prof = 32
            if flags & 0x200:
                prof = 33
            code = self.profile_nibble(prof, element)
        if status_word and 0 <= element - 1 <= 7:
            bit = {0: 0x100, 1: 0x200, 4: 0x400, 6: 0x1000, 7: 0x1000}.get(element - 1, 0)
            if bit and status_word & bit:
                used = bit
                code = 6
        if status_word & (0x80 if element > 11 else 0x40):
            code = 4
        byte = self.aff[code]
        return byte, byte & 0xC0, used


# Labels I worked out by comparing the profile table with the game's own resistance
# description text (see docs/damage.md). Element 0 is always neutral; 10, 12-14 are
# not pinned down.
ELEMENT_NAMES = {
    1: "Fire", 2: "Ice", 3: "Elec", 4: "Force", 5: "Psy", 6: "Mind", 7: "Expel",
    8: "Death", 9: "Magic", 11: "Nerve", 15: "Gun", 16: "Demon attack",
    17: "Rush", 18: "Skill", 19: "Sword",
}
# resistance code -> (kind, factor in tenths)
RESIST_CODES = {
    0: ("drain", 10), 1: ("drain", 5), 2: ("drain", 2),
    3: ("repel", 10), 4: ("repel", 5), 5: ("repel", 2),
    6: ("null", 0), 7: ("resist", 1), 8: ("resist", 5), 9: ("resist", 7),
    10: ("normal", 10), 11: ("weak", 15), 12: ("weak", 30),
}


def staged(value, stage_index, tables):
    return (value * tables.stage[stage_index]) // 8


def damage(kind, attack, power, defense, magic_defense, moon_mult16, aff_tenths=10,
           defending=False):
    """kind 3/16 = magic, 1 = physical skill with a power value, else plain physical.
    attack: attacker's power for this kind AFTER stage modification.
    defense: defender's defense after stage modification (physical).
    magic_defense: defender's sixth derived number (divisor for magic).
    moon_mult16: moon-phase multiplier in sixteenths."""
    if kind in (3, 16):
        r = f32(float(idiv(attack * power, magic_defense)))
    else:
        if defense == 0:
            return 0          # the game's float divide by zero ends up as 0 damage
        base = attack * (attack / 4.0 + 4.0)
        r = f32(base / float(defense))
        if kind == 1:
            d1 = r
            t = f32(r * f32(float(power)))
            r = f32(d1 + t / 100.0)
    r = f32(r * (moon_mult16 / 16.0))
    r = f32(f32(r * f32(float(aff_tenths))) / 10.0)
    if defending:
        r = f32(r / 2.0)
    v = int(r)
    return 9999 if v > 9998 else v


def staged_signed(value, mult_eighths):
    """Same as staged() but for values that can be negative (rounds toward zero)."""
    x = value * mult_eighths
    return (x + 7 if x < 0 else x) >> 3


def lcg_next(state):
    """The game's random number generator (COMBAT.BIN 0x0602A960).
    Returns (new_state, value); value is 0..32768. Byte rolls use value & 0xFF."""
    new = (state * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
    return new, ((new >> 16) & 0xFFFF) + ((new >> 15) & 1)


def spread(dmg, mult, rand_value):
    """Random spread on a damage number (COMBAT.BIN 0x06030090).
    mult is the byte at 0x0607C228 (values above 3 count as 1). Damage is
    multiplied by it, then reduced by up to 12.5 percent."""
    if dmg < 0:
        return dmg
    if mult > 3:
        mult = 1
    d = (dmg * mult) & 0xFFFF
    if d & 0x8000:
        d -= 0x10000
    x = (rand_value * d) & 0xFFFFFFFF
    if x & 0x80000000:
        x -= 1 << 32
    x = ((x >> 2) & 0xFFFFFFFF) >> 16 & 0xFFFF
    if x & 0x8000:
        x -= 0x10000
    return d - x


def hit_threshold(kind, acc, stat3, stat2, d_eva, d_stat, d_status):
    """Hit check (COMBAT.BIN 0x0602FBD8). Returns None if the attack always hits,
    otherwise the threshold: it hits when (random value & 0xFF) >= threshold, and a
    threshold above 254 always misses.
    acc: attacker's accuracy number (+30, or +34 for non-melee human attacks), already
         stage-modified; stat3/stat2: attacker's stat bytes at fighter +46/+45
         (humans +50/+49) as signed bytes, stat3 stage-modified.
    d_eva: defender's evasion number (+34 for demons, +38 for humans).
    d_stat: defender's stat byte (+45 demons, +49 humans), signed.
    d_status: defender's status word; any of the bits 0x36F0 means automatic hit.
    kind 3 (spell) uses the stat bytes, everything else the derived numbers."""
    if d_status & 0x36F0:
        return None
    def w16(v):
        return ((v + 0x8000) & 0xFFFF) - 0x8000

    if kind == 3:
        t = (stat3 + 3 >> 2) if stat3 < 0 else stat3 >> 2
        r2 = w16(2 * d_stat - (t + stat2) + 40)
        r1 = r2 * 2
    else:
        r2 = w16(d_eva - acc + 16)
        r1 = (r2 * r2) >> 5
    if r2 < 0:
        return None
    r1 = ((r1 + 0x8000) & 0xFFFF) - 0x8000
    return r1

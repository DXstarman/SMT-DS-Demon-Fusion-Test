# MAGTBL.BIN

2,048 bytes of 8-byte rows, loaded at `0x209800`.
**Row = spell slot - 20.** Slots 21-254 are rows 1-234. Row 0 is empty.

| Byte | Meaning | Status |
|---|---|---|
| 0 | type/element (21 fire, 22 ice, 23 electric, 24 force, 25 psychic, 27 expel, 28 death, 31-33 physical) | partly confirmed |
| 1 | power | confirmed |
| 2 | targeting bits | unknown |
| 3 | cost: MP for table rows 1-159, percent of the caster's max HP for rows 160 and up (physical skills) | confirmed in COMBAT.BIN |
| 4 | effect group (01 attack magic, 02 physical, 05 ailment, 81-8B heal/buff, 0E enemy only, FF none) | inferred |
| 6-7 | ailment bits: byte 7 = 80 freeze, 40 shock, 20 sleep, 10 bind, 08 panic, 04 happy, 02 poison, 01 close; byte 6 = 20 stone, 10 paralyze, 04 mirror, 02 card, 01 charm (80 death/expel?) | inferred |

Names are in `MAGNAME.DAT` (glyph codes, see disc-and-memory.md).
Demon records point at spells by **row**, not slot.

## Names and element numbers (new)
- English spell names are plain ASCII in the patched `COMBAT.BIN`: 16-byte entries from `0x39D0`,
  entry = MAGTBL row (row 1 = Agi, row 9 = Zio, row 46 = Dia, row 223 = Escape).
- Byte 0 is hexadecimal; `byte0 - 0x20` is the element number used by the resistance table
  (0x21 fire = 1 ... 0x29 = 9; physical skills 0x31-0x33 give 17-19, plausible but not traced yet).

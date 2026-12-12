/* Battle core for the Devil Summoner (Saturn) port. Original code.
 * All game constants are read from the player's own extracted files at run time. */
#ifndef DS_CORE_H
#define DS_CORE_H
#include <stdint.h>
#include <stddef.h>

#define DS_COMBAT_BASE 0x06020000u

typedef struct {
    uint8_t *combat;  size_t combat_len;   /* COMBAT.BIN: small lookup tables live inside it */
    uint8_t *devils;  size_t devils_len;   /* DEVILS.BIN */
    uint8_t *dvlmap;  size_t dvlmap_len;   /* DVLMAP.BIN (resistance profiles at 0x3F00) */
    uint8_t *magtbl;  size_t magtbl_len;   /* MAGTBL.BIN */
    uint8_t *itemtbl; size_t itemtbl_len;  /* ITEMTBL.BIN */
} ds_tables;

/* Loads the five files from a folder. Returns 0 on success. */
int  ds_load(ds_tables *t, const char *dir);
void ds_free(ds_tables *t);

/* Derived combat numbers from level and the six stats (verified against the game). */
typedef struct { int atk28, acc30, def32, eva34, mag36, mdef38, byte42; } ds_derived;
void ds_derive(int level, const int stat[6], ds_derived *out);

/* Resistance lookup. kind: 0 human, 0x40 enemy demon, 0x80 party demon, 0xC0 other.
 * outcome (top two bits): 0 normal, 0x40 none, 0x80 repel, 0xC0 drain. */
typedef struct { int table_byte; int outcome; int used_bits; } ds_resist;
ds_resist ds_resist_lookup(const ds_tables *t, int element, int kind, int demon_id,
                           int flags, const int equip[4], int status_word);

/* Damage. kind 3/16 magic, 1 physical skill with power, else plain physical. */
int ds_damage(const ds_tables *t, int kind, int attack, int power, int defense,
              int magic_defense, int moon_mult16, int aff_tenths, int defending);

/* Hit check. Returns -1 for an automatic hit, otherwise the threshold:
 * the attack hits when (random & 0xFF) >= threshold; above 254 always misses. */
int ds_hit_threshold(int kind, int acc, int stat3, int stat2, int d_eva, int d_stat,
                     int d_status);

/* Random numbers and damage spread. */
uint32_t ds_lcg_next(uint32_t *state);              /* returns 0..32768 */
int ds_spread(int dmg, int mult, uint32_t rand_value);

/* Table helpers. */
int ds_spell_power(const ds_tables *t, int row);
int ds_demon_resist_profile(const ds_tables *t, int demon_id);
int ds_demon_moon_type(const ds_tables *t, int demon_id);

/* English names, read from the player's own PATCHED COMBAT.BIN (plain text, 16-byte entries:
 * demons from file offset 0x1400 by record number - 1, spells from 0x39D0 by MAGTBL row).
 * Returns buf. If the file has no readable name there (for example the unpatched Japanese file),
 * a fallback like "Demon 12" / "Spell 7" is written instead. buf must hold at least 20 bytes. */
const char *ds_demon_name(const ds_tables *t, int demon_id, char *buf);
const char *ds_spell_name(const ds_tables *t, int row, char *buf);

#endif

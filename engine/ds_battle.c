#include "ds_battle.h"
#include <string.h>

static int u16be(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static int s8(int v) { return (int8_t)v; }

void ds_battle_init(ds_battle *b, ds_tables *t, uint32_t seed) {
    memset(b, 0, sizeof *b);
    b->t = t; b->rng = seed;
}

int ds_battle_add_demon(ds_battle *b, int side, int demon_id) {
    if (demon_id < 1 || (size_t)(demon_id + 1) * 44 > b->t->devils_len) return -1;
    for (int i = 0; i < DS_MAX_UNITS; i++) {
        if (b->unit[i].active) continue;
        const uint8_t *r = b->t->devils + demon_id * 44;
        ds_unit *u = &b->unit[i];
        memset(u, 0, sizeof *u);
        u->active = 1; u->side = side; u->demon_id = demon_id; u->level = r[0];
        for (int k = 0; k < 6; k++) u->stat[k] = r[12 + k];
        u->max_hp = u->hp = u16be(r + 6);
        u->max_mp = u->mp = u16be(r + 10);
        /* Spell rows are DEVILS bytes 35-39. Bytes 33-34 almost never match any spell and are not spells
         * (checked against a fan tool: 494 of 748 slots in 35-39 match, 10 of 500 in 33-34). */
        for (int k = 0; k < 5; k++) u->spells[k] = r[35 + k];
        ds_derive(u->level, u->stat, &u->d);
        return i;
    }
    return -1;
}

static int unit_ok(const ds_battle *b, int i) {
    return i >= 0 && i < DS_MAX_UNITS && b->unit[i].active;
}

/* Resistance lookup flag for a demon: 0x40 enemy-side demon, 0x80 party-side demon. */
static ds_resist resist_of(ds_battle *b, const ds_unit *def, int element) {
    int none[4] = {0, 0, 0, 0};
    return ds_resist_lookup(b->t, element, def->side == DS_SIDE_PARTY ? 0x80 : 0x40,
                            def->demon_id, def->status, none, 0);
}

/* Shared resolution once the move's kind, power and element are known.
 * VERIFIED pieces: hit threshold, damage, resistance factor/outcome, spread, random numbers.
 * PLACEHOLDERS: moon phase (flat), spread multiplier (1), repel and drain consequences. */
static ds_result resolve(ds_battle *b, int ai, int ti, int kind, int power, int element,
                         int cost_mp) {
    ds_result r; memset(&r, 0, sizeof r);
    ds_unit *a = &b->unit[ai], *d = &b->unit[ti];
    r.element = element; r.mp_spent = cost_mp;
    a->mp -= cost_mp;

    int thr = ds_hit_threshold(kind == 3 ? 3 : 0, a->d.acc30, a->stat[2], a->stat[1],
                               d->d.eva34, s8(d->stat[1]), d->status);
    if (thr >= 0) {
        uint32_t roll = ds_lcg_next(&b->rng);
        if (thr > 254 || (int)(roll & 0xFF) < thr) { r.hit = 0; return r; }
    }
    r.hit = 1;

    ds_resist rs = resist_of(b, d, element);
    r.outcome = rs.outcome;
    int aff = rs.table_byte & 0x3F;
    int attack = (kind == 3) ? a->d.mag36 : a->d.atk28;
    int dmg = ds_damage(b->t, kind, attack, power, d->d.def32, d->d.mdef38, 16, aff, d->defending);
    dmg = ds_spread(dmg, 1, ds_lcg_next(&b->rng));

    if (rs.outcome == 0x40) {            /* no damage */
        dmg = 0;
    } else if (rs.outcome == 0xC0) {     /* drain: target recovers (PLACEHOLDER amount rule) */
        int heal = dmg; if (d->hp + heal > d->max_hp) heal = d->max_hp - d->hp;
        d->hp += heal; r.healed = heal; dmg = 0;
    } else if (rs.outcome == 0x80) {     /* repel: attacker takes it (PLACEHOLDER) */
        a->hp -= dmg; r.reflected = dmg; if (a->hp <= 0) { a->hp = 0; r.attacker_died = 1; }
        dmg = 0;
    }
    if (dmg > 0) {
        d->hp -= dmg; if (d->hp <= 0) { d->hp = 0; r.target_died = 1; }
        r.damage = dmg;
    }
    return r;
}

static ds_result fail(ds_status s) { ds_result r; memset(&r, 0, sizeof r); r.status = s; return r; }

ds_result ds_battle_attack(ds_battle *b, int attacker, int target) {
    if (!unit_ok(b, attacker) || !unit_ok(b, target)) return fail(DS_BAD_UNIT);
    if (b->unit[target].hp <= 0 || b->unit[attacker].hp <= 0) return fail(DS_DEAD_TARGET);
    /* element 16 = "Demon attack" in the game's own resistance text */
    return resolve(b, attacker, target, 0, 0, 16, 0);
}

ds_result ds_battle_cast(ds_battle *b, int attacker, int slot, int target) {
    if (!unit_ok(b, attacker) || !unit_ok(b, target)) return fail(DS_BAD_UNIT);
    ds_unit *a = &b->unit[attacker];
    if (a->hp <= 0 || b->unit[target].hp <= 0) return fail(DS_DEAD_TARGET);
    if (slot < 0 || slot > 8 || a->spells[slot] == 0) return fail(DS_NO_SPELL);
    int row = a->spells[slot];
    const uint8_t *m = b->t->magtbl + row * 8;
    int type = m[0], power = m[1], group = m[4], cost = m[3];
    int mp_cost = 0, hp_pct = 0;
    if (row < 160) mp_cost = cost; else hp_pct = cost;
    if (mp_cost > a->mp) return fail(DS_NOT_ENOUGH_MP);
    int kind, element;
    /* MAGTBL byte 0 is hexadecimal: 0x21 fire ... 0x29, and 0x31-0x33 physical. Subtracting 0x20
     * gives the element number used by the resistance table (1-9, and 17-19 for physical).
     * The 1-9 cases are checked against the game's own text; 17-19 for physical skills is a
     * natural fit but PLACEHOLDER until a physical skill is traced in the game. */
    if (group == 0x01 && type >= 0x21 && type <= 0x29) { kind = 3; element = type - 0x20; }
    else if (group == 0x02 && type >= 0x31 && type <= 0x33) { kind = 1; element = type - 0x20; }
    else return fail(DS_UNSUPPORTED);   /* heals, buffs, ailments, instant kills: later */
    if (hp_pct) {                         /* physical skills cost a percentage of max HP */
        int c = a->max_hp * hp_pct / 100;
        if (c >= a->hp) c = a->hp - 1;
        a->hp -= c;
    }
    return resolve(b, attacker, target, kind, power, element, mp_cost);
}

int ds_battle_order(ds_battle *b, int order[DS_MAX_UNITS]) {
    int n = 0, key[DS_MAX_UNITS];
    for (int i = 0; i < DS_MAX_UNITS; i++) {
        if (!b->unit[i].active || b->unit[i].hp <= 0) continue;
        order[n] = i; key[n] = b->unit[i].stat[4] * 256 + (int)(ds_lcg_next(&b->rng) & 0xFF); n++;
    }
    for (int i = 1; i < n; i++) {
        int o = order[i], k = key[i], j = i - 1;
        while (j >= 0 && key[j] < k) { order[j + 1] = order[j]; key[j + 1] = key[j]; j--; }
        order[j + 1] = o; key[j + 1] = k;
    }
    return n;
}

int ds_battle_winner(const ds_battle *b) {
    int party = 0, foes = 0;
    for (int i = 0; i < DS_MAX_UNITS; i++) {
        if (!b->unit[i].active || b->unit[i].hp <= 0) continue;
        if (b->unit[i].side == DS_SIDE_PARTY) party++; else foes++;
    }
    if (party && !foes) return 1;
    if (foes && !party) return 2;
    return 0;
}

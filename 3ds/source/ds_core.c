#include "ds_core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *dir, const char *name, size_t *len) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n + 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(buf); return NULL; }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

int ds_load(ds_tables *t, const char *dir) {
    memset(t, 0, sizeof *t);
    t->combat  = slurp(dir, "COMBAT.BIN",  &t->combat_len);
    t->devils  = slurp(dir, "DEVILS.BIN",  &t->devils_len);
    t->dvlmap  = slurp(dir, "DVLMAP.BIN",  &t->dvlmap_len);
    t->magtbl  = slurp(dir, "MAGTBL.BIN",  &t->magtbl_len);
    t->itemtbl = slurp(dir, "ITEMTBL.BIN", &t->itemtbl_len);
    if (!t->combat || !t->devils || !t->dvlmap || !t->magtbl || !t->itemtbl) { ds_free(t); return -1; }
    return 0;
}

void ds_free(ds_tables *t) {
    free(t->combat); free(t->devils); free(t->dvlmap); free(t->magtbl); free(t->itemtbl);
    memset(t, 0, sizeof *t);
}

static const uint8_t *at(const ds_tables *t, uint32_t addr) {
    return t->combat + (addr - DS_COMBAT_BASE);
}

static int isqrt_int(int v) { int r = (int)sqrt((double)v); while (r * r > v) r--; while ((r + 1) * (r + 1) <= v) r++; return r; }

void ds_derive(int L, const int s[6], ds_derived *o) {
    int s1 = s[0], s2 = s[1], s3 = s[2], s4 = s[3], s5 = s[4], s6 = s[5];
    o->atk28 = 2 * (s1 + L);
    o->acc30 = s5 + (s1 + s6) / 4 + (3 * L) / 2;
    o->def32 = 2 * (s4 + L);
    o->eva34 = s5 + (s2 + s6) / 4 + (3 * L) / 2;
    o->mag36 = s2 / 2 + 2 * s3;
    o->mdef38 = s2 + (s3 + 2 * s4 + 2 * L) / 4;
    int b = (int)(2.5 * s2 / isqrt_int(L + 1));
    o->byte42 = b > 5 ? 5 : b;
}

int ds_spell_power(const ds_tables *t, int row) { return t->magtbl[row * 8 + 1]; }
int ds_demon_resist_profile(const ds_tables *t, int id) { return t->devils[id * 44 + 24]; }
int ds_demon_moon_type(const ds_tables *t, int id) { return t->devils[id * 44 + 23]; }

static const char *name_at(const ds_tables *t, size_t off, const char *fallback, int n, char *buf) {
    int ok = off + 16 <= t->combat_len;
    int len = 0;
    if (ok) {
        for (len = 0; len < 16 && t->combat[off + len]; len++) {
            int ch = t->combat[off + len];
            if (ch < 32 || ch > 126) { ok = 0; break; }
        }
        if (len == 0) ok = 0;
    }
    if (ok) { memcpy(buf, t->combat + off, len); buf[len] = 0; }
    else snprintf(buf, 20, "%s %d", fallback, n);
    return buf;
}

const char *ds_demon_name(const ds_tables *t, int id, char *buf) {
    return name_at(t, 0x1400 + (size_t)(id - 1) * 16, "Demon", id, buf);
}
const char *ds_spell_name(const ds_tables *t, int row, char *buf) {
    return name_at(t, 0x39D0 + (size_t)row * 16, "Spell", row, buf);
}

static int nibble(const ds_tables *t, int profile, int element) {
    int b = t->dvlmap[0x3F00 + profile * 10 + (element >> 1)];
    return (element & 1) ? (b & 15) : (b >> 4);
}

static int item_profile(const ds_tables *t, int equip_byte) {
    long i = (long)(equip_byte - 129 + 128) * 8 + 3;
    return (i >= 0 && (size_t)i < t->itemtbl_len) ? t->itemtbl[i] : 0;
}

ds_resist ds_resist_lookup(const ds_tables *t, int element, int kind, int demon_id,
                           int flags, const int equip[4], int status_word) {
    ds_resist r = {0, 0, 0};
    int code;
    if (kind == 0xC0) {
        code = nibble(t, 0, element);
    } else if (kind == 0) {
        if (flags & 0x400) code = nibble(t, 32, element);
        else if (flags & 0x200) code = nibble(t, 33, element);
        else {
            code = 0xFF;
            for (int i = 0; i < 4; i++)
                if (equip[i]) {
                    int c = nibble(t, item_profile(t, equip[i]), element);
                    if (c < code) code = c;
                }
            if (code == 0xFF) code = (element == 7) ? 6 : 10;
        }
    } else {
        int prof = ds_demon_resist_profile(t, demon_id);
        if (flags & 0x400) prof = 32;
        if (flags & 0x200) prof = 33;
        code = nibble(t, prof, element);
    }
    if (status_word && element - 1 >= 0 && element - 1 <= 7) {
        int bit = 0;
        switch (element - 1) { case 0: bit = 0x100; break; case 1: bit = 0x200; break;
                               case 4: bit = 0x400; break; case 6: case 7: bit = 0x1000; break; }
        if (bit && (status_word & bit)) { r.used_bits = bit; code = 6; }
    }
    if (status_word & (element > 11 ? 0x80 : 0x40)) code = 4;
    r.table_byte = at(t, 0x0602EEB4)[code];
    r.outcome = r.table_byte & 0xC0;
    return r;
}

static float f32(double x) { return (float)x; }

int ds_damage(const ds_tables *t, int kind, int attack, int power, int defense,
              int magic_defense, int moon_mult16, int aff_tenths, int defending) {
    (void)t;
    float r;
    if (kind == 3 || kind == 16) {
        int q = magic_defense ? (attack * power) / magic_defense : 0;
        r = f32((double)q);
    } else {
        if (defense == 0) return 0;
        double base = (double)attack * ((double)attack / 4.0 + 4.0);
        r = f32(base / (double)defense);
        if (kind == 1) {
            float d1 = r;
            float tt = f32((double)r * (double)f32((double)power));
            r = f32((double)d1 + (double)tt / 100.0);
        }
    }
    r = f32((double)r * ((double)moon_mult16 / 16.0));
    r = f32((double)f32((double)r * (double)f32((double)aff_tenths)) / 10.0);
    if (defending) r = f32((double)r / 2.0);
    long v = (long)r;
    return v > 9998 ? 9999 : (int)v;
}

static int w16(int v) { return ((v + 0x8000) & 0xFFFF) - 0x8000; }

int ds_hit_threshold(int kind, int acc, int stat3, int stat2, int d_eva, int d_stat, int d_status) {
    if (d_status & 0x36F0) return -1;
    int r1, r2;
    if (kind == 3) {
        int t = (stat3 < 0) ? ((stat3 + 3) >> 2) : (stat3 >> 2);
        r2 = w16(2 * d_stat - (t + stat2) + 40);
        r1 = r2 * 2;
    } else {
        r2 = w16(d_eva - acc + 16);
        r1 = (r2 * r2) >> 5;
    }
    if (r2 < 0) return -1;
    return w16(r1);
}

uint32_t ds_lcg_next(uint32_t *state) {
    *state = *state * 0x41C64E6Du + 0x3039u;
    return ((*state >> 16) & 0xFFFF) + ((*state >> 15) & 1);
}

int ds_spread(int dmg, int mult, uint32_t rv) {
    if (dmg < 0) return dmg;
    if (mult > 3) mult = 1;
    int d = w16((dmg * mult) & 0xFFFF);
    int64_t x = (int64_t)(int32_t)(uint32_t)((int64_t)rv * d);
    int32_t y = (int32_t)(x >> 2);
    int xv = w16((int)(((uint32_t)y) >> 16) & 0xFFFF);
    return d - xv;
}

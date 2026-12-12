/* First 3DS test program: loads your own extracted game tables from the SD card and lets
 * you browse the demon table, showing the verified combat numbers. Original code.
 *
 * Put these five files (from your own disc) in  sd:/ds/  on the SD card
 * (for an emulator, in its virtual SD folder):
 *   COMBAT.BIN  DEVILS.BIN  DVLMAP.BIN  MAGTBL.BIN  ITEMTBL.BIN
 */
#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include "ds_core.h"
#include "ds_battle.h"
#include "ds_fusion.h"

static int be16(const uint8_t *p) { return (p[0] << 8) | p[1]; }

static void show(const ds_tables *t, int id) {
    const uint8_t *r = t->devils + id * 44;
    int level = r[0], hp = be16(r + 6), mp = be16(r + 10);
    int s[6];
    for (int i = 0; i < 6; i++) s[i] = r[12 + i];
    ds_derived d;
    ds_derive(level, s, &d);
    int profile = r[24], moon = r[23], align = r[22] & 3;
    static const char *an[4] = {"?", "Law", "Neutral", "Chaos"};
    printf("\x1b[2J\x1b[1;1H");
    char nm[24];
    printf("Demon record %d of 255:  %s\n\n", id, ds_demon_name(t, id, nm));
    printf("Level %d   HP %d   MP %d\n", level, hp, mp);
    printf("Stats  %d %d %d %d %d %d\n", s[0], s[1], s[2], s[3], s[4], s[5]);
    printf("Alignment: %s\n", an[align]);
    printf("Moon type %d   Resist profile %d\n\n", moon, profile);
    printf("Derived (from the game's formulas):\n");
    printf(" attack %d  accuracy %d\n", d.atk28, d.acc30);
    printf(" defense %d  evasion %d\n", d.def32, d.eva34);
    printf(" magic %d  magic def %d\n\n", d.mag36, d.mdef38);
    printf("Sample hit on itself (plain attack):\n");
    int dmg = ds_damage(t, 0, d.atk28, 0, d.def32, d.mdef38, 16, 10, 0);
    printf(" %d damage before random spread\n", dmg);
    { char n2[24], n3[24]; int f = ds_fuse(t, id, id < 255 ? id + 1 : id - 1), o = id < 255 ? id + 1 : id - 1;
      if (f) printf("\nFusion: %s + %s = %s\n", nm, ds_demon_name(t, o, n2), ds_demon_name(t, f, n3));
      else printf("\nFusion with %s: not possible\n", ds_demon_name(t, o, n2)); }
    printf("\nUp/Down +-1   Left/Right +-10\nA: demo fight vs next record   START: exit\n");
}


/* ---- battle demo: shows the battle layer. Turn order and some rules are placeholders. ---- */
static ds_battle bt;

static void show_battle(const char *log) {
    printf("\x1b[2J\x1b[1;1H");
    printf("DEMO FIGHT (placeholder turn order)\n\n");
    for (int i = 0; i < DS_MAX_UNITS; i++) {
        const ds_unit *u = &bt.unit[i];
        if (!u->active) continue;
        char nm[24];
        printf("%s %-12s L%2d HP %4d/%4d MP %3d/%3d\n", u->side == 0 ? "YOU" : "FOE",
               ds_demon_name(bt.t, u->demon_id, nm), u->level, u->hp, u->max_hp, u->mp, u->max_mp);
    }
    printf("\n%s\n", log);
    int w = ds_battle_winner(&bt);
    if (w) printf("\n%s\n", w == 1 ? "You win!" : "You lose.");
    printf("\nA: next round   B: back\n");
}

static void describe(char *out, size_t n, int who, const char *verb, const ds_result *r) {
    char nm[24];
    const char *me = ds_demon_name(bt.t, bt.unit[who].demon_id, nm);
    if (!r->hit) snprintf(out, n, "%s %s: missed\n", me, verb);
    else if (r->outcome == 0x40) snprintf(out, n, "%s %s: no effect\n", me, verb);
    else if (r->outcome == 0xC0) snprintf(out, n, "%s %s: drained, healed %d\n", me, verb, r->healed);
    else if (r->outcome == 0x80) snprintf(out, n, "%s %s: repelled, took %d\n", me, verb, r->reflected);
    else snprintf(out, n, "%s %s: %d damage\n", me, verb, r->damage);
}

static void battle_round(char *log, size_t n) {
    int order[DS_MAX_UNITS];
    int count = ds_battle_order(&bt, order);
    log[0] = 0;
    for (int i = 0; i < count; i++) {
        int a = order[i];
        if (bt.unit[a].hp <= 0 || ds_battle_winner(&bt)) continue;
        int target = -1;
        for (int j = 0; j < DS_MAX_UNITS; j++)
            if (bt.unit[j].active && bt.unit[j].hp > 0 && bt.unit[j].side != bt.unit[a].side) { target = j; break; }
        if (target < 0) break;
        ds_result r; int done = 0; char line[96];
        for (int slot = 0; slot < 9 && !done; slot++) {
            r = ds_battle_cast(&bt, a, slot, target);
            if (r.status == DS_OK) {
                char sn[24], verb[48];
                snprintf(verb, sizeof verb, "casts %s", ds_spell_name(bt.t, bt.unit[a].spells[slot], sn));
                describe(line, sizeof line, a, verb, &r); done = 1;
            }
        }
        if (!done) { r = ds_battle_attack(&bt, a, target); describe(line, sizeof line, a, "attacks", &r); }
        if (strlen(log) + strlen(line) < n - 1) strcat(log, line);
    }
}

int main(void) {
    gfxInitDefault();
    consoleInit(GFX_TOP, NULL);
    ds_tables t;
    if (ds_load(&t, "sdmc:/ds") != 0) {
        printf("Could not load the game tables.\n\n");
        printf("Put COMBAT.BIN, DEVILS.BIN, DVLMAP.BIN,\nMAGTBL.BIN and ITEMTBL.BIN\nin the folder  ds  on the SD card.\n\nPress START to exit.\n");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank();
        }
        gfxExit();
        return 0;
    }
    int id = 1, mode = 0;
    char log[512];
    show(&t, id);
    while (aptMainLoop()) {
        hidScanInput();
        u32 k = hidKeysDown();
        if (k & KEY_START) break;
        if (mode == 1) {
            if (k & KEY_B) { mode = 0; show(&t, id); }
            else if (k & KEY_A) { battle_round(log, sizeof log); show_battle(log); }
            gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank();
            continue;
        }
        if (k & KEY_A) {
            ds_battle_init(&bt, &t, 12345u);
            ds_battle_add_demon(&bt, DS_SIDE_PARTY, id);
            ds_battle_add_demon(&bt, DS_SIDE_FOES, id < 255 ? id + 1 : 254);
            log[0] = 0; mode = 1; show_battle("Press A to fight a round.");
            continue;
        }
        int old = id;
        if (k & KEY_DOWN) id++;
        if (k & KEY_UP) id--;
        if (k & KEY_RIGHT) id += 10;
        if (k & KEY_LEFT) id -= 10;
        if (id < 1) id = 1;
        if (id > 255) id = 255;
        if (id != old) show(&t, id);
        gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank();
    }
    ds_free(&t);
    gfxExit();
    return 0;
}

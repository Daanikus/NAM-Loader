/* NAM A2-Lite capture player, control-processor UI. The bank and the switching are in a2.c (nam.h).
 *
 *   turn PARA     NAM page (the capture playing) -> CAB page (its IR) -> PRESET page; in a list: move
 *   push PARA     the list of the page shown: the capture bank (NAM), the IRs (CAB, with NONE) or the 8 presets; in a
 *                 list: load the highlighted one (the capture playing keeps playing while you browse); after 5 s
 *                 still: back. In the presets: hold PARA to save the sound into the highlighted one
 *   hold PARA     the TONE page of the capture playing (0.6 s; again to leave, or 10 s untouched):
 *                 turn to pick GATE / BASS / MID / TREBLE, push to adjust it (turn), push again to pick
 *   foot switch   FOOT Instant (this fork's default): the next saved preset as it goes down; nothing on a hold.
 *                 FOOT Hold for tuner: tap (on release): the next saved preset; hold 0.5 s: bypass, with the tuner shown
 *                 (OpenGP5 1.1), the guitar dry or muted (the BYPASS parameter); a press of either control ends it
 * Presets (1.5) are the platform's (firmware.json "presets": 8): the capture, its IR and its tone (GATE..INPUT, IR and
 * SLOT in ../params.h). Loading one switches the capture first; its tone and IR follow once the capture plays.
 *   volume knob   output level
 * Each tone keeps its own gate, EQ (../tone.h) and IR, saved with the capture's checksum: a new capture in a slot
 * starts with the gate off, the EQ flat and the IR of the same number if there is one (as before 1.3, when tone NN
 * always played cab-NN), none otherwise. The tone playing's values are also parameters (../params.h, OpenGP5 1.0),
 * so a computer reads and sets them (Launchpad's Gate and EQ card, gp5_link.py set Gate 30).
 *
 * Screen (160 x 80, the Rebirth to Ruin design system: near-black, a pink -> violet gradient, cut corners; Bebas Neue
 * and Rajdhani, nds32/fonts/):
 *   header  // NAM, CAB or PRESET (three diamonds: the page) / LOADING nn / BANK / CABS / PRESETS; on the right slot
 *           nn / 30, IR nn / 12, Pn (Pn*: changed since loaded)
 *   name    the capture's name (NAM; under it its IR and preset), the IR's (CAB; under it the capture) or the preset's
 *           (PRESET: its number boxed, the name, the capture or CHANGED), large; a name wider than the screen slides to
 *           its end and back
 *   footer  input meter and the volume; while switching, a progress bar
 *   tuner   drawn here too (fw_tuner_draw): the note large, the cents, a meter; at power-on the name for 1.2 s
 * The slot playing is remembered across power-off (the platform's store). */
#include "gp5_firmware.h"
#include "gp5_params.h"
#include "gp5_fmt.h"
#include "gp5_font.h"
#include "fonts/rtr_display_19.h"                   /* the Rebirth to Ruin look: Bebas Neue for names and numbers, */
#include "fonts/rtr_display_24.h"                   /* Rajdhani for labels (nds32/fonts/, both SIL OFL 1.1) */
#include "fonts/rtr_display_36.h"
#include "fonts/rtr_display_40.h"
#include "fonts/rtr_label_12.h"
#include "fonts/rtr_label_14.h"
#include "fonts/rtr_label_16.h"
#include "fonts/rtr_small_10.h"
#include "nam.h"

#define STORE_ID 0x42504D41u                         /* "AMPB": the slot playing */
#define STORE_TONE 0x54504D41u                       /* "AMPT": each tone's gate and EQ */
#define EDIT_TICKS 1000u                             /* 10 s untouched: back */
#define SAVE_TICKS 200u                              /* a changed setting is saved 2 s after the last change */
#define W GP5_SCREEN_W
#define HEAD_H 16
#define NAME_Y HEAD_H
#define NAME_H 50                                    /* the name and a line under it */
#define FOOT_Y (NAME_Y + NAME_H)
#define FOOT_H (GP5_SCREEN_H - FOOT_Y)
#define ROW_H 21
#define BROWSE_TICKS 500u                            /* 5 s */
#define LOADING_MIN 30u                              /* show "loading" at least 0.3 s */
#define PAUSE_TICKS 150u                             /* scrolling name: 1.5 s at each end */
#define SCROLL_TICKS_PER_PX 5u                       /* 20 px a second */
#define MARGIN 5
#define SPLASH_TICKS 120u                            /* the name at power-on: 1.2 s */

/* Colours: the Rebirth to Ruin design system (near-black, hot pink -> violet, cut corners, a faint pink grid) */
typedef struct { uint8_t r, g, b; } rgb_t;
static const rgb_t BG = { 5, 5, 5 }, GRID = { 18, 6, 13 }, SURF = { 13, 13, 13 }, RAISED = { 22, 20, 22 },
                   INK = { 240, 240, 240 }, MUTED = { 136, 136, 136 }, GHOST = { 70, 66, 72 }, PINK = { 233, 30, 140 },
                   PURPLE = { 157, 0, 255 }, BORDER = { 70, 14, 46 }, DOT_OFF = { 52, 30, 46 }, GREEN = { 34, 197, 94 };
#define LED_ON GP5_LED_RGB(32, 4, 19)                /* pink; dim red in bypass */
static uint32_t rgb(rgb_t c) { return ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b; }

/* ---- controls ---- */
static unsigned ticks, browsing, browse_until, loading_until, show_empty_until;
static int cursor;

/* ---- each tone's gate, EQ and IR: [0..29] the slots, [30] the built-in capture; a setting belongs to a checksum ---- */
/* lv: the output and input levels (1.4) as steps from their 0 dB (int8; 0 in a record saved before 1.4) */
#define TN 6u                                        /* a tone's settings: gate, bass, mid, treble, output, input */
#define LV_OUT0 24u
#define LV_IN0 24u
typedef struct { uint32_t crc; uint8_t v[4]; uint8_t ir; int8_t lv[2]; uint8_t pad; } tone_rec_t;   /* gate, bass, mid, treble (tone.h's
                                                     ranges); ir: 0 the default (below), 1 none, 2.. IR 1.. */
typedef struct { uint32_t crc; uint8_t v[4]; } tone_rec12_t;    /* before 1.3: 12 slots + the built-in one */
static tone_rec_t trec[NAM_SLOTS + 1];
static const uint8_t tmax[TN] = { NAM_GATE_MAX, NAM_EQ_MAX, NAM_EQ_MAX, NAM_EQ_MAX, 48, 36 };
static const uint8_t tdef[TN] = { 0, NAM_EQ_FLAT, NAM_EQ_FLAT, NAM_EQ_FLAT, LV_OUT0, LV_IN0 };
static const uint8_t tid[TN] = { GP5_P_GATE, GP5_P_BASS, GP5_P_MID, GP5_P_TREBLE, GP5_P_OUTPUT, GP5_P_INPUT };
static const uint8_t trow[TN] = { 5, 0, 1, 2, 3, 4 };   /* the TONE page's rows, in signal order: input .. output */
static unsigned save_due, editing, edit_row, adjusting, edit_until;
static unsigned page;                                /* 0 NAM, 1 CAB, 2 PRESET */
static unsigned blist;                               /* the list being browsed: 0 captures, 1 IRs (row 0 NONE), 2 presets */
static unsigned saved_until, save_failed;            /* "SAVED P3" in the header */
static uint32_t tone_key = 1;                        /* the capture whose settings are applied (1: none yet) */

static unsigned tidx(void) { int c = nam_current(); return c < 0 ? NAM_SLOTS : (unsigned)c; }
static void tone_get(uint8_t v[TN])
{
    tone_rec_t *t = &trec[tidx()];
    unsigned i;
    if (t->crc == nam_current_crc() && t->crc) {
        for (i = 0; i < 4; i++) v[i] = t->v[i];
        v[4] = (uint8_t)((int)LV_OUT0 + t->lv[0]); v[5] = (uint8_t)((int)LV_IN0 + t->lv[1]);
        for (i = 0; i < TN; i++) if (v[i] > tmax[i]) v[i] = tdef[i];   /* (a record from elsewhere) */
    } else for (i = 0; i < TN; i++) v[i] = tdef[i];
}
static void tone_params(const uint8_t v[TN])       /* the parameters show the tone playing's values (INPUT reaches the DSP) */
{
    for (unsigned i = 0; i < TN; i++) gp5_param_set(tid[i], v[i]);
}
static void tone_play(const uint8_t v[TN]) { nam_tone(v[0], v[1], v[2], v[3]); nam_out_level(v[4]); }
static void tone_apply(void) { uint8_t v[TN]; tone_get(v); tone_play(v); tone_params(v); tone_key = nam_current_crc(); }
static tone_rec_t *tone_own(void)                   /* the tone playing's record, started afresh for a new capture */
{
    tone_rec_t *t = &trec[tidx()];
    if (t->crc != nam_current_crc() || !t->crc) {
        uint8_t v[TN];
        tone_get(v);
        t->crc = nam_current_crc(); t->v[0] = v[0]; t->v[1] = v[1]; t->v[2] = v[2]; t->v[3] = v[3]; t->ir = 0;
        t->lv[0] = (int8_t)((int)v[4] - (int)LV_OUT0); t->lv[1] = (int8_t)((int)v[5] - (int)LV_IN0); t->pad = 0;
    }
    return t;
}
static void save_soon(void) { save_due = ticks + SAVE_TICKS; if (!save_due) save_due = 1; }
/* the IR the tone playing plays (-1: none): its choice, or by default the one of the same number */
static int ir_want(void)
{
    const tone_rec_t *t = &trec[tidx()];
    int c = nam_current();
    if (t->crc == nam_current_crc() && t->crc && t->ir) return t->ir >= 2 && nam_ir_ok(t->ir - 2) ? t->ir - 2 : -1;
    return c >= 0 && c < (int)NAM_IRS && nam_ir_ok(c) ? c : -1;
}
static void ir_choose(int i)                         /* -1: none */
{
    tone_own()->ir = (uint8_t)(i < 0 ? 1 : i + 2);
    nam_ir_select(ir_want());
    gp5_param_set(GP5_P_IR, nam_ir_current() + 1);
    save_soon();
}
static void tone_change(unsigned k, unsigned value)  /* one setting of the tone playing */
{
    uint8_t v[TN];
    tone_rec_t *t = tone_own();
    tone_get(v);
    v[k] = (uint8_t)(value > tmax[k] ? tmax[k] : value);
    for (unsigned i = 0; i < 4; i++) t->v[i] = v[i];
    t->lv[0] = (int8_t)((int)v[4] - (int)LV_OUT0); t->lv[1] = (int8_t)((int)v[5] - (int)LV_IN0);
    tone_play(v);
    tone_params(v);
    save_soon();
}
/* Settings from outside (a preset, the computer) wait for the next tick, and for the capture: a preset sets its tone
 * and IR before or after its capture (the table's order), and they belong to the capture it switches to. */
static struct { uint8_t on, has, ir_has, v[TN]; int ir; int slot; unsigned since; } pend;
static void pend_value(unsigned k, unsigned v) { pend.v[k] = (uint8_t)v; pend.has |= (uint8_t)(1u << k); pend.on = 1; pend.since = ticks; }
static void pend_apply(void)                         /* onto the capture playing */
{
    uint8_t v[TN];
    tone_rec_t *t = tone_own();
    unsigned k;
    tone_get(v);
    for (k = 0; k < TN; k++) if (pend.has & (1u << k)) v[k] = pend.v[k] > tmax[k] ? tmax[k] : pend.v[k];
    for (k = 0; k < 4; k++) t->v[k] = v[k];
    t->lv[0] = (int8_t)((int)v[4] - (int)LV_OUT0); t->lv[1] = (int8_t)((int)v[5] - (int)LV_IN0);
    if (pend.ir_has) t->ir = (uint8_t)(pend.ir < 0 ? 1 : pend.ir + 2);
    tone_play(v); tone_params(v); tone_key = nam_current_crc();
    nam_ir_select(ir_want());
    gp5_param_set(GP5_P_IR, nam_ir_current() + 1);
    pend.on = pend.has = pend.ir_has = 0; pend.slot = -2;
    save_soon();
}
static void tone_load(void)
{
    static tone_rec12_t old[13];
    unsigned i, n = gp5_store_load(STORE_TONE, trec, sizeof trec);
    if (n == sizeof trec) { tone_key = 1; return; }  /* applied on the next tick */
    for (i = 0; i <= NAM_SLOTS; i++) { trec[i].crc = 0; trec[i].ir = 0; trec[i].lv[0] = trec[i].lv[1] = 0; trec[i].pad = 0; }
    if (n == sizeof old && gp5_store_load(STORE_TONE, old, sizeof old) == sizeof old)   /* saved by 1.2: kept */
        for (i = 0; i < 13; i++) {
            tone_rec_t *t = &trec[i < 12 ? i : NAM_SLOTS];
            t->crc = old[i].crc; t->v[0] = old[i].v[0]; t->v[1] = old[i].v[1]; t->v[2] = old[i].v[2]; t->v[3] = old[i].v[3];
        }
    tone_key = 1;
}

static void save_slot(int s) { int32_t v = s; gp5_store_save(STORE_ID, &v, sizeof v); }
static void choose(int s)
{
    if (s == nam_current()) return;
    nam_select(s);
    save_slot(s);
    loading_until = ticks + LOADING_MIN;
}

void fw_init(void)
{
    int32_t v = -1;
    ticks = 0; browsing = 0; nam_bypass = 0; pend.on = 0; pend.slot = -2;
    if (gp5_store_load(STORE_ID, &v, sizeof v) != sizeof v) v = -1;
    save_due = editing = adjusting = 0;
    gp5_led(LED_ON);
    tone_load();
    nam_start((int)v);
    cursor = nam_current() < 0 ? 0 : nam_current();
}
/* The foot switch: a tap acts when it is let go (the next preset), so that holding it can bypass instead. Bypassed, the
 * tuner is shown (the platform's, 1.1) and the guitar plays dry or not at all (BYPASS); a press ends it. */
#define BYPASS_HOLD_TICKS 50u                        /* 0.5 s */
static uint32_t foot_t0;
static uint8_t foot_down, foot_held;
static unsigned no_presets_until;                    /* a tap with no preset saved: "no presets" in the header */
static void bypass(void)
{
    gp5_tuner_sound(gp5_param(GP5_P_BYPASS) == 0);
    if (gp5_tuner_show()) return;
    nam_bypass ^= 1u; gp5_led(nam_bypass ? GP5_LED_BYPASS : LED_ON);   /* (no tuner: a plain bypass) */
}
static void next_preset(void)
{
    unsigned n = gp5_preset_count(), i;
    int c = gp5_preset_current();
    for (i = 1; i <= n; i++) {
        unsigned k = (unsigned)(c < 0 ? (int)i - 1 : c + (int)i) % n;
        if (gp5_preset_used(k)) {
            editing = adjusting = 0; browsing = 0; page = 2;   /* the PRESET page shows which */
            if (k != (unsigned)c || gp5_preset_dirty()) gp5_preset_load(k);
            return;
        }
    }
    page = 2; browsing = editing = adjusting = 0; no_presets_until = ticks + 150u;
}
void fw_foot_down(void)
{
    foot_down = 1; foot_held = 0; foot_t0 = ticks;
    if (gp5_param(GP5_P_FOOT) == 0) { foot_held = 1; next_preset(); }   /* Instant: at once; the release and a hold do nothing */
}
void fw_foot_up(void)
{
    if (foot_down && !foot_held) next_preset();
    foot_down = 0;
}
void fw_storage_changed(void) { tone_load(); }       /* tone settings from a backup; tone files: nam_poll picks them up */
/* a parameter changed from the computer (gp5_params.h; ids as Launchpad has used them since 1.1) */
void fw_param_changed(unsigned id)
{
    if (id == GP5_P_CAB) nam_cab(gp5_param(GP5_P_CAB) != 0);
    if (id == GP5_P_TAPS) nam_cab_limit((unsigned)gp5_param(GP5_P_TAPS));
    if (id >= GP5_P_GATE && id <= GP5_P_TREBLE) pend_value(id - GP5_P_GATE, (unsigned)gp5_param(id));
    if (id == GP5_P_OUTPUT) pend_value(4, (unsigned)gp5_param(id));
    if (id == GP5_P_INPUT) pend_value(5, (unsigned)gp5_param(id));
    if (id == GP5_P_IR) { pend.ir = (int)gp5_param(GP5_P_IR) - 1; pend.ir_has = 1; pend.on = 1; pend.since = ticks; }
    if (id == GP5_P_SLOT) {                          /* switch, as a push in the bank does (an empty slot: no change) */
        int s = (int)gp5_param(GP5_P_SLOT) - 1;
        if (s < 0 || nam_slot_ok(s)) { choose(s); browsing = 0; pend.slot = s; pend.on = 1; pend.since = ticks; }
        else { gp5_param_set(GP5_P_SLOT, nam_current() + 1); pend.on = pend.has = pend.ir_has = 0; }   /* a missing capture: nothing of it */
    }
}
/* steps of 0.5 dB -> "-3.5 dB", "+12 dB", "0 dB" */
static void half_db(char *t, int steps)
{
    unsigned n = 0, a = (unsigned)(steps < 0 ? -steps : steps), w = a / 2u;
    if (steps) t[n++] = steps < 0 ? '-' : '+';
    if (w >= 10u) t[n++] = (char)('0' + w / 10u);
    t[n++] = (char)('0' + w % 10u);
    if (a & 1u) { t[n++] = '.'; t[n++] = '5'; }
    t[n++] = ' '; t[n++] = 'd'; t[n++] = 'B'; t[n] = 0;
}
int fw_param_text(unsigned id, int32_t v, char *t)  /* "Off", "-55 dB", "+3 dB", "all", "512 taps" */
{
    unsigned n = 0, a;
    int d;
    if (id == GP5_P_TAPS) {
        if (!v) { t[0] = 'a'; t[1] = 'l'; t[2] = 'l'; t[3] = 0; return 1; }
        gp5_fmt(t, 16, "%ld taps", (long)v); return 1;
    }
    if (id == GP5_P_SLOT) {                          /* "built-in", or the capture's name (15 characters at most) */
        const char *s = v > 0 && nam_slot_ok((int)v - 1) ? nam_slot_name((int)v - 1) : v > 0 ? "empty" : "built-in";
        for (n = 0; n < 15 && s[n]; n++) t[n] = s[n];
        t[n] = 0; return 1;
    }
    if (id == GP5_P_IR) {                            /* "none", or the IR's name (15 characters at most) */
        const char *s = v > 0 && nam_ir_ok((int)v - 1) ? nam_ir_name((int)v - 1) : "none";
        for (n = 0; n < 15 && s[n]; n++) t[n] = s[n];
        t[n] = 0; return 1;
    }
    if (id == GP5_P_OUTPUT || id == GP5_P_INPUT) { half_db(t, (int)v - (int)(id == GP5_P_OUTPUT ? LV_OUT0 : LV_IN0)); return 1; }
    if (id == GP5_P_GATE && !v) { t[0] = 'O'; t[1] = 'f'; t[2] = 'f'; t[3] = 0; return 1; }
    if (id < GP5_P_GATE || id > GP5_P_TREBLE) return 0;
    d = id == GP5_P_GATE ? -(91 - (int)v) : (int)v - (int)NAM_EQ_FLAT;
    a = (unsigned)(d < 0 ? -d : d);
    if (d) t[n++] = d < 0 ? '-' : '+';
    if (a >= 10) t[n++] = (char)('0' + a / 10);
    t[n++] = (char)('0' + a % 10); t[n++] = ' '; t[n++] = 'd'; t[n++] = 'B'; t[n] = 0;
    return 1;
}

/* PARA: a click (let go before 0.6 s); a hold opens or closes the TONE page (the platform tells them apart) */
static int list_len(void) { return blist == 2u ? (int)gp5_preset_count() : blist ? (int)NAM_IRS + 1 : (int)NAM_SLOTS; }
void fw_para_click(void)
{
    if (editing) { adjusting ^= 1u; edit_until = ticks + EDIT_TICKS; return; }
    if (!browsing) {                                 /* the list of the page shown, at the one playing */
        browsing = 1; blist = page;
        cursor = blist == 2u ? (gp5_preset_current() < 0 ? 0 : gp5_preset_current())
               : blist ? nam_ir_current() + 1 : (nam_current() < 0 ? 0 : nam_current());
        browse_until = ticks + BROWSE_TICKS; return;
    }
    if (blist == 2u) {                               /* a preset */
        if (!gp5_preset_used((unsigned)cursor)) { show_empty_until = ticks + 100u; browse_until = ticks + BROWSE_TICKS; return; }
        gp5_preset_load((unsigned)cursor);
        browsing = 0;
        return;
    }
    if (blist) {                                     /* row 0: NONE; row r: IR r */
        if (cursor > 0 && !nam_ir_ok(cursor - 1)) { show_empty_until = ticks + 100u; browse_until = ticks + BROWSE_TICKS; return; }
        ir_choose(cursor - 1);
        if (cursor > 0 && !nam_cab_is_on()) { nam_cab(1); gp5_param_set(GP5_P_CAB, 1); }   /* an IR picked: heard */
        browsing = 0;
        return;
    }
    if (!nam_slot_ok(cursor)) { show_empty_until = ticks + 100u; browse_until = ticks + BROWSE_TICKS; return; }
    choose(cursor);
    browsing = 0;
}
static void save_preset(unsigned n)                  /* the sound into preset n; one saved on the pedal is named after its capture */
{
    save_failed = !gp5_preset_save(n);
    if (!save_failed && !gp5_preset_name(n)[0]) {
        char nm[13]; const char *c = nam_name(); unsigned i;
        for (i = 0; i < 12 && c[i]; i++) nm[i] = c[i];
        nm[i] = 0; gp5_preset_rename(n, nm);
    }
    saved_until = ticks + 150u;
}
void fw_para_hold(void)
{
    if (browsing && blist == 2u) { save_preset((unsigned)cursor); browsing = 0; return; }   /* in the presets: save */
    browsing = 0; adjusting = 0; editing ^= 1u; edit_row = 0; edit_until = ticks + EDIT_TICKS;
}
void fw_para_turn(int detents)
{
    if (editing) {
        edit_until = ticks + EDIT_TICKS;
        if (adjusting) {
            uint8_t v[TN]; int x;
            unsigned k = trow[edit_row];
            tone_get(v);
            x = (int)v[k] + detents;
            tone_change(k, x < 0 ? 0u : (unsigned)x);
        } else edit_row = (unsigned)(((int)edit_row + detents) % (int)TN + (int)TN) % TN;
        return;
    }
    if (!browsing) { page = (unsigned)(((int)page + detents) % 3 + 3) % 3; return; }   /* NAM -> CAB -> PRESET */
    cursor = ((cursor + detents) % list_len() + list_len()) % list_len();
    browse_until = ticks + BROWSE_TICKS;
}
void fw_tick(void)                                   /* every 10 ms: the clock for this file */
{
    int got;
    ticks++;
    if (foot_down && !foot_held && ticks - foot_t0 >= BYPASS_HOLD_TICKS) { foot_held = 1; bypass(); }
    if (gp5_tuner_shown()) gp5_tuner_sound(gp5_param(GP5_P_BYPASS) == 0);   /* (changed from the computer meanwhile) */
    if (browsing && (int)(ticks - browse_until) >= 0) browsing = 0;
    if (gp5_param(GP5_P_CAB) != nam_cab_is_on()) gp5_param_set(GP5_P_CAB, nam_cab_is_on());   /* (the IR may switch itself off) */
    if (editing && (int)(ticks - edit_until) >= 0) { editing = 0; adjusting = 0; }
    got = nam_poll();
    if (got >= 0) { save_slot(got); browsing = 0; loading_until = ticks + LOADING_MIN; }   /* an upload landed */
    if (pend.on) {                                   /* a preset's (or the computer's) settings: once its capture plays */
        if (!nam_busy() && (pend.slot == -2 || pend.slot == nam_current())) pend_apply();
        else if (ticks - pend.since > 1000u) { pend.on = pend.has = pend.ir_has = 0; pend.slot = -2; }   /* (10 s: given up) */
    }
    if (!pend.on) {
        if (nam_current_crc() != tone_key && !nam_busy()) tone_apply();       /* another capture: its settings */
        if (!nam_busy() && ir_want() != nam_ir_current()) nam_ir_select(ir_want());   /* its IR (or one just uploaded) */
        if (gp5_param(GP5_P_IR) != nam_ir_current() + 1) gp5_param_set(GP5_P_IR, nam_ir_current() + 1);
        if (!nam_busy() && gp5_param(GP5_P_SLOT) != nam_current() + 1) gp5_param_set(GP5_P_SLOT, nam_current() + 1);
    }
    if (save_due && (int)(ticks - save_due) >= 0) { save_due = 0; gp5_store_save(STORE_TONE, trec, sizeof trec); }
}

/* ---- drawing ---- */
/* Everything is drawn into band[], a strip of the screen bh rows high whose top is screen row band_y, then sent
 * (gp5_blit). The helpers below take screen coordinates and clip to the strip. */
#define BAND_ROWS 21u                                /* the tallest strip: a list row */
static uint16_t band[W * BAND_ROWS];
static unsigned bh;                                  /* rows of the band in use */
static int band_y;                                   /* the screen row of its top */
static unsigned grid_on;                             /* the background has the faint grid */

static void band_at(int y, unsigned h, unsigned grid) { band_y = y; bh = h; grid_on = grid; }
static void blit(void) { gp5_blit(0, (unsigned)band_y, W, bh, band); }
static rgb_t mix(rgb_t a, rgb_t b, unsigned t)       /* t 0..256 */
{
    rgb_t c;
    c.r = (uint8_t)(a.r + (((int)b.r - (int)a.r) * (int)t >> 8));
    c.g = (uint8_t)(a.g + (((int)b.g - (int)a.g) * (int)t >> 8));
    c.b = (uint8_t)(a.b + (((int)b.b - (int)a.b) * (int)t >> 8));
    return c;
}
static rgb_t bg_at(int x, int y) { return grid_on && ((x & 15) == 0 || (y & 15) == 0) ? GRID : BG; }
static void bg_fill(void)
{
    uint16_t b = gp5_color(rgb(BG)), g = gp5_color(rgb(GRID));
    unsigned i, j;
    for (j = 0; j < bh; j++) {
        int line = grid_on && ((band_y + (int)j) & 15) == 0;
        for (i = 0; i < W; i++) band[j * W + i] = line || (grid_on && (i & 15u) == 0) ? g : b;
    }
}
static void px(int x, int y, rgb_t c)
{
    y -= band_y;
    if (x >= 0 && x < W && y >= 0 && y < (int)bh) band[(unsigned)y * W + (unsigned)x] = gp5_color(rgb(c));
}
static void box(int x, int y, int w, int h, rgb_t c)
{
    int i, j;
    for (j = y; j < y + h; j++) for (i = x; i < x + w; i++) px(i, j, c);
}
static void hline(int x0, int x1, int y, rgb_t c) { box(x0, y, x1 - x0 + 1, 1, c); }
/* the system's shape: a box with its top-right and bottom-left corners cut at 45 degrees */
static int cut_in(int x, int y, int x0, int y0, int x1, int y1, int cut)   /* x1, y1 exclusive */
{
    if (x < x0 || x >= x1 || y < y0 || y >= y1) return 0;
    return !(x - x0 > (x1 - x0) - cut + (y - y0) || (y1 - 1 - y) < cut - (x - x0));
}
/* filled with the brand gradient (pink at the left -> violet at the right, a little down too), drawn for columns
 * cx0..cx1-1 only (to repaint part of one) */
static void grad_box_cols(int x0, int y0, int x1, int y1, int cut, int cx0, int cx1)
{
    int x, y, w = x1 - x0, h = y1 - y0;
    for (y = y0 < band_y ? band_y : y0; y < y1 && y < band_y + (int)bh; y++)
        for (x = cx0; x < cx1; x++)
            if (cut_in(x, y, x0, y0, x1, y1, cut))
                px(x, y, mix(PINK, PURPLE, (unsigned)(((x - x0) * 192) / (w ? w : 1) + ((y - y0) * 64) / (h ? h : 1))));
}
static void grad_box(int x0, int y0, int x1, int y1, int cut) { grad_box_cols(x0, y0, x1, y1, cut, x0, x1); }
static void cut_fill(int x0, int y0, int x1, int y1, int cut, rgb_t c)
{
    int x, y;
    for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) if (cut_in(x, y, x0, y0, x1, y1, cut)) px(x, y, c);
}
static void cut_outline(int x0, int y0, int x1, int y1, int cut, rgb_t c)   /* a 1-pixel edge */
{
    int x, y;
    for (y = y0; y < y1; y++) for (x = x0; x < x1; x++)
        if (cut_in(x, y, x0, y0, x1, y1, cut) && !cut_in(x, y, x0 + 1, y0 + 1, x1 - 1, y1 - 1, cut - 1 > 0 ? cut - 1 : 1))
            px(x, y, c);
}
static int text(int x, int baseline, const gp5_font_t *f, const char *s, rgb_t c)
{
    return gp5_draw_text(band, W, bh, x, baseline - (int)f->base - band_y, f, s, rgb(c));
}
static int text_r(int right, int baseline, const gp5_font_t *f, const char *s, rgb_t c)   /* right-aligned */
{
    return text(right - gp5_text_width(f, s), baseline, f, s, c);
}
/* text filled with the brand gradient across its own width, over the plain background (grey: `dim`) */
static void grad_text(int x, int baseline, const gp5_font_t *f, const char *s, int dim)
{
    int x0 = x, span = gp5_text_width(f, s), y = baseline - (int)f->base;
    if (span < 1) span = 1;
    for (; *s; s++) {
        unsigned u = (unsigned char)*s, i, j;
        const gp5_glyph_t *g;
        const uint8_t *d;
        if (u < 0x20u || u > 0x7Eu) u = '?';
        g = &f->g[u - 0x20u]; d = f->data + g->off;
        for (j = 0; j < g->rows; j++) {
            int py = y + (int)g->top + (int)j;
            if (py < band_y || py >= band_y + (int)bh) continue;
            for (i = 0; i < g->w; i++) {
                unsigned k = j * g->w + i, a = (k & 1u) ? d[k >> 1] & 15u : d[k >> 1] >> 4;
                int pxx = x + g->left + (int)i;
                rgb_t fg;
                if (!a || pxx < 0 || pxx >= W) continue;
                fg = dim ? GHOST : mix(PINK, PURPLE, (unsigned)((pxx - x0) * 256 / span));
                px(pxx, py, mix(bg_at(pxx, py), fg, a * 256u / 15u));
            }
        }
        x += g->adv;
    }
}
static void num2(char *p, int v) { p[0] = (char)('0' + v / 10 % 10); p[1] = (char)('0' + v % 10); }
static void upcopy(char *d, const char *s, unsigned n)   /* s in capitals, at most n - 1 characters */
{
    unsigned i;
    for (i = 0; i + 1 < n && s[i]; i++) d[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    d[i] = 0;
}
static void cat(char *d, const char *s, unsigned n) { unsigned i = 0; while (d[i]) i++; upcopy(d + i, s, n - i); }

/* the header: "// LABEL", the page's diamonds, a hint or position on the right, a line under it with a pink start */
static void head_frame(const char *label, rgb_t lc, int diamonds, const char *right)
{
    int x;
    band_at(0, HEAD_H, 1); bg_fill();
    text(MARGIN, 11, &rtr_label_12, "//", PINK);
    x = text(MARGIN + 11, 11, &rtr_label_12, label, lc);
    if (diamonds >= 0)
        for (int k = 0; k < 3; k++) {                /* a diamond, 7 x 7 */
            int cx = x + 7 + 7 * k, j;
            for (j = -3; j <= 3; j++) hline(cx - (3 - (j < 0 ? -j : j)), cx + (3 - (j < 0 ? -j : j)), 8 + j, k == diamonds ? PINK : DOT_OFF);
        }
    if (right) text_r(W - MARGIN, 11, &rtr_small_10, right, MUTED);
    hline(MARGIN, W - MARGIN - 1, 15, BORDER); hline(MARGIN, MARGIN + 17, 15, PINK);
    blit();
}
static void draw_head(unsigned mode)                 /* mode: 0 play, 1 bypass, 2 loading, 3 browse, 4 tone, 5 saved */
{
    char r[10] = "00 / 00", l[12] = "LOADING 00";
    if (mode == 4) head_frame("TONE", INK, -1, adjusting ? "TURN TO SET" : "PUSH TO ADJUST");
    else if (mode == 5) {                            /* a preset saved (or not) */
        char m[12] = "SAVED P0";
        m[7] = (char)('1' + (cursor < 0 ? 0 : cursor));
        head_frame(save_failed ? "NOT SAVED" : m, INK, -1, 0);
    } else if (mode == 3) {
        head_frame(blist == 2u ? "PRESETS" : blist ? "CABS" : "BANK", INK, -1,
                   blist == 2u ? "HOLD TO SAVE" : blist ? "PUSH TO CHOOSE" : "PUSH TO LOAD");
    } else {
        int s = page == 2u ? gp5_preset_current() : page ? nam_ir_current() : nam_current();
        const char *lab = mode == 1 ? "BYPASS" : page == 2u ? "PRESET" : page ? "CAB" : "NAM", *e;
        char pn[4] = "P0*";
        if (page == 2u) {                            /* P3, P3* (changed since), or none */
            pn[1] = (char)('1' + (s < 0 ? 0 : s)); if (!gp5_preset_dirty()) pn[2] = 0;
            e = (int)(ticks - no_presets_until) < 0 ? "NONE SAVED" : s < 0 ? "NONE" : pn;
        } else if (s < 0) e = page ? "NONE" : "BUILT-IN";
        else { num2(r, s + 1); num2(r + 5, page ? (int)NAM_IRS : NAM_SLOTS); e = r; }
        if (mode == 2) { num2(l + 8, nam_current() + 1); head_frame(nam_current() < 0 ? "LOADING" : l, INK, -1, e); }
        else head_frame(lab, mode == 1 ? MUTED : INK, mode == 0 ? (int)page : -1, e);
    }
}

/* The name area: a frame (what to show, and how far a long name has slid) drawn and sent in NAME_STRIPS strips, one
 * per main-loop pass (all at once made passes during which USB waited). A frame is finished before the next starts. */
#define NAME_STRIPS 5u
#define STRIP_ROWS (NAME_H / NAME_STRIPS)
#define BIG_BASE 55                                  /* the big name's baseline (screen rows) */
#define SUB_BASE 64                                  /* the line under it */
static struct {
    const char *s; int off, dim; unsigned next, kind;   /* kind: 0 a big name, 1 a preset */
    int pnum; char sub[40]; rgb_t subc;
} nf = { 0, 0, 0, NAME_STRIPS, 0, 0, { 0 }, { 0, 0, 0 } };
static int name_strip(void)                          /* the next strip of the frame; 1 while more are left */
{
    unsigned k = nf.next;
    if (k >= NAME_STRIPS) return 0;
    band_at(NAME_Y + (int)(k * STRIP_ROWS), STRIP_ROWS, 1); bg_fill();
    if (nf.kind == 0) {
        char up[40];
        upcopy(up, nf.s, sizeof up);
        grad_text(MARGIN - nf.off, BIG_BASE, &rtr_display_36, up, nf.dim);
        for (int y = band_y; y < band_y + (int)bh; y++)  /* framed by the margins */
            for (int x = 0; x < MARGIN; x++) { px(x, y, bg_at(x, y)); px(W - 1 - x, y, bg_at(W - 1 - x, y)); }
        text(MARGIN, SUB_BASE, &rtr_small_10, nf.sub, nf.subc);
    } else {                                         /* a preset: its number in a cut box, its name beside it */
        char d[2] = { 0, 0 }, up[24];
        if (nf.pnum >= 0) {
            d[0] = (char)('1' + nf.pnum);
            cut_outline(MARGIN, 21, MARGIN + 30, 59, 6, PINK);
            grad_text(MARGIN + 15 - gp5_text_width(&rtr_display_36, d) / 2, 53, &rtr_display_36, d, 0);
            upcopy(up, nf.s, sizeof up);
            text(MARGIN + 36, 41, &rtr_display_24, up, INK);
            text(MARGIN + 36, 54, &rtr_small_10, nf.sub, nf.subc);
        } else {
            grad_text(MARGIN, BIG_BASE, &rtr_display_36, "NO PRESET", 1);
            text(MARGIN, SUB_BASE, &rtr_small_10, nf.sub, nf.subc);
        }
    }
    blit();
    return ++nf.next < NAME_STRIPS;
}

/* where a scrolling name is: pause, slide (eased), pause, slide back; 0 when it fits */
static int scroll_off(const char *s, unsigned t)
{
    char up[40];
    int d;
    unsigned mv, per, p, x;
    upcopy(up, s, sizeof up);
    d = gp5_text_width(&rtr_display_36, up) - (W - 2 * MARGIN);
    if (d <= 0) return 0;
    mv = (unsigned)d * SCROLL_TICKS_PER_PX; per = 2u * (PAUSE_TICKS + mv); p = t % per;
    if (p < PAUSE_TICKS) return 0;
    if (p < PAUSE_TICKS + mv) x = p - PAUSE_TICKS;
    else if (p < 2u * PAUSE_TICKS + mv) return d;
    else x = mv - (p - 2u * PAUSE_TICKS - mv);
    {   /* smoothstep: 3x^2 - 2x^3, x = 0..1 in 1/4096 */
        uint32_t u = (uint32_t)((uint64_t)x * 4096u / mv), e = (u * u >> 12) * (3u * 4096u - 2u * u) >> 12;
        return (int)(((uint32_t)d * e + 2048u) >> 12);
    }
}

/* input meter (-48 .. 0 dBFS) and the volume; or a progress bar while switching */
static unsigned meter;                               /* 0..128, falls slowly */
static void draw_foot(unsigned mode)
{
    char v[8] = "VOL 100";
    unsigned pct = (gp5_knob() * 100u + 127u) / 255u, w, p = nam_take_peak(), l16 = 0, m;
    band_at(FOOT_Y, FOOT_H, 1); bg_fill();
    if (p) { unsigned b = 31u - (unsigned)__builtin_clz(p); l16 = b * 16u + (b >= 4 ? (p >> (b - 4)) & 15u : 0u); }
    m = l16 > 23u * 16u ? l16 - 23u * 16u : 0u;       /* log2 above 2^23 (-48 dB) in 1/16 */
    if (m > 128u) m = 128u;
    meter = m >= meter ? m : (meter > 3u ? meter - 3u : 0u);
    if (mode == 2) {
        w = (W - 2u * MARGIN) * nam_progress() / 255u;
        cut_fill(MARGIN, 70, W - MARGIN, 76, 3, RAISED);
        if (w) grad_box_cols(MARGIN, 70, W - MARGIN, 76, 3, MARGIN, MARGIN + (int)w);
    } else {
        int tx;
        v[4] = pct >= 100 ? '1' : ' '; v[5] = pct >= 10 ? (char)('0' + pct / 10 % 10) : ' '; v[6] = (char)('0' + pct % 10);
        tx = W - MARGIN - gp5_text_width(&rtr_label_12, "VOL 100");
        text(tx, 77, &rtr_label_12, v, MUTED);
        w = (unsigned)(tx - 6 - MARGIN);
        cut_fill(MARGIN, 70, MARGIN + (int)w, 76, 3, RAISED);
        if (mode == 1) cut_fill(MARGIN, 70, MARGIN + (int)(w * meter / 128u), 76, 3, GHOST);
        else grad_box_cols(MARGIN, 70, MARGIN + (int)w, 76, 3, MARGIN, MARGIN + (int)(w * meter / 128u));
    }
    blit();
}

/* the lists: three rows (the one picked in the middle, filled) and the row of background below them, drawn and sent
 * one per main-loop pass. A frame is drawn for the cursor it started with. */
static struct { int cursor; unsigned next; } bf = { 0, 4u };
static void row_cap(int s, const char **name, int *ok, int *playing)
{
    *ok = nam_slot_ok(s); *name = *ok ? nam_slot_name(s) : "empty"; *playing = s == nam_current();
}
static void row_ir(int r, const char **name, int *ok, int *playing)   /* row 0: NONE; row r: IR r */
{
    *ok = r == 0 || nam_ir_ok(r - 1);
    *name = r == 0 ? "none" : *ok ? nam_ir_name(r - 1) : "empty";
    *playing = r == nam_ir_current() + 1;
}
static void row_preset(int n, const char **name, int *ok, int *playing)
{
    static char pn[4] = "P0";
    *ok = gp5_preset_used((unsigned)n); pn[1] = (char)('1' + n);
    *name = !*ok ? "empty" : gp5_preset_name((unsigned)n)[0] ? gp5_preset_name((unsigned)n) : pn;
    *playing = n == gp5_preset_current();
}
static int bank_row(void)                            /* the next row of the frame; 1 while more are left */
{
    unsigned k = bf.next;
    if (k >= 4u) return 0;
    if (k < 3u) {
        int len = list_len(), s = (bf.cursor + (int)k - 1 + len) % len, hl = k == 1u, ok, playing, y = HEAD_H + (int)k * ROW_H;
        char n[4] = "00", up[32];
        const char *name;
        if (blist == 2u) row_preset(s, &name, &ok, &playing); else if (blist) row_ir(s, &name, &ok, &playing); else row_cap(s, &name, &ok, &playing);
        if (!ok && hl && (int)(ticks - show_empty_until) < 0) name = "nothing to load";
        band_at(y, ROW_H, 0); bg_fill();
        if (hl) grad_box(0, y + 1, W, y + ROW_H, 6);
        if (blist == 1u && s == 0) { n[0] = '-'; n[1] = '-'; } else num2(n, blist == 1u ? s : s + 1);
        upcopy(up, name, sizeof up);
        text(MARGIN + 1, y + 18, &rtr_display_19, n, hl ? INK : ok ? PINK : GHOST);
        text(MARGIN + 23, y + 16, &rtr_label_16, up, hl ? INK : ok ? INK : GHOST);
        if (hl) grad_box_cols(0, y + 1, W, y + ROW_H, 6, W - 18, W);   /* long names end before the mark */
        else box(W - 18, y, 18, ROW_H, BG);
        if (playing) cut_fill(W - 14, y + 8, W - 8, y + 14, 2, hl ? INK : PINK);   /* the one playing */
        blit();
    } else {                                                                      /* the row left at the bottom */
        band_at(HEAD_H + 3 * ROW_H, GP5_SCREEN_H - HEAD_H - 3u * ROW_H, 0); bg_fill(); blit();
    }
    return ++bf.next < 4u;
}

/* the TONE page: input, gate, bass, mid, treble, output of the capture playing, a row each (16 px), drawn one at a time */
#define TROW_H 16
static void tone_text(char *b, unsigned k, unsigned v)   /* "OFF", "-55 dB", "+3 dB", "0 dB" */
{
    if (k >= 4u) { half_db(b, (int)v - (int)(k == 4u ? LV_OUT0 : LV_IN0)); return; }
    int d = k == 0 ? -(91 - (int)v) : (int)v - (int)NAM_EQ_FLAT, a = d < 0 ? -d : d, n = 0;
    if (k == 0 && v == 0) { b[0] = 'O'; b[1] = 'F'; b[2] = 'F'; b[3] = 0; return; }
    if (d) b[n++] = d < 0 ? '-' : '+';
    if (a >= 10) b[n++] = (char)('0' + a / 10);
    b[n++] = (char)('0' + a % 10); b[n++] = ' '; b[n++] = 'd'; b[n++] = 'B'; b[n] = 0;
}
static unsigned tone_top(void) { return edit_row < 4u ? 0u : edit_row - 3u; }   /* the first row shown (4 fit) */
static void draw_tone_row(unsigned row, const uint8_t v[TN])
{
    static const char *const lab[TN] = { "GATE", "BASS", "MID", "TREBLE", "OUTPUT", "INPUT" };
    unsigned k = trow[row];
    char val[12], show[16];
    const gp5_font_t *f = &rtr_label_14;
    int sel = row == edit_row, adj = sel && adjusting, i = 0, j = 0, y = HEAD_H + (int)(row - tone_top()) * TROW_H;
    tone_text(val, k, v[k]);
    if (adj) show[i++] = '<', show[i++] = ' ';
    while (val[j]) show[i++] = val[j++];
    if (adj) show[i++] = ' ', show[i++] = '>';
    show[i] = 0;
    band_at(y, TROW_H, 0); bg_fill();
    if (sel && !adj) grad_box(0, y + 1, W, y + TROW_H, 5);
    if (adj) {                                       /* adjusting: an outlined row and the value as a bar from its 0 */
        int bx0 = 54, bx1 = 92, z = bx0 + (bx1 - bx0) * tdef[k] / tmax[k], at = bx0 + (bx1 - bx0) * v[k] / tmax[k], by = y + 8;
        cut_fill(0, y + 1, W, y + TROW_H, 5, SURF); cut_outline(0, y + 1, W, y + TROW_H, 5, PINK);
        hline(bx0, bx1, by, DOT_OFF);
        box(z, by - 3, 1, 7, MUTED);
        if (at != z) grad_box_cols(bx0, by - 1, bx1 + 1, by + 2, 0, at < z ? at : z + 1, (at < z ? z : at) + 1);
    }
    text(MARGIN + 2, y + 13, f, lab[k], sel ? INK : MUTED);
    text_r(W - MARGIN - 2, y + 13, f, show, adj ? PINK : INK);
    blit();
}

/* The power-on screen: NAM LOADER, large, while SPLASH_TICKS run; drawn a strip per pass */
static int draw_splash(int force)
{
    static unsigned next = 8u, sh_w = 999u;
    unsigned wbar = (ticks >= SPLASH_TICKS ? 80u : 80u * ticks / SPLASH_TICKS) / 4u * 4u;
    if (force) next = 0;
    if (next >= 8u) { if (wbar == sh_w) return 0; next = 7u; }    /* the bar grows: its strip again */
    band_at((int)next * 10, 10, 1); bg_fill();
    grad_text((W - gp5_text_width(&rtr_display_36, "NAM LOADER")) / 2, 46, &rtr_display_36, "NAM LOADER", 0);
    text((W - gp5_text_width(&rtr_small_10, "// NEURAL AMP MODELER")) / 2, 60, &rtr_small_10, "// NEURAL AMP MODELER", MUTED);
    cut_fill(40, 67, 120, 71, 2, RAISED);
    if (wbar) grad_box_cols(40, 67, 120, 71, 2, 40, 40 + (int)wbar);
    blit();
    if (next == 7u) sh_w = wbar;
    return ++next < 8u;
}

/* The tuner's screen (the platform calls it while the tuner is shown: OpenGP5's fw_tuner_draw) */
int fw_tuner_draw(int force, int note, int cents, int dry)
{
    static const char *const NAMES[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static int sh_note = -2, sh_c = 999;
    static unsigned next = 7u;
    int in_tune = note >= 0 && cents >= -3 && cents <= 3;
    if (force) { head_frame("TUNER", INK, -1, dry ? "BYPASS - DRY" : "BYPASS - MUTED"); next = 0; sh_note = note; sh_c = cents; return 1; }
    if (next >= 7u) {
        if (note == sh_note && (note < 0 || cents == sh_c)) return 0;
        sh_note = note; sh_c = cents; next = 0;
    }
    band_at(HEAD_H + (int)next * 9, next == 6u ? 10u : 9u, 1); bg_fill();   /* rows 16..79: 6 strips of 9, one of 10 */
    {
        const char *n = sh_note < 0 ? "-" : NAMES[sh_note];
        int nx = W / 2 - gp5_text_width(&rtr_display_40, n) / 2, y = 68, i;
        grad_text(nx, 50, &rtr_display_40, n, sh_note < 0);
        if (sh_note >= 0) {                          /* the cents: +12, -3, 0 */
            char s[5]; int a = sh_c < 0 ? -sh_c : sh_c, k = 0;
            if (sh_c) s[k++] = sh_c > 0 ? '+' : '-';
            if (a >= 10) s[k++] = (char)('0' + a / 10);
            s[k++] = (char)('0' + a % 10); s[k] = 0;
            text(W / 2 + 18, 28, &rtr_label_12, s, in_tune ? GREEN : MUTED);
        }
        for (i = -10; i <= 10; i++)                  /* the meter: -50 .. +50 cents, a mark every 5 */
            box(W / 2 + i * 7, y - (i % 5 ? 4 : 7) + 1, 1, i % 5 ? 4 : 7, i ? (rgb_t){ 70, 40, 60 } : INK);
        if (sh_note >= 0) {
            int at = W / 2 + sh_c * 7 / 5;
            cut_fill(at - 3, y - 12, at + 4, y - 7, 2, in_tune ? GREEN : PINK);
        }
        hline(MARGIN, W - MARGIN - 1, 73, BORDER);
    }
    blit();
    return ++next < 7u;
}

int fw_draw(int force)
{
    static unsigned sh_mode = 99, sh_cur = 99, sh_cursor = 99, sh_emp, sh_foot, part, splash = 1;
    static int sh_off = -1;
    static unsigned name_t0;                         /* a new name starts its scrolling from the start */
    static uint32_t sh_tone = 0xFFFFFFFFu;
    unsigned mode = (int)(ticks - saved_until) < 0 ? 5u : editing ? 4u : browsing ? 3u
                  : (nam_busy() || (int)(ticks - loading_until) < 0) ? 2u : nam_bypass ? 1u : 0u;
    unsigned cur = (unsigned)(nam_current() + 1) | (unsigned)(nam_ir_current() + 1) << 8 | page << 16 | blist << 18
                 | (unsigned)nam_cab_is_on() << 20 | (unsigned)(gp5_preset_current() + 1) << 21 | (unsigned)gp5_preset_dirty() << 25
                 | (unsigned)((int)(ticks - no_presets_until) < 0) << 26,
             emp = (int)(ticks - show_empty_until) < 0;
    if (splash) {                                    /* at power-on, until it has run and a control was used */
        if (ticks < SPLASH_TICKS && !editing && !browsing && page == 0u) { int more = draw_splash(force); if (more || ticks < SPLASH_TICKS) return more; }
        splash = 0; force = 1;
    }
    if (force || mode != sh_mode || cur != sh_cur) {
        if (cur != sh_cur || mode == 2) name_t0 = ticks;
        draw_head(mode); sh_mode = mode; sh_cur = cur;
        sh_off = -1; sh_cursor = 99; sh_tone = 0xFFFFFFFFu;   /* the rest follows on the next passes */
        nf.next = NAME_STRIPS;                       /* (a name frame half sent is started again) */
        bf.next = 4u;                                /* (and a list frame) */
        return 1;
    }
    if (mode == 4) {                                 /* the TONE page: a changed row redrawn per pass */
        static unsigned sh_adj = 99, next;
        uint8_t v[TN]; uint32_t key; unsigned k;
        tone_get(v);
        key = 2166136261u;
        for (k = 0; k < TN; k++) key = (key ^ v[k]) * 16777619u;
        key ^= tone_top() << 28;
        if (key != sh_tone || adjusting != sh_adj || edit_row != sh_cursor) {
            if (adjusting != sh_adj) { sh_adj = adjusting; draw_head(4); return 0; }   /* its hint */
            sh_tone = key; sh_cursor = edit_row; next = 0;
        }
        for (k = next; k < 4; k++) { draw_tone_row(tone_top() + k, v); next = k + 1; return 0; }
        return 0;
    }
    if (mode == 3) {
        if (bf.next < 4u) return bank_row();         /* the frame on its way first */
        if ((unsigned)cursor != sh_cursor || emp != sh_emp) { bf.cursor = cursor; bf.next = 0; sh_cursor = (unsigned)cursor; sh_emp = emp; return bank_row(); }
        return 0;
    }
    if (part++ & 1u) {                               /* name and footer take turns */
        int pc = gp5_preset_current(), ir = nam_ir_current();
        const char *n = page == 2u ? (pc < 0 ? "no preset" : gp5_preset_name((unsigned)pc)[0] ? gp5_preset_name((unsigned)pc) : nam_name())
                      : page ? (ir >= 0 ? nam_ir_name(ir) : "no IR") : nam_name();
        int off = page == 2u ? 0 : scroll_off(n, ticks - name_t0);
        int dim = mode == 1 || (page == 1u && (ir < 0 || !nam_cab_is_on()));   /* not heard: grey */
        if (nf.next < NAME_STRIPS) return name_strip();   /* the frame on its way first (more to do: say so) */
        if (off != sh_off) {
            nf.s = n; nf.off = off; nf.dim = dim; nf.kind = page == 2u; nf.pnum = pc; nf.subc = MUTED; nf.sub[0] = 0;
            if (page == 0u) {                        /* NAM: its IR, and the preset loaded */
                upcopy(nf.sub, "IR: ", sizeof nf.sub);
                cat(nf.sub, ir < 0 ? "none" : !nam_cab_is_on() ? "off" : nam_ir_name(ir), 30);
                if (pc >= 0) { char p[5] = "  P0"; p[3] = (char)('1' + pc); cat(nf.sub, p, sizeof nf.sub); if (gp5_preset_dirty()) cat(nf.sub, "*", sizeof nf.sub); }
            } else if (page == 1u) {                 /* CAB: the capture it is on */
                upcopy(nf.sub, nam_cab_is_on() ? "ON " : "CAB OFF - ", sizeof nf.sub); cat(nf.sub, nam_name(), sizeof nf.sub);
            } else if (pc < 0) upcopy(nf.sub, "PUSH TO PICK ONE", sizeof nf.sub);
            else if (gp5_preset_dirty()) { upcopy(nf.sub, "CHANGED - SAVE IN THE LIST", sizeof nf.sub); nf.subc = PINK; }
            else upcopy(nf.sub, nam_name(), sizeof nf.sub);
            nf.next = 0; sh_off = off;
            return name_strip();
        }
    } else if (ticks - sh_foot >= 3u) {              /* ~30 times a second */
        draw_foot(mode); sh_foot = ticks;
    }
    return 0;
}

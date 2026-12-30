/* SPDX-License-Identifier: GPL-3.0-only
 * TONITOR (dougjberman's fork): HOME pressed twice goes back to the sound before, a step at a time, BACK_N steps on
 * each track (not kept at power-off).
 *
 * A sound is kept as a preset is (sound_rec: what draws it again bit for bit) with what the player made of it: EDIT's
 * macros, its envelope, its modulation. It is kept as a new one takes its place: by HOME, by the families (SHIFT +
 * PRESETS), by a preset loaded. Back is on the engine the track plays now; the others' sounds wait for theirs.
 *
 * One press or two is known only after HOME_WAIT ms, so a new sound waits that long: drawn at once, going back would
 * first play a sound nobody asked for, into whatever is held or looping. Any other button ends the wait. */
#ifndef HOME_WAIT
#define HOME_WAIT 300u
#endif
#define BACK_N 6u
typedef struct {
    uint32_t seed, word;                         /* sound_rec's */
    uint8_t kind, eng, env_on;
    int8_t mac[NMAC], env[4];
    mod_t mod;
} back_t;
static back_t back_s[NLAYER][BACK_N];            /* oldest first */
static uint8_t back_n[NLAYER];
static struct { uint32_t at; uint8_t on, same; } home;   /* HOME pressed once */
static void sound_rec(uint32_t l, uint32_t e, uint32_t *seed, uint32_t *word, uint8_t *kind);   /* (sessions.c) */

static void back_get(uint32_t l, back_t *b)      /* the track's sound now */
{
    uint32_t e = ui.engine[l];
    memset(b, 0, sizeof *b);
    sound_rec(l, e, &b->seed, &b->word, &b->kind);
    b->eng = (uint8_t)e;
    b->env_on = ui.env_on[l][e];
    memcpy(b->mac, ui.mac[l][e], NMAC);
    memcpy(b->env, ui.env[l][e], 4u);
    b->mod = lay_mod[l];
}
static void back_drop(uint32_t l, uint32_t i)    /* its i-th forgotten */
{
    for (back_n[l]--; i < back_n[l]; i++)
        back_s[l][i] = back_s[l][i + 1u];
}
static void back_keep(uint32_t l, const back_t *b)
{
    if (back_n[l] == BACK_N)
        back_drop(l, 0);
    back_s[l][back_n[l]++] = *b;
}
static void back_go(uint32_t l)
{
    uint32_t e = ui.engine[l], i = back_n[l];
    back_t b;
    while (i && back_s[l][i - 1u].eng != e)
        i--;
    ui.home_until = fm1_ms + 300u;
    if (!i) {
        say("NO EARLIER", 900);
        return;
    }
    b = back_s[l][i - 1u];
    if (!sound_from_seed(l, e, b.seed, b.word >> 24 & 3u, b.word >> 20 & 15u, (int32_t)(b.word & 0xFFFFFu), b.kind)) {
        say("BUSY", 900);
        return;
    }
    back_drop(l, i - 1u);
    ui.env_on[l][e] = b.env_on;
    memcpy(ui.mac[l][e], b.mac, NMAC);
    memcpy(ui.env[l][e], b.env, 4u);
    mac_apply(l);
    lay_mod[l] = b.mod;
    say("BACK", 700);
    ui.force = 1;
}
/* each pass: HOME pressed (same: with SHIFT), another button pressed, or neither */
static void new_sound(int same);
static void home_step(int press, int same, int other)
{
    if (home.on && (other || (!press && (uint32_t)(fm1_ms - home.at) >= HOME_WAIT))) {
        home.on = 0;
        new_sound(home.same);
    }
    if (!press)
        return;
    if (home.on) {
        home.on = 0;
        back_go(ui.sel);
        return;
    }
    home.on = 1;
    home.same = (uint8_t)same;
    home.at = fm1_ms;
    ui.home_until = fm1_ms + 300u;               /* (its light at once) */
    if (!HOME_WAIT)
        home_step(0, 0, 0);
}

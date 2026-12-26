/* SPDX-License-Identifier: GPL-3.0-only
 * TONITOR (dougjberman's fork): the machine kept as it was left, and there again at the next start.
 *
 * A record of the sessions' store like a session's (sessions.c), number AUTO_NUM, apart from the 64 slots: no session
 * is written over by itself. After its body, the number of the session loaded (so SAVE held still saves into that).
 *
 * A save stops the sound for a moment, so it waits for silence: nothing sounding, no loop or sequencer playing, no key
 * down for AUTO_QUIET ms, and the machine the same at two looks a second apart (a knob still turning is not a
 * moment to save). Only a change is written. The store's sectors are used in turn, and it gives way to anything the
 * player saves (ses_place).
 *
 * At the start: not after a failed start (whatever it holds cannot keep the FM-1 from starting), nor with HOME held:
 * a new machine, as the official build always starts. */
#define AUTO_QUIET 2500u
static struct {
    uint32_t sum;                                /* the machine as last written (ses_sum) */
    uint32_t seen;                               /* .. at the last look */
    uint32_t at, busy;                           /* the last look; the last time something sounded */
} autos;

static uint32_t ses_sum(void)                    /* the machine now, as a number: its body's length and CRC */
{
    ss_begin(SS_COUNT, 0);
    ss.pos = sizeof(ses_head_t);
    ses_emit();
    ses_out(&ses.current, 2u);
    return (uint32_t)ss.crc | ss.pos << 16;
}
static void auto_tick(int quiet)
{
    uint32_t s;
    if (!quiet || !ses.ok) {
        autos.busy = fm1_ms;
        return;
    }
    if ((uint32_t)(fm1_ms - autos.busy) < AUTO_QUIET || (uint32_t)(fm1_ms - autos.at) < 1000u)
        return;
    autos.at = fm1_ms;
    s = ses_sum();
    if (s == autos.sum || s != autos.seen) {
        autos.seen = s;
        return;
    }
    say(ses_save(AUTO_NUM) == SES_OK ? "SAVED" : "NOT SAVED", 700);
    autos.sum = autos.seen = ses_sum();          /* (not written, the store full: again once something changes) */
}
static void auto_load(int ok)                    /* at the start, the audio running */
{
    int i = ses_find(AUTO_NUM);
    if (ok && i >= 0 && ses_load((uint32_t)i) == SES_OK) {
        ses_head_t h;
        uint16_t c;
        uint32_t base = SES_LO + ses.sect[i] * SES_SECT;
        ses_flash_read(base, &h, sizeof h);
        ses_flash_read(base + h.len - 2u, &c, 2u);
        ses.current = c <= SES_SLOTS && ses_find(c) >= 0 ? c : 0u;
    }
    autos.sum = autos.seen = ses_sum();          /* (a new machine too: what was left is not written over by a start
                                                  * alone, only once the player changes something) */
    autos.busy = fm1_ms;
}

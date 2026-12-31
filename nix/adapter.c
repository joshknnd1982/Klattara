/* SPDX-License-Identifier: MIT
 * adapter.c: Klattara for the shared Speech Dispatcher module (sd_engine.c). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "klattara.h"
#include "sd_engine.h"

const char *const sdm_name = "klattara";
const int sdm_charset = SDM_UTF8;
const int sdm_max_chunk = 600;
const int sdm_gap_ms = 0;                /* its sentences bring their own pauses */
static KlattaraEngine *h;

const SdmVoice *sdm_voices(int *n)
{
    static SdmVoice v[64];
    static int count;
    if (!count)
        for (; count < klattara_voice_count() && count < 64; count++) {
            v[count].name = klattara_voice_full_name(count);
            v[count].lang = "en-US";
            v[count].variant = "none";
            v[count].kind = klattara_voice_gender(count) == KLATTARA_FEMALE ? 'f' : 'm';
        }
    *n = count;
    return v;
}
int sdm_rate(void) { return 22050; }
int sdm_open(const char *dir, char *err, int size)
{
    (void)dir;
    h = klattara_create(22050);
    if (!h) snprintf(err, (size_t)size, "Klattara did not start");
    return h ? 0 : -1;
}

typedef struct { short *pcm; long n, cap; } Sound;
static int straight(void *user, const int16_t *pcm, int count) { return sdm_out(user, pcm, count, -1); }
static int keep(void *user, const int16_t *pcm, int count)
{
    Sound *s = (Sound *)user;
    if (s->n + count > s->cap) {
        short *q = (short *)realloc(s->pcm, (size_t)(s->cap = (s->n + count) * 2) * sizeof *q);
        if (!q) return 1;
        s->pcm = q;
    }
    memcpy(s->pcm + s->n, pcm, (size_t)count * sizeof *pcm);
    s->n += count;
    return sdm_out(NULL, NULL, 0, -1);
}
static double within(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
int sdm_speak(const char *text, const SdmParams *p, const int *offs, const int *ids, int n)
{
    Sound s = { NULL, 0, 0 };
    char *t = strdup(text), *c;
    int rc;
    if (!t) return -1;
    /* "[:" starts Klattara's own commands, and this is someone else's text */
    for (c = t; *c; c++) if (*c == '[') *c = '('; else if (*c == ']') *c = ')';
    klattara_set_voice(h, p->voice);
    klattara_set_rate(h, pow(2, (p->rate - 50) / (p->rate > 50 ? 20.0 : 50.0)));
    klattara_set_pitch(h, within(klattara_voice_pitch(p->voice) * pow(2, (p->pitch - 50) / 50.0), 40, 550));
    klattara_set_volume(h, p->volume / 100.0);
    if (!n) rc = klattara_speak(h, t, KLATTARA_READ_TEXT, straight, NULL);
    else {                               /* marks are placed once the piece's length is known */
        rc = klattara_speak(h, t, KLATTARA_READ_TEXT, keep, &s);
        if (rc == KLATTARA_OK) sdm_out_spread(s.pcm, s.n, (int)strlen(t), offs, ids, n);
        free(s.pcm);
    }
    free(t);
    return rc < 0 ? rc : 0;
}
void sdm_abort(void) { }                 /* the callback's answer stops it */

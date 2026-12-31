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
const int sdm_max_chunk = 300;
const int sdm_gap_ms = 0;                /* its sentences bring their own pauses */
const int sdm_cut_at_marks = 1;
const char *const sdm_names = "";
const int sdm_has_pitch = 1;
const int sdm_has_range = 1;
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
static const char *const tracts[] = { "male", "female" };
enum { O_HS, O_RG, O_BR, O_RC, O_OQ, O_SM, O_FL, O_F4, O_B4, O_F5, O_B5, O_F6, O_B6, O_VVL, O_FVL, O_AVL, O_NVL, O_FA, O_HA, O_ST, O_QK, O_LX, O_GENDER, O_WPM, O_HERTZ, O_ABBREV, O_PHRASE, O_RATE, O_RAW };
SdmOption sdm_options[] = {
    SDM_NUMBER("HeadSize", "the size of the head, in percent; larger is deeper", 64, 135, SDM_OWN),
    SDM_NUMBER("Roughness", "how uneven the voice is", 0, 100, SDM_OWN),
    SDM_NUMBER("Breathiness", "the level of breath in the voice, in decibels", 0, 72, SDM_OWN),
    SDM_NUMBER("Richness", "more is thinner and buzzier, less is fuller", 0, 100, SDM_OWN),
    SDM_NUMBER("OpenQuotient", "how long the vocal folds stay open, in percent; it sets the same thing as Richness, and wins", 20, 90, SDM_OWN),
    SDM_NUMBER("Smoothness", "how much the edge is taken off the voice", 0, 100, SDM_OWN),
    SDM_NUMBER("Flutter", "how much the pitch wavers", 0, 100, SDM_OWN),
    SDM_NUMBER("F4", "the fourth formant, in hertz", 2000, 6000, SDM_OWN),
    SDM_NUMBER("F4Bandwidth", "its bandwidth, in hertz", 100, 4000, SDM_OWN),
    SDM_NUMBER("F5", "the fifth formant, in hertz", 2500, 6000, SDM_OWN),
    SDM_NUMBER("F5Bandwidth", "its bandwidth, in hertz", 100, 4000, SDM_OWN),
    SDM_NUMBER("F6", "the sixth formant, in hertz", 3000, 9000, SDM_OWN),
    SDM_NUMBER("F6Bandwidth", "its bandwidth, in hertz", 100, 4000, SDM_OWN),
    SDM_NUMBER("VoicingLevel", "how loud voiced sounds are, in percent", 0, 200, SDM_OWN),
    SDM_NUMBER("FricationLevel", "how loud hissing sounds are, in percent", 0, 200, SDM_OWN),
    SDM_NUMBER("AspirationLevel", "how loud h and puffs of air are, in percent", 0, 200, SDM_OWN),
    SDM_NUMBER("NasalLevel", "how loud m, n and ng are, in percent", 0, 200, SDM_OWN),
    SDM_NUMBER("BaselineFall", "how far the pitch falls through a phrase", 0, 90, SDM_OWN),
    SDM_NUMBER("HatRise", "how high the slow rise over a phrase goes", 0, 100, SDM_OWN),
    SDM_NUMBER("StressRise", "how large the accent on stressed words is", 0, 100, SDM_OWN),
    SDM_NUMBER("Quickness", "how quickly the pitch responds", 0, 100, SDM_OWN),
    SDM_NUMBER("LaxBreathiness", "breath at the ends of sentences", 0, 100, SDM_OWN),
    { "VocalTract", "which model of the vocal tract is used", 0, 1, SDM_OWN, tracts, 0, SDM_OWN },
    SDM_NUMBER("WordsPerMinute", "a fixed rate, 30 to 1920; 0 follows the screen reader", 0, 1920, 0),
    SDM_NUMBER("PitchHertz", "a fixed pitch, 40 to 550; 0 follows the screen reader", 0, 550, 0),
    SDM_YES_NO("Abbreviations", "whether abbreviations are read in full", 1),
    SDM_YES_NO("PhrasePrediction", "whether long sentences are broken into phrases", 0),
    SDM_NUMBER("SampleRate", "samples a second", 8000, 96000, 22050),
    SDM_YES_NO("EmbeddedCommands", "whether Klattara's commands in square brackets, its phonemes and its singing are obeyed", 0),
    SDM_END };
#define OPT(o) (sdm_options[o].value)
int sdm_rate(void) { return OPT(O_RATE); }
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
void sdm_configure(void)
{
    static int rate = 22050;
    if (rate != OPT(O_RATE)) {
        KlattaraEngine *fresh = klattara_create(OPT(O_RATE));
        if (fresh) { klattara_destroy(h); h = fresh; rate = OPT(O_RATE); }
    }
    klattara_set_abbreviations(h, OPT(O_ABBREV));
    klattara_set_phrase_prediction(h, OPT(O_PHRASE));
}
/* The voice, with the settings that are not left to it, as a [:cv] command. */
static int silent(void *user, const int16_t *pcm, int count) { (void)user; (void)pcm; (void)count; return 0; }
static void dress(int voice)
{
    static const char *const code[] = { "hs", "rg", "br", "rc", "oq", "sm", "fl", "f4", "b4", "f5", "b5", "f6", "b6", "vvl", "fvl", "avl", "nvl", "fa", "ha", "st", "qk", "lx" };
    char s[640] = "[:cv";
    int i, n = 4;
    klattara_set_voice(h, voice);
    if (OPT(O_GENDER) != SDM_OWN) klattara_set_gender(h, OPT(O_GENDER) ? KLATTARA_FEMALE : KLATTARA_MALE);
    for (i = 0; i < (int)(sizeof code / sizeof *code); i++)
        if (OPT(i) != SDM_OWN && !(i == O_RC && OPT(O_OQ) != SDM_OWN))
            n += snprintf(s + n, sizeof s - (size_t)n, " %s %d", code[i], OPT(i));
    if (n > 4) { strcpy(s + n, "]"); klattara_speak(h, s, KLATTARA_READ_TEXT, silent, NULL); }
}
int sdm_speak(const char *text, const SdmParams *p, const int *offs, const int *ids, int n)
{
    Sound s = { NULL, 0, 0 };
    char *t = strdup(text), *c;
    int rc;
    if (!t) return -1;
    /* "[:" starts Klattara's own commands, and this is someone else's text */
    for (c = t; *c && !OPT(O_RAW); c++) {
        if (*c == '[') *c = '(';
        else if (*c == ']') *c = ')';
    }
    dress(p->voice);
    klattara_set_rate(h, pow(2, (p->rate - 50) / (p->rate > 50 ? 20.0 : 50.0)));
    klattara_set_pitch(h, within(klattara_voice_pitch(p->voice) * pow(2, (p->pitch - 50) / 50.0), 40, 550));
    if (OPT(O_WPM)) {
        char cmd[32];
        snprintf(cmd, sizeof cmd, "[:speed %d]", OPT(O_WPM) < 30 ? 30 : OPT(O_WPM));
        klattara_speak(h, cmd, KLATTARA_READ_TEXT, silent, NULL);
    }
    if (OPT(O_HERTZ)) klattara_set_pitch(h, within(OPT(O_HERTZ), 40, 550));
    klattara_set_inflection(h, p->range <= 50 ? klattara_voice_inflection(p->voice) * p->range / 50.0
        : klattara_voice_inflection(p->voice) + (2.5 - klattara_voice_inflection(p->voice)) * (p->range - 50) / 50.0);
    klattara_set_volume(h, p->volume / 100.0);
    while (n && (size_t)offs[0] <= strspn(text, " ")) {      /* marks before the text */
        sdm_out(NULL, NULL, 0, ids[0]);
        offs++; ids++; n--;
    }
    if (!n) rc = klattara_speak(h, t, KLATTARA_READ_TEXT, straight, NULL);
    else {                               /* others are placed once the piece's length is known */
        rc = klattara_speak(h, t, KLATTARA_READ_TEXT, keep, &s);
        if (rc == KLATTARA_OK) sdm_out_spread(s.pcm, s.n, (int)strlen(t), offs, ids, n);
        free(s.pcm);
    }
    free(t);
    return rc < 0 ? rc : 0;
}
void sdm_abort(void) { }                 /* the callback's answer stops it */

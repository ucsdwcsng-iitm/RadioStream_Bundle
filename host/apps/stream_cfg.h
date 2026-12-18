/*
 * stream.cfg: one text file with the settings of a run, read by the bridge, the producer and the consumer. Lines "name = value", # starts a
 * comment. A name that is not known, or a value that is not possible, is an error, so that a typing mistake does not go unnoticed.
 */
#ifndef STREAM_CFG_H
#define STREAM_CFG_H
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int layers_ul, layers_dl;           /* channels for receiving and sending */
    int bandwidth;                      /* MHz */
    int slot[20];                       /* 0 idle, 1 UL, 2 DL, 3 both */
    double nco_ul[20], nco_dl[20];      /* carrier in MHz for each slot of a frame, for receiving and sending */
    int hop_ul, hop_dl;                 /* 1: the carrier is given for each slot */
    long num_slots;                     /* 0: until Ctrl+C */
    int sender_core;                    /* UL forwarding thread of the bridge */
} stream_cfg;

/* Frequency word of the RFSoC mixers: 48 bits, 2^48 = the converter rate of 4915.2 MHz. Sending needs +carrier, receiving -carrier; then both
   spectra are the right way round in the first and in the second Nyquist zone (measured on the board at 500 and 3650 MHz). */
static inline uint64_t stream_cfg_nco_word(double mhz) { return (uint64_t)(int64_t)llround(mhz / 4915.2 * 281474976710656.0) & 0xFFFFFFFFFFFFull; }

/* "schedule": 20 letters - U D B into slot[]. 0 = ok. */
static inline int stream_cfg_schedule(const char *v, int *slot)
{
    if (strlen(v) != 20) return -1;
    for (int i = 0; i < 20; i++)
        switch (toupper((unsigned char)v[i])) {
        case '-': slot[i] = 0; break;
        case 'U': slot[i] = 1; break;
        case 'D': slot[i] = 2; break;
        case 'B': slot[i] = 3; break;
        default: return -1;
        }
    return 0;
}

/* Up to max frequencies, separated by commas. Returns how many, 0 if something is wrong. */
static inline int stream_cfg_mhz(const char *v, double *mhz, int max)
{
    for (int n = 0; n < max; ) {
        char *end;
        mhz[n] = strtod(v, &end);
        if (end == v || !(mhz[n] >= 0 && mhz[n] < 4915.2)) return 0;
        n++;
        while (isspace((unsigned char)*end)) end++;
        if (!*end) return n;
        if (*end != ',') return 0;
        v = end + 1;
    }
    return 0;
}

/* Reads a settings file into *c; prints every wrong line. 0 = ok, -1 = error. */
static inline int stream_cfg_load(const char *file, stream_cfg *c)
{
    int n_ul = 1, n_dl = 1; double ul[4] = { 500 }, dl[4] = { 500 };
    *c = (stream_cfg){ .layers_ul = 1, .layers_dl = 1, .bandwidth = 100, .sender_core = 6 };
    for (int i = 0; i < 20; i++) c->slot[i] = 3;
    FILE *f = fopen(file, "r");
    if (!f) { perror(file); return -1; }
    char line[1024]; int n = 0, bad = 0;
    while (fgets(line, sizeof(line), f)) {
        n++;
        line[strcspn(line, "#\r\n")] = 0;
        char *eq = strchr(line, '='), *k = line, *v, *e;
        while (isspace((unsigned char)*k)) k++;
        if (!*k) continue;
        if (!eq) { fprintf(stderr, "%s, line %d: \"name = value\" expected\n", file, n); bad = 1; continue; }
        *eq = 0; v = eq + 1;
        for (e = eq; e > k && isspace((unsigned char)e[-1]); ) *--e = 0;
        while (isspace((unsigned char)*v)) v++;
        for (e = v + strlen(v); e > v && isspace((unsigned char)e[-1]); ) *--e = 0;
        char *end = v; int ok = 1;
        if (!strcmp(k, "layers_ul")) { c->layers_ul = (int)strtol(v, &end, 10); ok = !*end && (c->layers_ul == 1 || c->layers_ul == 2 || c->layers_ul == 4); }
        else if (!strcmp(k, "layers_dl")) { c->layers_dl = (int)strtol(v, &end, 10); ok = !*end && (c->layers_dl == 1 || c->layers_dl == 2); }
        else if (!strcmp(k, "bandwidth")) { c->bandwidth = (int)strtol(v, &end, 10); ok = !*end && c->bandwidth == 100; }
        else if (!strcmp(k, "schedule")) ok = stream_cfg_schedule(v, c->slot) == 0;
        else if (!strcmp(k, "nco_ul")) ok = (n_ul = stream_cfg_mhz(v, ul, 4)) > 0;
        else if (!strcmp(k, "nco_dl")) ok = (n_dl = stream_cfg_mhz(v, dl, 4)) > 0;
        else if (!strcmp(k, "nco_ul_slots")) ok = c->hop_ul = stream_cfg_mhz(v, c->nco_ul, 20) == 20;
        else if (!strcmp(k, "nco_dl_slots")) ok = c->hop_dl = stream_cfg_mhz(v, c->nco_dl, 20) == 20;
        else if (!strcmp(k, "num_slots")) { c->num_slots = strtol(v, &end, 10); ok = end != v && !*end && c->num_slots >= 0; }
        else if (!strcmp(k, "sender_core")) { c->sender_core = (int)strtol(v, &end, 10); ok = end != v && !*end && c->sender_core >= 0 && c->sender_core < 1024; }
        /* the others are used by run_stream.sh only */
        else if (!strcmp(k, "bridge_core") || !strcmp(k, "producer_core") || !strcmp(k, "consumer_core")) { long x = strtol(v, &end, 10); ok = end != v && !*end && x >= 0 && x < 1024; }
        else if (!strcmp(k, "slots_to_save")) { long x = strtol(v, &end, 10); ok = end != v && !*end && x > 0; }
        else if (!strcmp(k, "dl_input") || !strcmp(k, "ul_output") || !strcmp(k, "pcie_addr")) ok = *v != 0;
        else if (!strcmp(k, "board_addr") || !strcmp(k, "board_user") || !strcmp(k, "board_password")) { }      /* never printed */
        else if (!strcmp(k, "dl_deadline_us") || !strcmp(k, "ul_skip_slots") || !strcmp(k, "converter_rate") || !strcmp(k, "decimation") || !strcmp(k, "interpolation") ||
                 !strcmp(k, "sample_rate") || !strcmp(k, "samples_per_slot") || !strcmp(k, "slot_duration") || !strcmp(k, "nyquist_zone")) {
            fprintf(stderr, "%s, line %d: %s is fixed in this setup and can not be changed; put the # back\n", file, n, k); bad = 1; continue;
        }
        else { fprintf(stderr, "%s, line %d: unknown name \"%s\"\n", file, n, k); bad = 1; continue; }
        if (!ok) { fprintf(stderr, "%s, line %d: \"%s\" is not possible for %s\n", file, n, v, k); bad = 1; }
    }
    fclose(f);
    if (bad) return -1;
    /* nco_ul and nco_dl: one value, or one for each channel. In this bitstream all receivers share one mixer setting, and so do both transmitters. */
    for (int d = 0; d < 2; d++) {
        const char *k = d ? "nco_dl" : "nco_ul"; double *one = d ? dl : ul, *slots = d ? c->nco_dl : c->nco_ul; int cnt = d ? n_dl : n_ul, ch = d ? c->layers_dl : c->layers_ul;
        if (cnt != 1 && cnt != ch) { fprintf(stderr, "%s: %s has %d values, but there are %d channels\n", file, k, cnt, ch); bad = 1; }
        for (int i = 1; i < cnt; i++)
            if (one[i] != one[0]) { fprintf(stderr, "%s: %s: different carriers for the channels are not possible with this bitstream\n", file, k); bad = 1; break; }
        if (!(d ? c->hop_dl : c->hop_ul)) for (int i = 0; i < 20; i++) slots[i] = one[0];
    }
    return bad ? -1 : 0;
}

/* Carrier that stands for a direction when the board chooses the Nyquist zone: the first one in the zone that most slots need.
   *mixed = 1: the slots need both zones, but the converters can only be set to one. */
static inline double stream_cfg_zone_carrier(const double *mhz, int *mixed)
{
    int second = 0;
    for (int i = 0; i < 20; i++) second += mhz[i] > 2457.6;
    *mixed = second != 0 && second != 20;
    for (int i = 0; i < 20; i++) if ((mhz[i] > 2457.6) == (second > 10)) return mhz[i];
    return mhz[0];
}

/* File name: environment STREAM_CFG, otherwise ./stream.cfg */
static inline const char *stream_cfg_file(void) { const char *e = getenv("STREAM_CFG"); return e && *e ? e : "stream.cfg"; }
#endif

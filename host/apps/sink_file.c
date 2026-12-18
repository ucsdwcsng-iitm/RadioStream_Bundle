/* UL to a file: the first slots are kept in memory and written at the end, because a disk may be too slow for the live data.
   Arguments: [file, default ul_slots.bin] [number of slots, default 200]. The program ends by itself when they are complete.
   Next to the file, <file>.info says how it was recorded; read_captured_samples.m compares it with its arguments. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rs_client.h"
static const char *name; static char *buf; static size_t want, have, bytes; static int nch; static unsigned first_frame, first_slot;

/* Reserves memory for all slots to record. */
int sink_init(int argc, char **argv, int channels, size_t samples)
{
    nch = channels;
    name = argc > 1 ? argv[1] : "ul_slots.bin";
    want = argc > 2 ? strtoul(argv[2], NULL, 0) : 200;
    bytes = samples * 4;
    buf = want ? malloc(want * bytes) : NULL;
    if (!buf) { fprintf(stderr, "sink_file: no memory for %zu slots\n", want); return -1; }
    memset(buf, 0, want * bytes);       /* touch it now, not while slots arrive */
    return 0;
}
/* Copies the slot into memory; -1 when enough are recorded. */
int on_slot(const int16_t *iq, size_t samples, const rs_slot_info *info)
{
    (void)samples;
    if (have == 0) { first_frame = info->frame; first_slot = info->slot; printf("sink_file: first slot is frame %u, slot %u\n", info->frame, info->slot); }
    memcpy(buf + have * bytes, iq, bytes);
    return ++have == want ? -1 : 0;
}
/* Writes the file and <file>.info. */
void sink_exit(void)
{
    if (have == 0) { printf("sink_file: no slot received, nothing written\n"); free(buf); return; }
    FILE *f = fopen(name, "wb");
    if (!f || fwrite(buf, bytes, have, f) != have || fclose(f) != 0) printf("sink_file: can not write %s: %s\n", name, strerror(errno));
    else {
        printf("sink_file: %zu slots written to %s\n", have, name);
        char info[4096]; snprintf(info, sizeof(info), "%s.info", name);
        FILE *g = fopen(info, "w");
        if (!g || fprintf(g, "channels %d\nslots %zu\nsamples_per_slot_and_channel %zu\nfirst_frame %u\nfirst_slot %u\n", nch, have, bytes / 4 / nch, first_frame, first_slot) < 0 || fclose(g) != 0)
            printf("sink_file: can not write %s\n", info);
    }
    free(buf);
}

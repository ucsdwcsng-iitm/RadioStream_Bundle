/* DL from a text file with one 32-bit hex word (QQQQIIII) per sample; the slot in the file is sent again and again. Argument: file. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rs_client.h"
static uint32_t *slot;

/* Reads one slot from the file; it must have exactly the samples of one slot. */
int source_init(int argc, char **argv, int channels, size_t samples)
{
#ifdef RUNTIME_CONFIG
    (void)channels;
    if (argc < 2) { fprintf(stderr, "source_file: name of the file with the samples, please\n"); return -1; }
    const char *name = argv[1];
#else
    const char *name = argc > 1 ? argv[1] : channels == 1 ? "single_layer_5g.txt" : channels == 2 ? "double_layer_5g.txt" : channels == 4 ? "four_layer_5g.txt" : "eight_layer_5g.txt";
#endif
    FILE *f = fopen(name, "r");
    if (!f) { perror(name); return -1; }
    slot = malloc(samples * 4);
    for (size_t i = 0; slot && i < samples; i++)
        if (fscanf(f, "%x", &slot[i]) != 1) { fprintf(stderr, "%s: only %zu of %zu samples\n", name, i, samples); fclose(f); return -1; }
    unsigned more;
    if (slot && fscanf(f, "%x", &more) == 1) { fprintf(stderr, "%s: more than %zu samples; was it made for more channels?\n", name, samples); fclose(f); return -1; }
    fclose(f);
    return slot ? 0 : -1;
}
/* Sends the same slot every time. */
int fill_slot(int16_t *iq, size_t samples, const rs_slot_info *info) { (void)info; memcpy(iq, slot, samples * 4); return 0; }
/* Frees the slot. */
void source_exit(void) { free(slot); }

/* DL test tone, the same on all channels. Arguments: [frequency in MHz, default 10] [amplitude 0 to 1, default 0.25; 1 = full scale, 2^14]
   The frequency is rounded to a multiple of 2 kHz, so that the tone goes on smoothly from slot to slot. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rs_client.h"
static int16_t *slot;

/* Computes one slot of the tone. */
int source_init(int argc, char **argv, int channels, size_t samples)
{
    const double per_channel = (double)(samples / (size_t)channels), rate = per_channel / 0.5e-3;
    double mhz = argc > 1 ? atof(argv[1]) : 10, amp = argc > 2 ? atof(argv[2]) : 0.25;
    if (fabs(mhz) * 1e6 >= rate / 2 || amp < 0 || amp > 1) { fprintf(stderr, "tone: frequency below %.1f MHz and amplitude 0 to 1, please\n", rate / 2e6); return -1; }
    const double cycles = round(mhz * 1e6 * 0.5e-3);
    slot = malloc(samples * 4);
    if (!slot) return -1;
    for (size_t k = 0; k < samples / (size_t)channels; k++)
        for (int c = 0; c < channels; c++) {
            size_t i = rs_sample(channels, c, k);
            double ph = 2 * M_PI * fmod(cycles * (double)k / per_channel, 1.0);
            slot[2 * i] = (int16_t)lrint(amp * 16384 * cos(ph));
            slot[2 * i + 1] = (int16_t)lrint(amp * 16384 * sin(ph));
        }
    return 0;
}
/* Sends the same slot every time. */
int fill_slot(int16_t *iq, size_t samples, const rs_slot_info *info) { (void)info; memcpy(iq, slot, samples * 4); return 0; }
/* Frees the slot. */
void source_exit(void) { free(slot); }

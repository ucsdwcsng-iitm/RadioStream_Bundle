/* Your own use of the UL samples. Build: make SINK=my_sink consumer      Run: ./consumer [your arguments] */
#include "rs_client.h"

/* Called once at the start, with your arguments. */
int sink_init(int argc, char **argv, int channels, size_t samples)
{
    (void)argc; (void)argv; (void)channels; (void)samples;
    /* open your file, socket, device ... Return 0 if all is well. */
    return 0;
}

/* Called for every UL slot, in order. iq holds 2 * samples values (I, Q, I, Q ...) and is valid only until you return.
   Return 0 to go on, -1 to stop the program. Short delays are fine (about 8 ms are buffered); if you are too slow for longer,
   whole slots are missed and counted in info->skipped. DL is not affected. */
int on_slot(const int16_t *iq, size_t samples, const rs_slot_info *info)
{
    (void)iq; (void)samples; (void)info;                /* <- save, stream or process here */
    return 0;
}

/* Called once at the end: close what you opened. */
void sink_exit(void) { }

/* Your own DL source. Build: make SOURCE=my_source producer      Run: ./producer [your arguments] */
#include <string.h>
#include "rs_client.h"

/* Called once at the start, with your arguments. */
int source_init(int argc, char **argv, int channels, size_t samples)
{
    (void)argc; (void)argv; (void)channels; (void)samples;
    /* open your file, socket, device ... Return 0 if all is well. */
    return 0;
}

/* Called for every DL slot. Write 2 * samples values (I, Q, I, Q ...) to iq.
   Return 0 to send the slot, 1 to send nothing in it, -1 to stop the program.
   On average you must be faster than the DL slots follow each other (0.5 ms if every slot is DL); a single call may take up to about 1.5 ms.
   A slot that is ready too late is dropped, it is never sent in a later slot. */
int fill_slot(int16_t *iq, size_t samples, const rs_slot_info *info)
{
    (void)info;                                         /* info->frame and info->slot tell when this slot is on the air */
    memset(iq, 0, samples * 2 * sizeof(int16_t));       /* <- your samples here */
    return 0;
}

/* Called once at the end: close what you opened. */
void source_exit(void) { }

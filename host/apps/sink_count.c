/* UL: only count the slots (the consumer program prints the numbers). */
#include "rs_client.h"
int  sink_init(int argc, char **argv, int channels, size_t samples) { (void)argc; (void)argv; (void)channels; (void)samples; return 0; }
int  on_slot(const int16_t *iq, size_t samples, const rs_slot_info *info) { (void)iq; (void)samples; (void)info; return 0; }
void sink_exit(void) { }

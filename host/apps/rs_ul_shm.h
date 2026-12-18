/*
 * Shared memory for UL slots: bridge (dpdk_slot_transmission) -> consumer. Applications use apps/rs_client.h, not this file.
 * The consumer creates the object; the bridge fills slot[] in order and the consumer gives each one back after reading it.
 *   initialized  1 layout ready, 2 a bridge asks whether a consumer is there, 3 the consumer answers
 *   consume_seq  next slot the consumer reads; slot n is always in buffer n % ring_size
 */
#ifndef RS_UL_SHM_H
#define RS_UL_SHM_H
#include <stddef.h>
#include <stdint.h>

#ifndef RS_UL_SHM_NAME
#define RS_UL_SHM_NAME    "/rs_ul_shm"
#endif
#define UL_SLOTS          8             /* buffers: power of two, at most 64; 8 = 4 ms */
#define RS_UL_SHM_MAXSLOT 64
#define RS_UL_SHM_DATAOFF 8192u         /* samples start here */

/* One buffer: filled by the bridge, ready = 1 when complete. sfn_slot = frame << 16 | slot; lost = packets lost in it; dropped = slots dropped so far */
typedef struct { uint64_t len; uint32_t ready, pad0; uint64_t commit; uint32_t sfn_slot, lost, dropped, pad[7]; } rs_ul_slot_t;
typedef struct {
    uint32_t initialized;
    uint32_t ring_size, bytes_per_slot, data_off, pad0[12];
    uint64_t consume_seq;
    uint64_t pad1[7];
    rs_ul_slot_t slot[RS_UL_SHM_MAXSLOT];
} rs_ul_shm_t;
_Static_assert(sizeof(rs_ul_slot_t) == 64 && offsetof(rs_ul_shm_t, slot) == 128, "UL layout differs from the bridge");

#endif

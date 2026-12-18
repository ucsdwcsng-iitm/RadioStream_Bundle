/*
 * rs_client: how an application gets UL slots from the bridge and gives DL slots to it. Linux, C or C++, no DPDK needed.
 *
 * Most users do not call these functions: they write fill_slot() in my_source.c or on_slot() in my_sink.c (see README.md).
 * Call them directly to connect a program that has its own main loop. One producer and one consumer can run at a time.
 */
#ifndef RS_CLIENT_H
#define RS_CLIENT_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t frame;         /* 0 to 1023 */
    uint32_t slot;          /* 0 to 19 within the frame */
    uint64_t count;         /* slots given to the application so far, from 0 */
    uint32_t channels;
    uint32_t skipped;       /* scheduled slots of this direction that are missing just before this one: the application was too slow, or the computer was held up */
    uint32_t lost_packets;  /* UL only: packets lost on the way; their samples are zeros */
} rs_slot_info;

/*
 * A slot is an array of int16_t: I, Q, I, Q ... "samples" counts the I/Q pairs of all channels together, 61440 per channel at 100 MHz.
 * The channels take turns every two samples: 2 of channel 0, 2 of channel 1, ..., 2 of channel 0 ... (picture: frame.svg).
 * Sample k of channel c is at iq[2 * rs_sample(channels, c, k)] (I) and the value after it (Q).
 */
static inline size_t rs_sample(int channels, int c, size_t k) { return k / 2 * 2 * (size_t)channels + (size_t)c * 2 + k % 2; }

/* ---- DL: application -> FPGA ---- */
typedef struct rs_dl rs_dl;
rs_dl *rs_dl_open(int channels, int bw_factor);         /* bw_factor: 1 = 100 MHz. NULL: failed, reason printed */
size_t rs_dl_samples(const rs_dl *d);
/* Buffer for the next DL slot that can still be reached, up to 2.2 ms before it must be ready. NULL if there is none within timeout_ms (bridge not running).
   Calling it again without rs_dl_submit() leaves the last slot out. */
int16_t *rs_dl_get(rs_dl *d, rs_slot_info *info, int timeout_ms);
/* Hand the slot over. 1: in time. 0: too late, it is not sent. */
int rs_dl_submit(rs_dl *d);
uint64_t rs_dl_late(const rs_dl *d);
void rs_dl_close(rs_dl *d);

/* ---- UL: FPGA -> application ---- */
typedef struct rs_ul rs_ul;
rs_ul *rs_ul_open(int channels, int bw_factor);
size_t rs_ul_samples(const rs_ul *u);
/* Next UL slot, in order. NULL if none comes within timeout_ms. Valid until rs_ul_release(). */
const int16_t *rs_ul_get(rs_ul *u, rs_slot_info *info, int timeout_ms);
void rs_ul_release(rs_ul *u);
void rs_ul_close(rs_ul *u);

/* ---- what the ready-made programs "producer" and "consumer" call ---- */
int  source_init(int argc, char **argv, int channels, size_t samples);              /* 0 = ok */
int  fill_slot(int16_t *iq, size_t samples, const rs_slot_info *info);              /* 0 = send, 1 = nothing in this slot, -1 = stop the program */
void source_exit(void);

int  sink_init(int argc, char **argv, int channels, size_t samples);                /* 0 = ok */
int  on_slot(const int16_t *iq, size_t samples, const rs_slot_info *info);          /* 0 = go on, -1 = stop the program */
void sink_exit(void);

#ifdef __cplusplus
}
#endif
#endif

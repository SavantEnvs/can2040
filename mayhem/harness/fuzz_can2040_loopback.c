// libFuzzer harness: can2040's self-transmit path, closed into a loop through its public API.
//
// can2040_transmit() bit-stuffs a frame and the driver pushes it into the PIO "tx" fifo; on a
// real bus the same bits come straight back on rx, and the driver confirms its own transmit only
// when the received frame matches the queued one (CRC-gated - random rx bits never get there).
// This harness takes the words the driver pushed into the tx fifo (mayhem/harness/can2040_sim.c)
// and plays them back on the rx line, with fuzz-chosen corruption standing in for other nodes on
// the bus (a dominant bit wins), plus the ack slot and EOF.
//
// Input: ops
//   0x00-0x3f  16 bytes : can2040_transmit(struct can2040_msg), TXPENDING irq, capture the frame
//   0x40-0x7f  pos      : put the captured frame on the line: 11 idle bits, the frame with bit
//                         'pos' forced dominant (pos >= frame length: untouched), the ack bit
//                         (dominant iff op&1), ack delimiter, EOF, then (op>>1)&7 extra idle words;
//                         op&0x10 truncates the frame at 'pos' instead
//   0x80-0xbf  b0       : one raw rx word ((op<<8|b0) & 0x3ff) - foreign traffic
//   0xc0-0xff           : irq ACKDONE/MATCHED/MAYTX/TXPENDING (op&3)
// Oracle: a CAN2040_NOTIFY_TX callback must report the oldest queued message, as
// can2040_transmit() stored it, and never more confirmations than transmits.
// State: the can2040 struct and the simulated registers are reset at the start of every input.
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "can2040_sim.h"

#define QLEN 64
static struct can2040_msg sent[QLEN];
static uint32_t sent_head, sent_tail;

static void normalize(struct can2040_msg *m)
{
    // can2040_transmit() stores id/dlc/data this way (can2040.h API contract for the TX notify)
    if (m->id & CAN2040_ID_EFF)
        m->id &= ~0x20000000;
    else
        m->id &= CAN2040_ID_RTR | 0x7ff;
    m->dlc &= 0x0f;
    uint32_t len = m->dlc > 8 ? 8 : m->dlc;
    if (m->id & CAN2040_ID_RTR)
        len = 0;
    uint8_t data[8] = {0};
    memcpy(data, m->data, len);
    memcpy(m->data, data, 8);
}

static void cb(struct can2040 *cd, uint32_t notify, struct can2040_msg *msg)
{
    (void)cd;
    if (!(notify & CAN2040_NOTIFY_TX))
        return;
    if (sent_head == sent_tail)
        abort(); // transmit confirmed that was never queued
    struct can2040_msg *e = &sent[sent_head++ % QLEN];
    if (e->id != msg->id || e->dlc != msg->dlc
        || e->data32[0] != msg->data32[0] || e->data32[1] != msg->data32[1])
        abort(); // confirmed a different message than the one at the head of the queue
}


static uint32_t frame_bit(const uint32_t *f, uint32_t b)
{
    return (f[b / 32] >> (31 - b % 32)) & 1;
}

// Length in line bits of the stuffed frame (SOF..CRC delimiter) in the tx fifo words; the rest of
// the last word is recessive padding, during which the ack slot already follows on the bus.
// Standard frame: SOF ID11 RTR IDE r0 DLC4 (19 bits); extended: 39 bits ending RTR r1 r0 DLC4.
static uint32_t frame_bitlen(const uint32_t *f, uint32_t nwords)
{
    uint32_t nbits = nwords * 32, b, run = 0, prev = 2, got = 0, need = 19, last = 0, hdr = 0;
    for (b = 0; b < nbits; b++) {
        uint32_t bit = frame_bit(f, b);
        if (run == 5) { // stuff bit after five equal bits
            run = 1;
            prev = bit;
            continue;
        }
        if (got == need)
            return b + 1; // b is the CRC delimiter
        run = bit == prev ? run + 1 : 1;
        prev = bit;
        got++;
        last = (last << 1 | bit) & 0x7f;
        if (got == 19 && (last & (1 << 5)))
            need = 39; // IDE set: extended header
        else if (got == need && !hdr) {
            hdr = 1;
            uint32_t dlc = last & 0xf, len = (last & 0x40) ? 0 : (dlc > 8 ? 8 : dlc);
            need = got + len * 8 + 15;
        }
    }
    return nbits;
}

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static struct can2040 cd;
    static uint32_t frame[SIM_TXQ_DEPTH];
    int frame_words = 0;
    sim_reset();
    sent_head = sent_tail = 0;
    can2040_setup(&cd, 0);
    can2040_callback_config(&cd, cb);
    can2040_start(&cd, 125000000, 500000, 4, 5);
    size_t i = 0;
    while (i < n) {
        uint8_t op = d[i++];
        if (op < 0x40) {
            struct can2040_msg m;
            if (n - i < sizeof(m))
                break;
            memcpy(&m, d + i, sizeof(m));
            i += sizeof(m);
            if (can2040_check_transmit(&cd) && can2040_transmit(&cd, &m) == 0) {
                normalize(&m);
                sent[sent_tail++ % QLEN] = m;
            }
            sim_irq(&cd, SIM_TXPENDING);
            int w = sim_tx_frame_words(&cd, frame, SIM_TXQ_DEPTH);
            if (w)
                frame_words = w;
        } else if (op < 0x80) {
            if (i >= n)
                break;
            uint32_t pos = d[i++], b, nbits = frame_bitlen(frame, frame_words);
            int k;
            sim_line_bits(&cd, 0x7ff, 11);
            for (b = 0; b < nbits; b++) {
                if ((op & 0x10) && b == pos)
                    break;
                uint32_t bit = frame_bit(frame, b);
                if (b == pos)
                    bit = 0;
                sim_line_bits(&cd, bit, 1);
            }
            sim_line_bits(&cd, (op & 1) ? 0 : 1, 1); // ack slot
            sim_line_bits(&cd, 0x7ff, 11);           // ack delimiter + 7 EOF + 3 IFS
            sim_line_flush(&cd);
            for (k = 0; k < ((op >> 1) & 7); k++)
                sim_rx_word(&cd, 0x3ff);
        } else if (op < 0xc0) {
            if (i >= n)
                break;
            sim_rx_word(&cd, (uint32_t)op << 8 | d[i++]);
        } else {
            static const uint32_t sig[4] = {SIM_ACKDONE, SIM_MATCHED, SIM_MAYTX, SIM_TXPENDING};
            sim_irq(&cd, sig[op & 3]);
            int w = sim_tx_frame_words(&cd, frame, SIM_TXQ_DEPTH);
            if (w)
                frame_words = w;
        }
    }
    can2040_stop(&cd);
    return 0;
}

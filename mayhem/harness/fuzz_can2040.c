// libFuzzer harness: the CAN bus receive path of can2040 through its public API.
//
// Untrusted input here is the CAN bus line. On hardware the PIO "rx" state machine samples it and
// raises an irq with 10 raw (still bit-stuffed) bits per rx fifo word; can2040_pio_irq_handler()
// unstuffs them and runs the frame parser (header, data, CRC, ack, EOF), and the other PIO irqs
// (ackdone / matched / maytx / txpending) drive the ack-injection and transmit scheduling. The
// fuzzer plays that hardware (mayhem/harness/can2040_sim.c) and interleaves can2040_transmit().
//
// Built twice from this file: for RP2040 and, with -DPICO_RP2350, for RP2350 (different
// unstuffing/stuffing code, pio2 and gpiobase).
//
// Input: 3 config bytes (pio number, rx gpio, tx gpio - tx may be -1 = monitor mode), then ops:
//   0x00-0xbf  b0 b1    : one rx fifo word, bits = (b0<<8|b1) & 0x3ff
//   0xc0-0xcf  16 bytes : can2040_transmit(struct can2040_msg) then a TXPENDING irq
//   0xd0-0xef  s0 s1    : irq ACKDONE/MATCHED/MAYTX/TXPENDING (op&3) with tx sm addr / fifo level /
//                         intr / rx-stall status taken from s0 s1
//   0xf0-0xf7           : (op&7)+1 idle words (all recessive bits)
//   0xf8-0xff           : can2040_get_statistics()
// State: the can2040 struct and the simulated registers are reset (can2040_setup memsets the
// struct, sim_reset() the registers) at the start of every input.
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "can2040_sim.h"

#ifdef PICO_RP2350
#define NUM_PIO 3
#define NUM_GPIO 48
#else
#define NUM_PIO 2
#define NUM_GPIO 30
#endif

static uint32_t cb_sink;
static void cb(struct can2040 *cd, uint32_t notify, struct can2040_msg *msg)
{
    (void)cd;
    cb_sink += notify + msg->id + msg->dlc + msg->data32[0] + msg->data32[1];
}

int LLVMFuzzerTestOneInput(const uint8_t *d, size_t n)
{
    static struct can2040 cd;
    if (n < 3)
        return -1;
    sim_reset();
    // gpio numbers are configuration from the application (can2040_start contract: valid pins
    // of the chip); map them into range rather than letting them index past the gpio banks.
    can2040_setup(&cd, d[0] % NUM_PIO);
    can2040_callback_config(&cd, cb);
    can2040_start(&cd, 125000000, 500000, d[1] % NUM_GPIO, (int32_t)(d[2] % (NUM_GPIO + 1)) - 1);
    pio_hw_t *p = sim_hw(&cd);
    size_t i = 3;
    while (i < n) {
        uint8_t op = d[i++];
        if (op < 0xc0) {
            if (i >= n)
                break;
            sim_rx_word(&cd, (uint32_t)op << 8 | d[i++]);
        } else if (op < 0xd0) {
            struct can2040_msg m;
            if (n - i < sizeof(m))
                break;
            memcpy(&m, d + i, sizeof(m));
            i += sizeof(m);
            if (can2040_check_transmit(&cd))
                can2040_transmit(&cd, &m);
            sim_irq(&cd, SIM_TXPENDING);
        } else if (op < 0xf0) {
            static const uint32_t sig[4] = {SIM_ACKDONE, SIM_MATCHED, SIM_MAYTX, SIM_TXPENDING};
            if (n - i < 2)
                break;
            p->sm[3].addr = d[i] & 31;
            p->flevel = (d[i] & 0x80) ? 0x0f000000 : 0;
            p->intr = ((uint32_t)d[i + 1] << 1) & 0x102;
            if (d[i + 1] & 0x80)
                sim_set_rx_stall(&cd);
            i += 2;
            sim_irq(&cd, sig[op & 3]);
        } else if (op < 0xf8) {
            int k;
            for (k = 0; k <= (op & 7); k++)
                sim_rx_word(&cd, 0x3ff);
        } else {
            struct can2040_stats st;
            can2040_get_statistics(&cd, &st);
        }
    }
    can2040_stop(&cd);
    return 0;
}

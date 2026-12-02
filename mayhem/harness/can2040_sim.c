// See can2040_sim.h.
#include <string.h>
#include "can2040_sim.h"
#include "hardware/structs/resets.h"
#include "hardware/structs/iobank0.h"
#include "hardware/structs/padsbank0.h"

pio_hw_t sim_pio[3];
resets_hw_t sim_resets;
iobank0_hw_t sim_iobank0;
padsbank0_hw_t sim_padsbank0;

static uint32_t pending_ints, ints_reads, txf_writes, line_acc, line_count;
static uint32_t last_tx_words[SIM_TXQ_DEPTH];
static int last_tx_count;

uint32_t sim_read_ints0(void)
{
    // The first read in an irq reports the event; later reads see it handled.
    return ints_reads++ ? 0 : pending_ints;
}

uint32_t sim_txf_next(void)
{
    return txf_writes++ % SIM_TXQ_DEPTH;
}

uint32_t sim_fdebug_access(void)
{
    int i;
    for (i = 0; i < 3; i++)
        if (sim_pio[i].sim_fdebug[0] == 0xffffffff) // driver wrote 1s: all flags cleared
            sim_pio[i].sim_fdebug[0] = 0;
    return 0;
}

void sim_set_rx_stall(struct can2040 *cd)
{
    sim_hw(cd)->sim_fdebug[0] |= 1u << 1; // FDEBUG_RXSTALL of the "rx" state machine
}

void sim_reset(void)
{
    memset(sim_pio, 0, sizeof(sim_pio));
    memset(&sim_resets, 0, sizeof(sim_resets));
    memset(&sim_iobank0, 0, sizeof(sim_iobank0));
    memset(&sim_padsbank0, 0, sizeof(sim_padsbank0));
    pending_ints = ints_reads = txf_writes = line_acc = line_count = 0;
    last_tx_count = 0;
}

pio_hw_t *sim_hw(struct can2040 *cd)
{
    return (pio_hw_t *)cd->pio_hw;
}

void sim_irq(struct can2040 *cd, uint32_t ints)
{
    pio_hw_t *p = sim_hw(cd);
    memset(p->sim_txq, 0, sizeof(p->sim_txq));
    txf_writes = 0;
    pending_ints = ints;
    ints_reads = 0;
    can2040_pio_irq_handler(cd);
    // A frame transmit leaves "out x, 1" at tx_got_recessive (instr 25); an ack injection
    // leaves "irq wait 3" there. Stuffed frame words are never 0 (at most 5 equal bits in a row).
    last_tx_count = 0;
    if (p->instr_mem[25] == 0x6021) {
        uint32_t i, n = txf_writes > SIM_TXQ_DEPTH ? SIM_TXQ_DEPTH : txf_writes;
        for (i = 0; i < n; i++)
            if (p->sim_txq[i][3])
                last_tx_words[last_tx_count++] = p->sim_txq[i][3];
    }
}

void sim_rx_word(struct can2040 *cd, uint32_t word)
{
    pio_hw_t *p = sim_hw(cd);
    p->rxf[1] = word & 0x3ff;
    p->intr |= SIM_RX_DATA;
    sim_irq(cd, SIM_RX_DATA);
    p->intr &= ~SIM_RX_DATA;
}

void sim_line_bits(struct can2040 *cd, uint32_t bits, int count)
{
    while (count-- > 0) {
        line_acc = (line_acc << 1) | ((bits >> count) & 1);
        if (++line_count == 10) {
            sim_rx_word(cd, line_acc);
            line_acc = line_count = 0;
        }
    }
}

void sim_line_flush(struct can2040 *cd)
{
    while (line_count)
        sim_line_bits(cd, 1, 1);
}

int sim_tx_frame_words(struct can2040 *cd, uint32_t *out, int max)
{
    (void)cd;
    int n = last_tx_count < max ? last_tx_count : max;
    memcpy(out, last_tx_words, n * sizeof(*out));
    return n;
}

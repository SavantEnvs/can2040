// Host simulation of the RP2040/RP2350 PIO block that src/can2040.c drives. The fuzzers and the
// selftest talk to can2040 only through its public API (can2040.h); this file plays the hardware:
// it delivers bus samples through the rx fifo + irq handler, and records what the driver pushes
// into the tx state machine's fifo.
#ifndef CAN2040_SIM_H
#define CAN2040_SIM_H
#include <stdint.h>
#include "can2040.h"
#include "hardware/structs/pio.h"

// PIO irq bits as can2040.c defines them (SI_*)
#define SIM_RX_DATA   0x002
#define SIM_MAYTX     0x100
#define SIM_TXPENDING 0x200
#define SIM_MATCHED   0x400
#define SIM_ACKDONE   0x800

void sim_reset(void);
pio_hw_t *sim_hw(struct can2040 *cd);
// Flag an rx fifo overflow (FDEBUG_RXSTALL), as when the CPU fell behind the bus.
void sim_set_rx_stall(struct can2040 *cd);
// Raise 'ints' on the PIO irq line and run can2040_pio_irq_handler() once.
void sim_irq(struct can2040 *cd, uint32_t ints);
// Deliver one 10-bit rx fifo word (oldest bit = MSB), as the PIO "rx" state machine does.
void sim_rx_word(struct can2040 *cd, uint32_t word);
// Queue line bits (MSB of 'bits' first); every 10 bits become one rx word.
void sim_line_bits(struct can2040 *cd, uint32_t bits, int count);
// Pad the pending partial word with recessive bits and deliver it.
void sim_line_flush(struct can2040 *cd);
// Words the last sim_irq() pushed into the "tx" state machine fifo for a frame transmit
// (not an ack injection). Returns the number of words copied to 'out'.
int sim_tx_frame_words(struct can2040 *cd, uint32_t *out, int max);
#endif

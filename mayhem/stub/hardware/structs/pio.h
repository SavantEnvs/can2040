// Host stand-in for the Pico SDK "hardware/structs/pio.h", so src/can2040.c builds unmodified
// against a simulated PIO register block (mayhem/harness/can2040_sim.c). Only the register
// layout can2040.c touches is modeled; constants match the RP2040/RP2350 datasheet bit values
// where the driver's logic depends on them (IRQ bits, FLEVEL_TX3, FDEBUG_RXSTALL).
#ifndef STUB_PIO_H
#define STUB_PIO_H
#include <stdint.h>
#define SIM_TXQ_DEPTH 64
typedef struct { uint32_t clkdiv, execctrl, shiftctrl, addr, instr, pinctrl; } pio_sm_hw_t;
typedef struct {
    uint32_t ctrl, fstat, sim_fdebug[1], flevel;
    // txf[] is write-only for the driver: every write lands in a fresh row so the
    // simulator can recover the word stream pushed into each state machine's tx fifo.
    uint32_t sim_txq[SIM_TXQ_DEPTH][4];
    uint32_t rxf[4], irq, irq_force;
    uint32_t input_sync_bypass, dbg_padout, dbg_padoe, dbg_cfginfo;
    uint32_t instr_mem[32];
    pio_sm_hw_t sm[4];
    uint32_t gpiobase, intr, inte0, intf0, sim_zero;
} pio_hw_t;
extern pio_hw_t sim_pio[3];
uint32_t sim_read_ints0(void);
uint32_t sim_txf_next(void);
uint32_t sim_fdebug_access(void);
// ints0 has read side effects in the simulator (pending irq is reported once)
#define ints0 sim_zero + sim_read_ints0()
#define txf sim_txq[sim_txf_next()]
// fdebug is write-1-to-clear: the simulator applies the driver's clear before the next access
#define fdebug sim_fdebug[sim_fdebug_access()]
#define pio0_hw (&sim_pio[0])
#define pio1_hw (&sim_pio[1])
#define pio2_hw (&sim_pio[2])
#define PIO_CTRL_SM_ENABLE_LSB 0
#define PIO_CTRL_SM_RESTART_LSB 4
#define PIO_CTRL_SM_RESTART_BITS 0xf0
#define PIO_CTRL_CLKDIV_RESTART_BITS 0xf00
#define PIO_FDEBUG_RXSTALL_LSB 0
#define PIO_FLEVEL_TX3_BITS 0x0f000000
#define PIO_IRQ0_INTE_SM0_BITS 0x100
#define PIO_IRQ0_INTE_SM1_BITS 0x200
#define PIO_IRQ0_INTE_SM2_BITS 0x400
#define PIO_IRQ0_INTE_SM3_BITS 0x800
#define PIO_IRQ0_INTE_SM1_RXNEMPTY_BITS 0x2
#define PIO_SM0_CLKDIV_FRAC_LSB 8
#define PIO_SM0_EXECCTRL_JMP_PIN_LSB 24
#define PIO_SM0_EXECCTRL_WRAP_BOTTOM_LSB 7
#define PIO_SM0_EXECCTRL_WRAP_TOP_LSB 12
#define PIO_SM0_PINCTRL_IN_BASE_LSB 15
#define PIO_SM0_PINCTRL_OUT_BASE_LSB 0
#define PIO_SM0_PINCTRL_OUT_COUNT_LSB 20
#define PIO_SM0_PINCTRL_SET_BASE_LSB 5
#define PIO_SM0_PINCTRL_SET_COUNT_LSB 26
#define PIO_SM0_SHIFTCTRL_AUTOPULL_BITS 0x20000
#define PIO_SM0_SHIFTCTRL_AUTOPUSH_BITS 0x10000
#define PIO_SM0_SHIFTCTRL_FJOIN_RX_BITS 0x80000000u
#define PIO_SM0_SHIFTCTRL_FJOIN_TX_BITS 0x40000000
#define PIO_SM0_SHIFTCTRL_PUSH_THRESH_LSB 20
#endif

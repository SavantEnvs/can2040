// Host stand-in for the Pico SDK header (simulated registers, see mayhem/harness/can2040_sim.c).
#include <stdint.h>
typedef struct { struct { uint32_t status, ctrl; } io[48]; } iobank0_hw_t;
extern iobank0_hw_t sim_iobank0;
#define iobank0_hw (&sim_iobank0)
#define IO_BANK0_GPIO0_CTRL_FUNCSEL_LSB 0

// Host stand-in for the Pico SDK header (simulated registers, see mayhem/harness/can2040_sim.c).
#include <stdint.h>
typedef struct { uint32_t voltage_select, io[48]; } padsbank0_hw_t;
extern padsbank0_hw_t sim_padsbank0;
#define padsbank0_hw (&sim_padsbank0)
#define PADS_BANK0_GPIO0_DRIVE_MSB 5
#define PADS_BANK0_GPIO0_DRIVE_VALUE_4MA 1
#define PADS_BANK0_GPIO0_IE_BITS 0x40
#define PADS_BANK0_GPIO0_PDE_BITS 0x4
#define PADS_BANK0_GPIO0_PUE_BITS 0x8

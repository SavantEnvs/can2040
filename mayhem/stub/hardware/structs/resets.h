// Host stand-in for the Pico SDK header (simulated registers, see mayhem/harness/can2040_sim.c).
#include <stdint.h>
typedef struct { uint32_t reset, wdsel, reset_done; } resets_hw_t;
extern resets_hw_t sim_resets;
#define resets_hw (&sim_resets)
#define RESETS_RESET_PIO0_BITS 0x400
#define RESETS_RESET_PIO1_BITS 0x800
#define RESETS_RESET_PIO2_BITS 0x1000
static inline void hw_clear_bits(uint32_t *a, uint32_t m) { *a &= ~m; }

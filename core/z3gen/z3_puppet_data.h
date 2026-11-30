/* The co-op puppet's ROM patch (tools/coop/puppet.asm), installed by z3_rom_coop_hooks. */
#ifndef Z3_PUPPET_DATA_H
#define Z3_PUPPET_DATA_H
#include <stdint.h>
typedef struct { uint32_t at; uint32_t len; const uint8_t *bytes; } Z3PuppetRun;
extern const Z3PuppetRun z3_puppet_runs[];
extern const unsigned z3_puppet_run_count;
extern const uint32_t z3_puppet_frame;   /* ROM offset of PuppetFrame, which starts with the JSL it chains */
#endif

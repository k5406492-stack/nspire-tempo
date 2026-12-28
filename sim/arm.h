#ifndef TEMPO_ARM_H
#define TEMPO_ARM_H
#include <stdint.h>
#define ARM_CODE_MAX 2048u
extern uint32_t arm_code[ARM_CODE_MAX / 4];   /* the code under test: load build/switch_arm.bin */
extern uint32_t arm_bytes;
extern unsigned char arm_ran[ARM_CODE_MAX / 4];
#endif

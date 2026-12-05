#ifndef BOOST_PATTERN_H
#define BOOST_PATTERN_H
#include <stdint.h>
#include "bench_config.h"
enum { BOOST_PRECHARGE=1,BOOST_INPUT_RAMP=2,BOOST_OUTPUT_RAMP=3,BOOST_HOLD=4 };
typedef struct {uint32_t stage,ticks,input_permille,output_permille,arm_wait;} BoostPattern;
void Boost_Reset(volatile BoostPattern *s);
void Boost_Tick(volatile BoostPattern *s);
uint32_t Boost_InputCompare(const volatile BoostPattern *s);
uint32_t Boost_OutputCompare(const volatile BoostPattern *s);
uint32_t Boost_CanPublish(uint32_t phase_at_entry,uint32_t elapsed_cpu_cycles);
#endif

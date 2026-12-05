#ifndef BUCK_BENCH_CONFIG_H
#define BUCK_BENCH_CONFIG_H
#define BENCH_FW_ID "SYNC-CLOSEDBUCK48V36-20261205-v14-FINEPI"
#define OL_CLOCK_HZ 170000000U
#define BUCK_TICKS_PER_CPU_CYCLE 16U
#define BUCK_TIMER_HZ (OL_CLOCK_HZ*BUCK_TICKS_PER_CPU_CYCLE)
/* Keep whole CPU cycles and the timers on an exact 3:1 period ratio. */
#define BUCK_PERIOD 18128U
#define BUCK_INPUTS_PER_REFRESH 3U
#define BUCK_REFRESH_PERIOD (BUCK_PERIOD*BUCK_INPUTS_PER_REFRESH)
#define BUCK_PWM_HZ (BUCK_TIMER_HZ/BUCK_PERIOD)
#define BUCK_REFRESH_HZ (BUCK_TIMER_HZ/BUCK_REFRESH_PERIOD)
#define BUCK_DEADTIME_COUNTS 164U /* dead-time generator clock MUL8 */
#define BUCK_DEAD_PWM_COUNTS (BUCK_DEADTIME_COUNTS*2U)
/* Keep the four input-current apertures at the v3 positions relative to
   the following PWM boundary. The injected rank sequence is unchanged. */
#define BUCK_INPUT_ADC_COMPARE (BUCK_PERIOD-10200U)
#define BUCK_REFRESH_OFF_COMPARE (BUCK_REFRESH_PERIOD-352U)
#define BUCK_REFRESH_ON_TICKS 1500U
#define BUCK_REFRESH_COMPARE (BUCK_REFRESH_OFF_COMPARE-BUCK_REFRESH_ON_TICKS-BUCK_DEAD_PWM_COUNTS)
#define BUCK_REFRESH_MAX_PERMILLE 790U
#define BUCK_SHAPED_REFRESH_PERMILLE 770U
#define BUCK_MAX_PERMILLE 840U
#define BUCK_MAX_COMPARE (BUCK_PERIOD*BUCK_MAX_PERMILLE/1000U+BUCK_DEAD_PWM_COUNTS)
#define BUCK_REFRESH_MAX_COMPARE (BUCK_PERIOD*BUCK_REFRESH_MAX_PERMILLE/1000U+BUCK_DEAD_PWM_COUNTS)
#define BUCK_SHAPED_REFRESH_COMPARE (BUCK_PERIOD*BUCK_SHAPED_REFRESH_PERMILLE/1000U+BUCK_DEAD_PWM_COUNTS)
#define BUCK_SHAPE_ARM_MA 3450U
#define BUCK_SHAPE_DROP_MA 3350U
#define BUCK_SHAPE_ARM_MV 35400U
#define BUCK_SHAPE_DROP_MV 35000U
/* Optional steady heavy-load redistribution; zero change to the bootstrap
 * width/cadence or absolute duty. One permille per 1 ms control tick. */
#define BUCK_REDIST_ARM_MV 35850U
#define BUCK_REDIST_HOLD_MS 100U
#define BUCK_REDIST_MAX_PERMILLE 40U
#define BUCK_ALIGNMENT_MARGIN 512U
#define BUCK_REFRESH_GUARD_COUNTS 160U
#define BUCK_PRECHARGE_CYCLES (BUCK_PWM_HZ/100U)
#define BUCK_STEP_CYCLES (BUCK_PWM_HZ/100U)
#define BUCK_START_PERMILLE 20U
#define BUCK_RAMP_END_PERMILLE 670U
#define BUCK_HANDOFF_MV 35400U
#define BUCK_LIGHT_ENTER_MA 120U
#define BUCK_LIGHT_EXIT_MA 200U
#define BUCK_LIGHT_EXIT_MV 34500U
#define BUCK_LIGHT_PULSE_PERMILLE 240U
#define BUCK_SKIP_HIGH_MV 36060U
#define BUCK_SKIP_LOW_MV 35940U
#define BUCK_SYNC_VOUT_MIN_MV 33000U
#define BUCK_SYNC_VOUT_MAX_MV 36500U
/* Qualification starts near the regulated voltage, not at the lower
 * sustain threshold; leave headroom for the refresh handoff transient. */
#define BUCK_SYNC_REFRESH_REQUEST_MV 35400U
#define BUCK_SYNC_IOUT_MA 2600U
#define BUCK_SYNC_DROP_MA 2400U
#define BUCK_SYNC_DROP_VOUT_MV 31500U
#define BUCK_SYNC_DUTY_TRIM 15U
/* Q4 pulls SW2 to ground for 551 ns per 19.994 us frame. At 48 -> 36 V
 * this adds about (36/48)*(551ns/19.994us)=20.7 permille of volt-seconds. */
#define BUCK_REFRESH_DUTY_TRIM 21U
#define BUCK_SYNC_SAMPLES 600U
/* ADC callbacks occur once per refresh frame. Two extra samples cover the
 * relative phase of the first ADC and Q4 edges, guaranteeing >=500 pulses. */
#define BUCK_SYNC_BOOTSTRAP_FRAMES 502U
#define BENCH_TARGET_MV 36000U
#define BENCH_VIN_MIN_MV 47500U
#define BENCH_VIN_MAX_MV 48500U
#define BENCH_OVP_MV 39000U
#define BENCH_OCP_MA 8000U
#define BENCH_NTC_MIN 100U
#define BENCH_NTC_MAX 3000U
#define BENCH_ADC_TIMEOUT (OL_CLOCK_HZ/10000U)
#define BENCH_MAIN_TIMEOUT (OL_CLOCK_HZ/50U)
#define BENCH_PWM_BUDGET_CYCLES 500U
#define BENCH_PWM_PERIOD_CYCLES (BUCK_PERIOD/BUCK_TICKS_PER_CPU_CYCLE)
#define BENCH_PUBLISH_MARGIN 2048U

/* Even with the allowed phase error, close Q1 before the Q4 refresh in the last cycle. */
#if (BUCK_REFRESH_COMPARE + BUCK_DEAD_PWM_COUNTS - (BUCK_INPUTS_PER_REFRESH-1U)*BUCK_PERIOD) < (BUCK_REFRESH_MAX_COMPARE + BUCK_ALIGNMENT_MARGIN + BUCK_REFRESH_GUARD_COUNTS)
#error No input-off window for output bootstrap refresh
#endif
#if (BUCK_REFRESH_PERIOD - BUCK_REFRESH_OFF_COMPARE + BUCK_DEAD_PWM_COUNTS) < (BUCK_ALIGNMENT_MARGIN + BUCK_REFRESH_GUARD_COUNTS)
#error Output bootstrap refresh can cross the next input rising edge
#endif
#if BUCK_SHAPED_REFRESH_COMPARE > BUCK_REFRESH_MAX_COMPARE
#error Shaping cannot enlarge the refresh pulse ceiling
#endif
#endif


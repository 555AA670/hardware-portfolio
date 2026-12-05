#ifndef BUCK_DISPLAY_FILTER_H
#define BUCK_DISPLAY_FILTER_H

#include <stdint.h>

/* Three-sample median followed by a 1/8 IIR. Feed each channel independently. */
typedef struct {
 uint16_t a,b;
 int32_t q8;
 uint32_t initialized;
} DisplayFilter;

static inline uint16_t FilterDisplay(DisplayFilter *f,uint16_t sample)
{
 uint16_t median;
 if(!f->initialized){
  f->a=f->b=sample;
  f->q8=(int32_t)sample*256;
  f->initialized=1U;
  return sample;
 }
 median=sample>f->a?(f->a>f->b?f->a:(sample>f->b?f->b:sample)):
   (sample>f->b?sample:(f->a>f->b?f->b:f->a));
 f->b=f->a;f->a=sample;
 f->q8+=((int32_t)median*256-f->q8)/8;
 return(uint16_t)((f->q8+128)/256);
}

#endif

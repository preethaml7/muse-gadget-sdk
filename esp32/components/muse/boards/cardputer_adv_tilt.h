#pragma once

#include <stdbool.h>

/* Latest smoothed BMI270 offsets in screen pixels, relative to the boot pose.
 * Returns false before the first sample or after a polling gap. */
bool cardputer_adv_tilt(int *x, int *y);

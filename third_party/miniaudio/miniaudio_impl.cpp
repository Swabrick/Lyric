// miniaudio.h is a "single-header library": the file you downloaded is
// both the declarations AND the implementation, but the implementation
// only gets compiled in wherever MA_IMPLEMENTATION is defined before the
// #include. This file exists to be that ONE place - every other file in
// the project just does a plain #include "miniaudio.h" to get the
// declarations without re-compiling the whole implementation again.

#define MA_IMPLEMENTATION
#include "miniaudio.h"

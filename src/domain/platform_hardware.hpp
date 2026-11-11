#pragma once

#if __has_include(<cm0/hardware.h>)
#include <cm0/hardware.h>
#define LILYGO_SETTINGS_HAS_HARDWARE 1
#else
#define LILYGO_SETTINGS_HAS_HARDWARE 0
#endif

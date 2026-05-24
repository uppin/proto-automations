#pragma once

// Define PA_DEBUG to enable debug output via printf.
// Define PA_DEBUG_PRINT(fmt, ...) before including this header
// to route output to a custom sink (e.g. Serial.printf on Arduino).

#ifndef PA_DEBUG_PRINT
  #ifdef PA_DEBUG
    #include <cstdio>
    #define PA_DEBUG_PRINT(fmt, ...) std::printf("[PA] " fmt "\n", ##__VA_ARGS__)
  #else
    #define PA_DEBUG_PRINT(...) ((void)0)
  #endif
#endif

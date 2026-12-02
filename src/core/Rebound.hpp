#pragma once

// Single entry point to include the REBOUND C API from C++.
// REBOUND headers use the C99 `restrict` keyword, which is not valid C++.

#ifndef restrict
#    define REBOUND_GUI_DEFINED_RESTRICT
#    if defined(_MSC_VER)
#        define restrict __restrict
#    else
#        define restrict __restrict__
#    endif
#endif

extern "C"
{
#include <rebound.h>

    // Declared in REBOUND's internal header but exported. Pops the oldest stored
    // message (first char is the type: 'i', 'w' or 'e'). Returns 0 if none.
    int reb_pop_message(char** messages, char* const buf);

    // Version string defined in rebound.c, e.g. "5.2.3".
    extern char const* reb_version_str;
}

#ifdef REBOUND_GUI_DEFINED_RESTRICT
#    undef restrict
#    undef REBOUND_GUI_DEFINED_RESTRICT
#endif

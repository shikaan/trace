#pragma once
#define _GNU_SOURCE

#include <stdio.h>

#if defined(DEBUG) || !defined(NDEBUG)
// Maximum number of stack frames to render
#define MAX_FRAMES 64

// Size of the trace buffer in bytes
#define TRACE_LEN 8192

// Prints the stack trace to stderr at the current point
#define stacktrace() stacktraceat(stderr, __FILE__, __LINE__)

void stacktraceat(FILE *out, const char *file, int linenr);
#else
#define stacktrace() ((void)0)
#define stacktraceat(Out, File, Line) ((void)0)
#endif

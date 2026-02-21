#include "trace.h"

#include <dlfcn.h>
#include <execinfo.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BASE_ADDRESS_ARM64MAC 0x100000000
#define BASE_ADDRESS_AARCH64LINUX 0x0

#define UNKNOWN "??"

// Backtrace frames buffer
static void *frames[MAX_FRAMES];

// Formatted stack trace buffer
static char trace[TRACE_LEN];

// Command buffer to shell out to atos/addr2line
static char cmd[512];
static const size_t cmdlen = sizeof(cmd);

// Line buffer to read the command output
static char line[256];
static const size_t linelen = sizeof(line);

// Resolve file name and address info for the given backtrace frame
static inline int getframeinfo(const void *btframe, uintptr_t baseaddr,
                               char *fname, size_t fnamelen, uintptr_t *binaddr,
                               uintptr_t *framertaddr) {
  Dl_info info;
  if (!dladdr(btframe, &info))
    return 0;

  // The runtime base address of the shared object
  uintptr_t filertaddr = (uintptr_t)info.dli_fbase;

  // Convert the runtime address to the corresponding address in the binary
  *framertaddr = (uintptr_t)btframe;
  uintptr_t frameoffset = *framertaddr - filertaddr;
  *binaddr = baseaddr + frameoffset;
  snprintf(fname, fnamelen, "%s", info.dli_fname);
  return 1;
}

#if defined(__APPLE__) && defined(__MACH__)
// Format stack trace using backtrace_symbols (no debug info)
static void fallbackfmt(int nframes) {
  ssize_t offset = 0;
  char **syms = backtrace_symbols(frames, nframes);
  if (syms) {
    for (int i = 1; i < nframes - 1; i++) {
      char framertaddr[32] = UNKNOWN, fn[128] = UNKNOWN;
      sscanf(syms[i], "%*d %*s %31s %127s", framertaddr, fn);
      offset += snprintf(trace + offset, (size_t)(TRACE_LEN - offset),
                         "  at %s %s\n", framertaddr, fn);

      if (offset >= TRACE_LEN)
        break;
    }
  }
  free(syms);
}

// Format stack trace using atos.
// Falls back to fallbackfmt when atos is unavailable or fails
static void atosfmt(int nframes) {
  ssize_t offset = 0;
  for (int i = 1; i < nframes - 1; i++) {
    char fname[128] = UNKNOWN;
    uintptr_t binaddr = 0, framertaddr = 0;
    getframeinfo(frames[i], BASE_ADDRESS_ARM64MAC, fname, sizeof(fname),
                 &binaddr, &framertaddr);

    snprintf(cmd, cmdlen, "atos -o '%s' 0x%lx", fname, binaddr);
    FILE *pipe = popen(cmd, "r");

    // If we cannot get a pipe, just go in fallback mode
    if (!pipe) {
      fallbackfmt(nframes);
      break;
    }

    if (fgets(line, (int)linelen, pipe)) {
      size_t len = strlen(line);
      if (len > 0) {
        line[len - 1] = 0; // line ends with \n

        char fn[128] = UNKNOWN;
        char fpath[128] = UNKNOWN;
        sscanf(line, "%127s (in %*[^)]) (%127[^)])", fn, fpath);
        offset += snprintf(trace + offset, (size_t)(TRACE_LEN - offset),
                           "  at 0x%0lx %s (%s)\n", framertaddr, fn, fpath);
        if (offset >= TRACE_LEN)
          break;
      }
    }

    // If the command failed, discard its output and fall back
    if (pclose(pipe) != 0) {
      fallbackfmt(nframes);
      break;
    }
  }
}
#else
// Format stack trace using backtrace_symbols (no debug info).
// Function names are only available when compiling with the -rdynamic flag.
static void fallbackfmt(int nframes) {
  ssize_t offset = 0;
  char **syms = backtrace_symbols(frames, nframes);
  if (syms) {
    for (int i = 2; i < nframes - 3; i++) {
      char framertaddr[32] = UNKNOWN, fn[128] = UNKNOWN;
      sscanf(syms[i], "%*[^(](%127[^+]%*s [%31[^]]]", fn, framertaddr);

      offset += snprintf(trace + offset, (size_t)(TRACE_LEN - offset),
                         "  at %s %s\n", framertaddr, fn);
      if (offset >= TRACE_LEN)
        break;
    }
  }
  free(syms);
}

// Format stack trace using addr2line.
// Falls back to fallbackfmt when addr2line is unavailable or fails
static void addr2linefmt(int nframes) {
  ssize_t offset = 0;
  for (int i = 2; i < nframes - 3; i++) {
    char fname[128] = UNKNOWN;
    uintptr_t binaddr = 0, framertaddr = 0;
    getframeinfo(frames[i], BASE_ADDRESS_AARCH64LINUX, fname, sizeof(fname),
                 &binaddr, &framertaddr);

    snprintf(cmd, cmdlen, "addr2line -e '%s' -f -p 0x%lx 2>/dev/null", fname,
             binaddr);
    FILE *pipe = popen(cmd, "r");

    // If we cannot get a pipe, just go in fallback mode
    if (!pipe) {
      fallbackfmt(nframes);
      break;
    }

    if (fgets(line, (int)linelen, pipe)) {
      size_t len = strlen(line);
      if (len > 0) {
        line[len - 1] = 0; // line ends with \n
        char fn[128] = UNKNOWN;
        char fpath[128] = UNKNOWN;
        sscanf(line, "%127s at %127[^\n]", fn, fpath);
        offset += snprintf(trace + offset, (size_t)(TRACE_LEN - offset),
                           "  at 0x%0lx %s (%s)\n", framertaddr, fn, fpath);
        if (offset >= TRACE_LEN)
          break;
      }
    }

    // If the command failed, discard its output and fall back
    if (pclose(pipe) != 0) {
      fallbackfmt(nframes);
      break;
    }
  }
}
#endif

void stacktraceat(FILE *out, const char *file, int linenr) {
  memset(trace, 0, TRACE_LEN);

  int nframes = backtrace(frames, MAX_FRAMES);
  if (nframes <= 0) {
    fprintf(out, "Unable to find frames.");
    return;
  }

#if defined(__APPLE__) && defined(__MACH__)
  atosfmt(nframes);
#else
  addr2linefmt(nframes);
#endif

  fprintf(out, "trace at %s:%d\n%s", file, linenr, trace);
}

#undef UNKNOWN
#undef BASE_ADDRESS_AARCH64LINUX
#undef BASE_ADDRESS_ARM64MAC

#include "./trace.h"

static int throw(void) {
  stacktrace();
  return 1;
}
static int inner(void) { return throw(); }

int main(void) { return inner(); }

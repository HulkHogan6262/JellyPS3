#include "test.h"

#include "core/storage.h"

#ifdef __PPU__
#include <sys/process.h>
#include <sysmodule/sysmodule.h>
SYS_PROCESS_PARAM(1001, 0x100000);
#endif

int g_failures = 0;
static TestCase* g_first = nullptr;

TestCase::TestCase(const char* n, void (*f)()) : name(n), fn(f), next(g_first) { g_first = this; }

int main() {
#ifdef __PPU__
  sysModuleLoad(SYSMODULE_FS);
#endif
  storage_create_dirs();
  int count = 0, failed = 0;
  for (TestCase* t = g_first; t; t = t->next, count++) {
    const int before = g_failures;
    t->fn();
    printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t->name);
    fflush(stdout);  // stdout is fully buffered on the console
    failed += g_failures != before;
  }
  printf("TESTS %s: %d/%d\n", failed ? "FAILED" : "PASSED", count - failed, count);
  fflush(stdout);
  return failed != 0;
}

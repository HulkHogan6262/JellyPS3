#include "test.h"

#include "core/storage.h"
#include "utils/file.h"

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
  // "0/2": every second test, so that two emulators share them.
  std::string text;
  int part = 0, parts = 1, index = 0, count = 0, failed = 0;
  if (read_file(data_path("tmp/tests.txt"), &text, 16) && (sscanf(text.c_str(), "%d/%d", &part, &parts) != 2 || parts < 1)) return 1;
  for (TestCase* t = g_first; t; t = t->next) {
    if (index++ % parts != part) continue;
    count++;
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

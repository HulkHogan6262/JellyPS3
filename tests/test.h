// Minimal test runner that also works on the console.
#pragma once
#include <cstdio>

struct TestCase {
  TestCase(const char* name, void (*fn)());
  const char* name;
  void (*fn)();
  TestCase* next;
};
extern int g_failures;

#define TEST(name)                                 \
  static void test_##name();                       \
  static TestCase case_##name(#name, test_##name); \
  static void test_##name()

#define CHECK(cond)                                                  \
  do {                                                               \
    if (!(cond)) {                                                   \
      printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
      g_failures++;                                                  \
    }                                                                \
  } while (0)

// RUN: %clang_cc1 -std=c++17 -ftrigraphs -E -verify %s
// expected-no-diagnostics

// Check that directives in a skipped block that continue on the next line hide
// the directive there.

#if 0
#define A R"(
#endif
#error raw string
)"
#define B b /*
#endif
#error block comment
*/
#define C c \
#endif
#error line splice
#define D d ??/
#endif
#error trigraph line splice
#define E e
#else
#define FOUND_ELSE
#endif

#ifndef FOUND_ELSE
#error #else after a skipped line not found
#endif

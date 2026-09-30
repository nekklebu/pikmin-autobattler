#ifndef _AUTOBATTLER_AB_TEST_H
#define _AUTOBATTLER_AB_TEST_H

// Minimal native test helpers. Tests are plain programs: main() runs the
// checks and returns ab_test_result(), non-zero when anything failed.

#include <stdio.h>

static int ab_checks = 0;
static int ab_failures = 0;

#define CHECK(cond)                                                     \
	do {                                                                \
		++ab_checks;                                                    \
		if (!(cond)) {                                                  \
			++ab_failures;                                              \
			printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
		}                                                               \
	} while (0)

#define CHECK_EQ(got, want)                                                                   \
	do {                                                                                      \
		long _g = (long)(got), _w = (long)(want);                                             \
		++ab_checks;                                                                          \
		if (_g != _w) {                                                                       \
			++ab_failures;                                                                    \
			printf("%s:%d: %s is %ld, want %ld\n", __FILE__, __LINE__, #got, _g, _w);         \
		}                                                                                     \
	} while (0)

static int ab_test_result()
{
	printf("%d checks, %d failed\n", ab_checks, ab_failures);
	return ab_failures != 0;
}

#endif

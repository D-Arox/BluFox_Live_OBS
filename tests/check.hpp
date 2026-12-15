// SPDX-License-Identifier: GPL-2.0-or-later
// A very small test harness so the tests need no third-party download.
#pragma once

#include <cstdio>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(expr)                                                                          \
	do {                                                                                 \
		++g_checks;                                                                  \
		if (!(expr)) {                                                               \
			++g_failures;                                                        \
			std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr); \
		}                                                                            \
	} while (0)

#define CHECK_EQ(a, b) CHECK((a) == (b))

#define TEST_MAIN_END()                                                                   \
	std::printf("%d checks, %d failures\n", g_checks, g_failures);                    \
	return g_failures == 0 ? 0 : 1

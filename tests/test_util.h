/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
 *
 * Copyright 2026 Md. Fazlul Karim.
 *
 * Gqrx is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 *
 * Gqrx is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Gqrx; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */
#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <cstdio>

/* Minimal assertion helpers so the tests do not depend on a test framework. */
static int g_test_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n",                \
                         __FILE__, __LINE__, #cond);                         \
            ++g_test_failures;                                               \
        }                                                                    \
    } while (0)

#define CHECK_VAL(cond, fmt, val)                                            \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s (" fmt ")\n",      \
                         __FILE__, __LINE__, #cond, val);                    \
            ++g_test_failures;                                               \
        }                                                                    \
    } while (0)

static inline int test_result()
{
    if (g_test_failures)
        std::fprintf(stderr, "%d check(s) failed\n", g_test_failures);
    else
        std::printf("all checks passed\n");
    return g_test_failures ? 1 : 0;
}

#endif // TEST_UTIL_H

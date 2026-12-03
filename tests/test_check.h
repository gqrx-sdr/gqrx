/* -*- c++ -*- */
/*
 * Gqrx SDR: Software defined radio receiver powered by GNU Radio and Qt
 *           https://gqrx.dk/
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
#ifndef GQRX_TEST_CHECK_H
#define GQRX_TEST_CHECK_H

#include <cstdlib>
#include <iostream>

#define TEST_CHECK(expression)                                                     \
    do                                                                             \
    {                                                                              \
        if (!(expression))                                                         \
        {                                                                          \
            std::cerr << "TEST_CHECK failed: " #expression << " at " << __FILE__  \
                      << ':' << __LINE__ << std::endl;                             \
            std::exit(EXIT_FAILURE);                                               \
        }                                                                          \
    } while (false)

#endif

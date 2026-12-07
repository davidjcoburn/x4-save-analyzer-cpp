#pragma once

#include <cstdlib>
#include <iostream>

inline int g_testFailures = 0;

#define TEST_CHECK(expr)                                                                         \
    do {                                                                                         \
        if (!(expr)) {                                                                           \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": expected (" #expr ")\n"; \
            ++g_testFailures;                                                                    \
        }                                                                                        \
    } while (false)

#define TEST_EQ(actual, expected)                                                                \
    do {                                                                                         \
        const auto& _act = (actual);                                                             \
        const auto& _exp = (expected);                                                           \
        if (!(_act == _exp)) {                                                                   \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": (" #actual ") == ("      \
                      << _act << "), expected (" << _exp << ")\n";                               \
            ++g_testFailures;                                                                    \
        }                                                                                        \
    } while (false)

void runUtilsTests();
void runBuildMapTests();
void runParserTests();

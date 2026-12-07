#include "test_harness.hpp"
#include <iostream>

int main() {
    std::cout << "==========================================\n";
    std::cout << "      RUNNING X4 ANALYZER SUITE TESTS     \n";
    std::cout << "==========================================\n\n";

    runUtilsTests();
    runBuildMapTests();
    runParserTests();

    if (g_testFailures > 0) {
        std::cerr << "==========================================\n";
        std::cerr << "  SUITE FAILED WITH " << g_testFailures << " FAILURE(S)!\n";
        std::cerr << "==========================================\n";
        return 1;
    }

    std::cout << "==========================================\n";
    std::cout << "      ALL SUITE TESTS PASSED SUCCESSFULLY! \n";
    std::cout << "==========================================\n";
    return 0;
}

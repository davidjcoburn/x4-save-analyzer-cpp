#include "test_harness.hpp"
#include "analyzer/utils.hpp"
#include <iostream>

void testFormatCredits() {
    TEST_EQ(formatCredits("12345"), "123.45 Cr");
    TEST_EQ(formatCredits("5"), "0.05 Cr");
    TEST_EQ(formatCredits("9999999999999999"), "99999999999999.99 Cr");
    TEST_EQ(formatCredits("-250"), "-2.50 Cr");
    TEST_EQ(formatCredits(""), "N/A");
    TEST_EQ(formatCredits("invalid"), "N/A");
    std::cout << "testFormatCredits passed!" << std::endl;
}

void testFormatGameTime() {
    TEST_EQ(formatGameTime("90061"), "1d 1h 1m 1s");
    TEST_EQ(formatGameTime("3661"), "1h 1m 1s");
    TEST_EQ(formatGameTime("45"), "45s");
    TEST_EQ(formatGameTime(""), "N/A");
    TEST_EQ(formatGameTime("-10"), "N/A");
    TEST_EQ(formatGameTime("1e30"), "N/A");
    std::cout << "testFormatGameTime passed!" << std::endl;
}

void testUnescapeXmlEntities() {
    TEST_EQ(unescapeXmlEntities("Plain Text"), "Plain Text");
    TEST_EQ(unescapeXmlEntities("Small &amp; Medium"), "Small & Medium");
    TEST_EQ(unescapeXmlEntities("Boso&apos;s &quot;Ship&quot; &lt;1&gt;"), "Boso's \"Ship\" <1>");
    TEST_EQ(trimWhitespace("  \t hello \r\n"), "hello");
    std::cout << "testUnescapeXmlEntities passed!" << std::endl;
}

void testFormatCoord() {
    TEST_EQ(formatCoord(12345.6), "12.3km");
    TEST_EQ(formatCoord(0.0), "0.0km");
    TEST_EQ(formatCoord(-12.0), "0.0km");
    std::cout << "testFormatCoord passed!" << std::endl;
}

void testFormatSaveDate() {
    TEST_EQ(formatSaveDate(""), "N/A");
    std::string formatted = formatSaveDate("1690000000");
    TEST_CHECK(formatted.size() == 19 && formatted[4] == '-' && formatted[7] == '-');
    std::cout << "testFormatSaveDate passed!" << std::endl;
}

void runUtilsTests() {
    int before = g_testFailures;
    testFormatCredits();
    testFormatGameTime();
    testUnescapeXmlEntities();
    testFormatCoord();
    testFormatSaveDate();
    if (g_testFailures == before) {
        std::cout << "[PASS] All Utils Tests Passed!\n" << std::endl;
    }
}

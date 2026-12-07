#pragma once

#include <algorithm>
#include <iostream>
#include <string>
#include <iomanip>

struct ProgressBar {
    static void update(size_t bytesProcessed, size_t totalBytes = 0) {
        if (totalBytes == 0) {
            double mb = static_cast<double>(bytesProcessed) / (1024.0 * 1024.0);
            std::cout << "\rScanning save game... " << std::fixed << std::setprecision(1) << mb << " MB" << std::flush;
        } else {
            constexpr size_t barWidth = 40;
            size_t clamped = std::min(bytesProcessed, totalBytes);
            size_t pos = (barWidth * clamped) / totalBytes;
            double pct = (100.0 * static_cast<double>(clamped)) / static_cast<double>(totalBytes);
            std::cout << "\rScanning... [" << std::string(pos, '=') << std::string(barWidth - pos, ' ') << "] "
                      << std::fixed << std::setprecision(1) << pct << "%" << std::flush;
        }
    }

    static void finish() {
        std::cout << "\rScanning save game... Complete!                             " << std::endl;
    }
};

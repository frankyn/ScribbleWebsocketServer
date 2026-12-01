#include "Logger.h"

#include <fstream>
#include <system_error>
#include <utility>

namespace scribble {

Logger::Logger(std::filesystem::path logFilePath)
    : logFilePath_(std::move(logFilePath)) {}

void Logger::print(std::string_view output) {
    const std::scoped_lock lock(mutex_);

    const auto parent = logFilePath_.parent_path();
    if (!parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }

    std::ofstream file(logFilePath_, std::ios::out | std::ios::app);
    if (!file.is_open()) {
        return;
    }

    file << output << '\n';
}

}  // namespace scribble

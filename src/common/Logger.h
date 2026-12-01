#ifndef LOGGER_HEADER
#define LOGGER_HEADER

#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

#include "ILogger.h"

namespace scribble {

using LogString = std::string;

class Logger final : public ILogger {
public:
    explicit Logger(std::filesystem::path logFilePath = "logs/logger.txt");
    ~Logger() override = default;

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    Logger(Logger&&) = delete;
    Logger& operator=(Logger&&) = delete;

    void print(std::string_view output) override;

private:
    std::filesystem::path logFilePath_;
    std::mutex mutex_;
};

}  // namespace scribble

#endif

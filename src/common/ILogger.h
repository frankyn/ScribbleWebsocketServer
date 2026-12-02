#ifndef ILOGGER_HEADER
#define ILOGGER_HEADER

#include <string_view>

namespace scribble {

class ILogger {
public:
    ILogger() = default;
    virtual ~ILogger() = default;

    ILogger(const ILogger&) = delete;
    ILogger& operator=(const ILogger&) = delete;
    ILogger(ILogger&&) = delete;
    ILogger& operator=(ILogger&&) = delete;

    virtual void print(std::string_view output) = 0;
};

class NullLogger final : public ILogger {
public:
    void print(std::string_view /*output*/) override {}
};

}  // namespace scribble

#endif

#ifndef LOGGER_HEADER
#define LOGGER_HEADER

#include <string>
#include <mutex>

typedef std::string LogString;

/*
    LogSink:
        Where log lines end up. Logger depends on this abstraction, so a new
        destination (stdout, syslog, a test buffer) is a new LogSink rather than
        a change to Logger.
*/
class LogSink {
public:
    virtual ~LogSink() {}

    virtual void write(const LogString &line) = 0;
};

// Appends each line to a file (default: logs/logger.txt).
class FileLogSink : public LogSink {
public:
    explicit FileLogSink(const std::string &path = "logs/logger.txt");

    void write(const LogString &line);

private:
    std::string path;
};

// Process-wide logger. The sink can be replaced with setSink().
class Logger {
public:
    static Logger *Instance();

    // Logger does not take ownership; the sink must outlive its use.
    void setSink(LogSink *sink);

    void print(const LogString &output);

private:
    Logger();

    Logger(Logger const &);

    Logger &operator=(Logger const &);

    std::mutex lock;
    FileLogSink defaultSink;
    LogSink *sink;
};

#define Log(o) Logger::Instance()->print(o)
#endif

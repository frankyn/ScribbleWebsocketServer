#include "Logger.h"
#include <fstream>
#include <utility>

namespace scribble {

FileLogSink::FileLogSink(std::string filePath) : path(std::move(filePath)) {
}

void FileLogSink::write(const LogString &line) {
    std::ofstream out(path, std::ios::app);
    if (out) {
        out << line << '\n';
    }
}

Logger::Logger() : sink(&defaultSink) {
}

Logger *Logger::Instance() {
    static Logger instance;
    return &instance;
}

void Logger::setSink(LogSink *newSink) {
    std::lock_guard<std::mutex> guard(lock);
    sink = newSink ? newSink : &defaultSink;
}

void Logger::print(const LogString &output) {
    std::lock_guard<std::mutex> guard(lock);
    sink->write(output);
}

}  // namespace scribble

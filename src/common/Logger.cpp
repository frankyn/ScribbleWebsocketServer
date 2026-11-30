#include "Logger.h"
#include <cstdio>

FileLogSink::FileLogSink(const std::string &path) : path(path) {
}

void FileLogSink::write(const LogString &line) {
    FILE *fp = fopen(path.c_str(), "a+");
    if (!fp) {
        return;
    }
    std::string out = line + "\n";
    fwrite(out.c_str(), sizeof(char), out.length(), fp);
    fclose(fp);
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

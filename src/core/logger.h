#pragma once

#include <chrono>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace op {

enum class LogLevel {
    Debug,
    Info,
    Warn,
    Error
};

struct LogEntry {
    std::string timestamp;
    LogLevel level;
    std::string source;
    std::string message;
};

class Logger {
public:
    static Logger& Instance();

    void Init(const std::string& logFilePath);
    void Shutdown();

    void Log(LogLevel level, const std::string& source, const std::string& message);
    void Debug(const std::string& source, const std::string& message) { Log(LogLevel::Debug, source, message); }
    void Info(const std::string& source, const std::string& message)  { Log(LogLevel::Info, source, message); }
    void Warn(const std::string& source, const std::string& message)  { Log(LogLevel::Warn, source, message); }
    void Error(const std::string& source, const std::string& message) { Log(LogLevel::Error, source, message); }

    std::vector<LogEntry> GetEntriesSnapshot() const;
    void Clear();

private:
    Logger() = default;
    static std::string FormatTimestamp();
    static const char* LevelToString(LogLevel level);

    mutable std::mutex mutex_;
    std::deque<LogEntry> entries_;
    std::string filePath_;
    bool initialized_ = false;
    static constexpr size_t kMaxEntries = 2000;
};

} // namespace op

#include "core/logger.h"

#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace op {

Logger& Logger::Instance() {
    static Logger instance;
    return instance;
}

void Logger::Init(const std::string& logFilePath) {
    std::lock_guard<std::mutex> lock(mutex_);
    filePath_ = logFilePath;
    initialized_ = true;

    std::ofstream ofs(filePath_, std::ios::trunc);
    if (ofs.is_open()) {
        ofs << "=== TMNFPlanet Log Started (" << FormatTimestamp() << ") ===\n";
    }
}

void Logger::Shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_ && !filePath_.empty()) {
        std::ofstream ofs(filePath_, std::ios::app);
        if (ofs.is_open()) {
            ofs << "=== TMNFPlanet Log Ended (" << FormatTimestamp() << ") ===\n";
        }
    }
    initialized_ = false;
}

void Logger::Log(LogLevel level, const std::string& source, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    LogEntry entry{FormatTimestamp(), level, source, message};

    entries_.push_back(entry);
    if (entries_.size() > kMaxEntries) {
        entries_.pop_front();
    }

    if (initialized_ && !filePath_.empty()) {
        std::ofstream ofs(filePath_, std::ios::app);
        if (ofs.is_open()) {
            ofs << "[" << entry.timestamp << "] [" << LevelToString(level) << "] [" << source << "] " << message << "\n";
        }
    }
}

std::vector<LogEntry> Logger::GetEntriesSnapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::vector<LogEntry>(entries_.begin(), entries_.end());
}

void Logger::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
}

std::string Logger::FormatTimestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuf{};
    localtime_s(&tmBuf, &tt);

    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%H:%M:%S");
    return oss.str();
}

const char* Logger::LevelToString(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info:  return "INFO";
        case LogLevel::Warn:  return "WARN";
        case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

} // namespace op

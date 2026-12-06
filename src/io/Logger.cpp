#include "io/Logger.hpp"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <omp.h>

namespace dc {

LogLevel parseLogLevel(const std::string& s) {
    if (s == "debug") return LogLevel::Debug;
    if (s == "warn")  return LogLevel::Warn;
    if (s == "error") return LogLevel::Error;
    return LogLevel::Info;
}

Logger& Logger::instance() {
    // Function-local static: initialisation is thread-safe since C++11.
    static Logger logger;
    return logger;
}

void Logger::init(int rank, LogLevel level, const std::string& dir, bool echoInfo) {
    std::lock_guard<std::mutex> lock(mutex_);
    rank_ = rank;
    level_ = level;
    echoInfo_ = echoInfo;
    if (!dir.empty()) {
        std::filesystem::create_directories(dir);
        file_.open(dir + "/rank" + std::to_string(rank) + ".log", std::ios::trunc);
    }
}

void Logger::log(LogLevel level, const std::string& msg) {
    static constexpr const char* kNames[] = {"DEBUG", "INFO ", "WARN ", "ERROR"};

    // Format outside the lock (see class comment).
    const auto now = std::chrono::system_clock::now();
    const auto t = std::chrono::system_clock::to_time_t(now);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now.time_since_epoch()).count() % 1000;
    std::tm tm{};
    localtime_r(&t, &tm);
    std::ostringstream line;
    line << std::put_time(&tm, "%H:%M:%S") << '.' << std::setw(3) << std::setfill('0') << ms
         << " [" << kNames[static_cast<int>(level)] << "] [r" << rank_ << ":t"
         << omp_get_thread_num() << "] " << msg << '\n';
    const std::string text = line.str();

    std::lock_guard<std::mutex> lock(mutex_);
    if (file_.is_open()) file_ << text;
    if (level >= LogLevel::Warn || (echoInfo_ && level == LogLevel::Info)) std::cerr << text;
}

} // namespace dc

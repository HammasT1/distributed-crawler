#pragma once
#include <atomic>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>

namespace dc {

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

LogLevel parseLogLevel(const std::string& s);

/// Thread-safe logger with levels. One instance per process (= per MPI rank),
/// writing to <dir>/rank<R>.log and echoing warnings/errors (and info on rank 0)
/// to stderr.
///
/// WHY a mutex: many OpenMP threads log concurrently; std::ofstream is not
/// thread-safe, and unsynchronised writes would interleave characters from
/// different lines (and is a data race = undefined behaviour). The message is
/// fully formatted *before* taking the lock, so the critical section is only
/// the actual write - this keeps contention low.
class Logger {
public:
    static Logger& instance();

    /// Open the per-rank log file. Safe to call once at start-up.
    void init(int rank, LogLevel level, const std::string& dir, bool echoInfo);

    void setLevel(LogLevel level) noexcept { level_.store(level, std::memory_order_relaxed); }
    // Atomic read: checked from every thread on every log call without locking.
    bool enabled(LogLevel level) const noexcept {
        return level >= level_.load(std::memory_order_relaxed);
    }
    void log(LogLevel level, const std::string& msg);

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

private:
    Logger() = default;
    std::mutex    mutex_;
    std::ofstream file_;
    std::atomic<LogLevel> level_{LogLevel::Info};
    int           rank_  = 0;
    bool          echoInfo_ = true;
};

} // namespace dc

// Lazy-evaluating logging macros: the stream expression is only built if the
// level is enabled, so DC_DEBUG in hot loops costs a single comparison.
#define DC_LOG(lvl, expr)                                                   \
    do {                                                                    \
        if (::dc::Logger::instance().enabled(lvl)) {                        \
            std::ostringstream dc_log_os_;                                  \
            dc_log_os_ << expr;                                             \
            ::dc::Logger::instance().log(lvl, dc_log_os_.str());            \
        }                                                                   \
    } while (0)
#define DC_DEBUG(expr) DC_LOG(::dc::LogLevel::Debug, expr)
#define DC_INFO(expr)  DC_LOG(::dc::LogLevel::Info, expr)
#define DC_WARN(expr)  DC_LOG(::dc::LogLevel::Warn, expr)
#define DC_ERROR(expr) DC_LOG(::dc::LogLevel::Error, expr)

#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace dc {

/// Set of URLs already seen (enqueued or crawled). Implementations MUST be
/// safe for concurrent insert()/contains() from many threads.
class IVisitedSet {
public:
    virtual ~IVisitedSet() = default;

    /// Atomically "test-and-insert": returns true iff `key` was NOT present
    /// before this call. Exactly one of several racing threads inserting the
    /// same key gets `true` (for exact sets), so the URL is enqueued once.
    virtual bool insert(std::string_view key) = 0;
    virtual bool contains(std::string_view key) const = 0;
    virtual std::size_t size() const = 0;
    /// Approximate heap memory used, for the memory comparison in the report.
    virtual std::size_t memoryBytes() const = 0;
    virtual std::string name() const = 0;
};

} // namespace dc

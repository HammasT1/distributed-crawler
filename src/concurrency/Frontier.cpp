#include "concurrency/Frontier.hpp"

#include <algorithm>

namespace dc {

void Frontier::push(UrlItem item) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto lvl = static_cast<std::size_t>(std::max(0, item.depth));
        if (levels_.size() <= lvl) levels_.resize(lvl + 1);
        levels_[lvl].push_back(std::move(item));
        minLevel_ = std::min(minLevel_, lvl);
        ++count_;
    }
    // Notify after unlocking so the woken thread does not immediately block on the mutex.
    cv_.notify_one();
}

void Frontier::pushMany(std::vector<UrlItem> items) {
    if (items.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& item : items) {
            const auto lvl = static_cast<std::size_t>(std::max(0, item.depth));
            if (levels_.size() <= lvl) levels_.resize(lvl + 1);
            levels_[lvl].push_back(std::move(item));
            minLevel_ = std::min(minLevel_, lvl);
            ++count_;
        }
    }
    cv_.notify_all();
}

void Frontier::beginRound(std::size_t budget) {
    std::lock_guard<std::mutex> lock(mutex_);
    budgetLeft_ = budget;
    stopped_ = false;
    active_ = 0;
}

std::optional<UrlItem> Frontier::pop() {
    std::unique_lock<std::mutex> lock(mutex_);
    // Wait while there is nothing to take *but* some worker may still produce work.
    // (Predicate form of wait() also handles spurious wake-ups.)
    cv_.wait(lock, [this] { return stopped_ || budgetLeft_ == 0 || count_ > 0 || active_ == 0; });

    if (stopped_ || budgetLeft_ == 0 || count_ == 0) return std::nullopt;

    while (levels_[minLevel_].empty()) ++minLevel_;
    UrlItem item = std::move(levels_[minLevel_].front());
    levels_[minLevel_].pop_front();
    --count_;
    ++active_;
    if (budgetLeft_ != kUnlimited && --budgetLeft_ == 0) {
        lock.unlock();
        cv_.notify_all(); // budget exhausted: release threads waiting for more work
    }
    return item;
}

void Frontier::taskDone() {
    bool wakeAll = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        --active_;
        wakeAll = (active_ == 0 && count_ == 0);
    }
    // Last busy worker finished and nothing is queued => everyone waiting can exit.
    if (wakeAll) cv_.notify_all();
}

void Frontier::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopped_ = true;
    }
    cv_.notify_all();
}

std::size_t Frontier::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return count_;
}

} // namespace dc

/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#pragma once
#include "marks.hpp"
#include <condition_variable>
#include <mutex>
#include <thread>

namespace chart {
// One writer per live session. Superseded work must never clear the warning
// for a newer intent, or complete after a more recent write.
class MarkStore {
  public:
    explicit MarkStore(std::filesystem::path directory);
    ~MarkStore();
    enum class Status { saved, pending, unsaved, removalFailed };
    const auto& initial() const { return restored; }
    Status update(const std::optional<ManOverboardMark>&);

  private:
    void run();
    const std::filesystem::path directory;
    const std::optional<ManOverboardMark> restored;
    std::optional<ManOverboardMark> desired;
    ManOverboardMark last;
    std::mutex mutex;
    std::condition_variable changed;
    Status status = Status::saved;
    bool closing{};
    std::uint64_t revision{};
    std::thread worker;
};
} // namespace chart

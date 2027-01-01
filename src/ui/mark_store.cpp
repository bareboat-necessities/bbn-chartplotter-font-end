/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "mark_store.hpp"
#include <iostream>
#include <stdexcept>

namespace chart {
namespace {
bool matches(const ManOverboardMark& mark, const std::optional<ManOverboardMark>& disk) {
    if (!disk || disk->pressed != mark.pressed || disk->fixAge != mark.fixAge ||
        bool(disk->position) != bool(mark.position)) return false;
    // Coordinates in the existing file format are rounded to nine places.
    return !mark.position || (std::abs(mark.position->latitude - disk->position->latitude) <= 1e-9 &&
                              std::abs(mark.position->longitude - disk->position->longitude) <= 1e-9);
}
}

MarkStore::MarkStore(std::filesystem::path path)
    : directory(std::move(path)), restored(readManOverboard(directory)), desired(restored),
      worker([this] { run(); }) {}

MarkStore::~MarkStore() {
    {
        std::lock_guard lock(mutex);
        closing = true;
    }
    changed.notify_one();
    worker.join();
}

MarkStore::Status MarkStore::update(const std::optional<ManOverboardMark>& mark) {
    std::lock_guard lock(mutex);
    if (mark != desired) {
        desired = mark;
        ++revision;
        status = status == Status::saved || status == Status::pending ? Status::pending
                 : mark ? Status::unsaved : Status::removalFailed;
        changed.notify_one();
    }
    return status;
}

void MarkStore::run() {
    using namespace std::chrono_literals;
    // Track actual disk identity even when a later intent supersedes the
    // result. A queued mark may have been coalesced without ever being written.
    auto persisted = restored;
    std::unique_lock lock(mutex);
    for (;;) {
        changed.wait(lock, [&] { return closing || status != Status::saved; });
        if (status == Status::saved) return;
        const auto version = revision;
        const auto mark = desired;
        const bool finalAttempt = closing;
        lock.unlock();
        auto result = Status::saved;
        try {
            if (mark) {
                try {
                    writeManOverboard(directory, *mark);
                } catch (...) {
                    // Directory sync may fail after a successful rename.
                    if (matches(*mark, readManOverboard(directory))) persisted = mark;
                    throw;
                }
                persisted = mark;
                if (!matches(*mark, readManOverboard(directory)))
                    throw std::runtime_error("mark verification failed");
            } else {
                if (persisted) removeManOverboard(directory, *persisted);
                if (std::filesystem::symlink_status(directory / "man-overboard").type() !=
                    std::filesystem::file_type::not_found)
                    throw std::runtime_error("mark still present");
                persisted.reset();
            }
        } catch (const std::exception& error) {
            std::cerr << "Cannot save MOB mark: " << error.what() << '\n';
            result = mark ? Status::unsaved : Status::removalFailed;
        }
        lock.lock();
        if (version != revision) continue;
        status = result;
        if (finalAttempt) return;
        if (status != Status::saved)
            changed.wait_for(lock, 2s, [&] { return closing || revision != version; });
    }
}
} // namespace chart

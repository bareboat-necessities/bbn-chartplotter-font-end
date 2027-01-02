/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "api/service.hpp"
#include "events/mailbox.hpp"
#include "connections/registry.hpp"
#include <latch>
#include <utility>
#include "replay/journal.hpp"

namespace helm::vessel {
Service::~Service() {
    stop();
}
void Service::cancel() {
    worker.request_stop();
}
void Service::stop() {
    cancel();
    if (worker.joinable()) worker.join();
    mailbox.reset();
}

void Service::start(Options options, std::function<void()> wake) {
    if ((options.mode == Mode::replay) != !options.replay.empty() ||
        (options.mode == Mode::replay && !options.record.empty()))
        throw std::invalid_argument("Choose recording or replay");
    validate(options);
    stop();
    mailbox = std::make_shared<Mailbox>();
    std::latch ready(1);
    worker = std::jthread(
        [box = mailbox, options = std::move(options), wake = std::move(wake), &ready](std::stop_token stop) {
            Model model(options.device);
            model.mode = options.mode;
            auto now = options.clock();
            if (model.mode == Mode::demo)
                simulate(model.store, micros(now));
            else if (options.endpoint == "off")
                model.status = Status::disabled;
            box->publish(model, now);
            box->pending = false;
            box->state.paused = options.paused;
            ready.count_down();
            if (model.mode == Mode::replay) {
                play(stop, *box, options, wake);
                return;
            }
            std::optional<Recorder> journal;
            auto record = [&](Time time) {
                if (!journal) return false;
                if (!journal->append(*box, time)) journal.reset();
                std::lock_guard lock(box->mutex);
                auto& status = box->state;
                if (status.recording && journal) return false;
                status.recording = journal.has_value();
                status.error = !journal;
                return true;
            };
            auto begin = [&](const std::filesystem::path& path, Time time) {
                journal.reset();
                {
                    std::lock_guard lock(box->mutex);
                    box->state.recording = box->state.error = false;
                }
                if (path.empty()) return true;
                journal.emplace(path, options.limitBytes);
                return record(time);
            };
            if (!options.record.empty() && begin(options.record, now) && wake) wake();
            if (model.mode == Mode::live)
                runConnections(stop, model, options, *box, [&](Time time) {
                    auto generation = box->generation;
                    bool signal = box->publish(model, time);
                    std::optional<std::filesystem::path> request;
                    {
                        std::lock_guard lock(box->mutex);
                        request = std::exchange(box->journal, {});
                    }
                    if (request) {
                        begin(*request, time);
                        {
                            std::lock_guard lock(box->mutex);
                            box->state.pending = false;
                        }
                        if (wake) wake();
                        return;
                    }
                    if (generation != box->generation && record(time)) signal = true;
                    if (signal && wake) wake();
                });
        });
    ready.wait();
}

std::shared_ptr<const Snapshot> Service::snapshot() const {
    if (!mailbox) return {};
    std::lock_guard lock(mailbox->mutex);
    return mailbox->current;
}
bool Service::test(const Input& input) {
    if (!mailbox) return false;
    try {
        validate({.inputs = {input}});
    } catch (const std::invalid_argument&) {
        return false;
    }
    std::lock_guard lock(mailbox->mutex);
    if (!mailbox->current || mailbox->current->mode != Mode::live) return false;
    mailbox->request = input;
    mailbox->probe = {ProbeState::testing};
    ++mailbox->probeSequence;
    mailbox->testRequested.notify_one();
    return true;
}
bool Service::record(std::filesystem::path path) {
    if (!mailbox) return false;
    std::lock_guard lock(mailbox->mutex);
    if (!mailbox->current || mailbox->current->mode != Mode::live || mailbox->state.pending) return false;
    mailbox->journal = std::move(path);
    mailbox->state.pending = true;
    mailbox->testRequested.notify_one();
    return true;
}
void Service::inspectSources(bool enabled) {
    if(mailbox) mailbox->inspect.store(enabled);
}
void Service::cancelTest() {
    if (!mailbox) return;
    std::lock_guard lock(mailbox->mutex);
    mailbox->request.reset();
    mailbox->probe = {};
    ++mailbox->probeSequence;
    mailbox->testRequested.notify_one();
}
ProbeResult Service::probe() const {
    if (!mailbox) return {};
    std::lock_guard lock(mailbox->mutex);
    return mailbox->probe;
}
Subscription Service::subscribe() const {
    Subscription reader;
    reader.mailbox = mailbox;
    return reader;
}
} // namespace helm::vessel

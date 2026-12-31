#include "api/service.hpp"
#include "events/mailbox.hpp"
#include "connections/registry.hpp"
#include <latch>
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
                if (!journal) return;
                if (!journal->append(*box, time)) journal.reset();
                std::lock_guard lock(box->mutex);
                box->state.recording = journal.has_value();
                box->state.error = !journal;
            };
            if (!options.record.empty()) {
                journal.emplace(options.record, options.limitBytes);
                record(now);
                if (wake) wake();
            }
            if (model.mode == Mode::live &&
                (model.status != Status::disabled || !options.inputs.empty() || !options.signalk.empty()))
                runConnections(stop, model, options, [&](Time time) {
                    auto generation = box->generation;
                    bool signal = box->publish(model, time);
                    if (generation != box->generation) record(time);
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
Subscription Service::subscribe() const {
    Subscription reader;
    reader.mailbox = mailbox;
    return reader;
}
} // namespace helm::vessel

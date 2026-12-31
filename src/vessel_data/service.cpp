#include "api/service.hpp"
#include "events/mailbox.hpp"
#include "connections/registry.hpp"
#include <latch>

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
            ready.count_down();
            if (model.mode == Mode::live)
                runConnections(stop, model, options, *box, [&](Time time) {
                    if (box->publish(model, time) && wake) wake();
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

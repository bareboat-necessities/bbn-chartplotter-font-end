#include "mailbox.hpp"
#include <utility>

namespace helm::vessel {
bool Mailbox::publish(Model& model, Time time) {
    auto next = model.snapshot(time);
    std::lock_guard lock(mutex);
    if (current && current->connections == next.connections && current->status == next.status &&
        current->endpoint == next.endpoint && current->device == next.device &&
        next.data.event_sequence == cursor && next.data.source_overflows == current->data.source_overflows &&
        next.data.queue_overflows == current->data.queue_overflows) {
        size_t i = 0;
        while (i < signalk_mini::quantity_count && !next.data.changed(static_cast<Q>(i), current->data))
            ++i;
        if (i == signalk_mini::quantity_count) return false;
    }
    model.selection.events_since(
        cursor, [&](const Event& event) { events[(event.sequence - 1) % events.size()] = event; });
    current = std::make_shared<const Snapshot>(std::move(next));
    ++generation;
    return !std::exchange(pending, true);
}

std::optional<Update> Subscription::take() {
    auto box = mailbox.lock();
    if (!box) return {};
    std::lock_guard lock(box->mutex);
    if (generation == box->generation) return {};
    generation = box->generation;
    box->pending = false;
    Update result{box->current};
    if (box->cursor - cursor > box->events.size()) {
        result.missed = box->cursor - cursor - box->events.size();
        cursor += result.missed;
    }
    while (cursor < box->cursor)
        result.events.push_back(box->events[cursor++ % box->events.size()]);
    return result;
}
} // namespace helm::vessel

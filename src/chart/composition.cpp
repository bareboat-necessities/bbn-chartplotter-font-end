/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#include "app/helm.hpp"
#ifndef CHART_API_CHART_CAMERA_ONLY
#include <chart_api/chart/adapters/vulkan.hpp>
namespace helm {
void Helm::attach() {
    using chart::vulkan::Frame;
    chart::vulkan::Composition hooks;
    hooks.context = this;
    hooks.prepare = [](void *p, const Frame &f) noexcept {
        auto &h = *static_cast<Helm *>(p);
        try {
            uwd::VulkanTarget target{f.pass, 0, f.samples,
                                     f.format == VK_FORMAT_B8G8R8A8_SRGB || f.format == VK_FORMAT_R8G8B8A8_SRGB};
            if (!h.widgets)
                h.widgets = std::make_unique<uwd::VulkanRenderer>(f.physical, f.device, target, f.framesInFlight);
            else if (h.pass != f.pass)
                h.widgets->set_target(target);
            h.pass = f.pass;
            h.widgets->prepare(f.commands, f.slot, h.ui.draw_list());
        } catch (...) {
            h.drawError = std::current_exception();
        }
    };
    hooks.draw = [](void *p, const Frame &f) noexcept {
        auto &h = *static_cast<Helm *>(p);
        if (!h.drawError) try {
                h.widgets->draw(f.commands, f.slot, h.ui.draw_list());
            } catch (...) {
                h.drawError = std::current_exception();
            }
    };
    hooks.release = [](void *p, VkDevice) noexcept { static_cast<Helm *>(p)->widgets.reset(); };
    auto result = engine->rendering().attach(chart::vulkan::windowTarget(window, hooks));
    if (!result) throw std::runtime_error(result.error().message);
    engine->events().setWakeupCallback([] {
        SDL_Event e{};
        e.type = SDL_USEREVENT;
        SDL_PushEvent(&e);
    });
    vulkan = true;
}
} // namespace helm
#endif

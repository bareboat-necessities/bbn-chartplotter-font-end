#pragma once
#include <chart_api/chart/tools/wizard.hpp>
#include <SDL.h>

namespace chart::app::setup {
// The embedding application owns SDL and its event pump. Reserve a footer
// for live status, and allow urgent shortcuts to leave the modal loop.
struct WizardHost {
    std::function<std::string()> poll;
    std::function<bool(const SDL_Event&)> interrupt;
    std::function<void()> showStatus;
};
bool hostedWizard(Profile&, const fs::path&, const api::JobRequest&, Overrides, int, PageFactory, WizardHost);
}

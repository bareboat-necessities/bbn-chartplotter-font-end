/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include <chart_api/chart/tools/wizard.hpp>

namespace chart::app::setup {
bool boatWizard(Profile &, const api::JobRequest &, Overrides, int step);
}

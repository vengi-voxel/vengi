/**
 * @file
 */

#pragma once

#include "Metric.h"

namespace metric {

bool count(const core::String &key, int delta = 1, const TagMap &tags = {});
bool gauge(const core::String &key, uint32_t value, const TagMap &tags = {});
bool init(const core::String &appname, bool defaultJson = false);
void shutdown();

} // namespace metric

// The desktop trail overlay. It runs on its own thread so that menus and the
// app window can never make the trail stutter.
#pragma once
#include <windows.h>
#include <memory>
#include "trail.h"

namespace engine {
bool start(HINSTANCE inst, float scale);
void set(const trail::Settings& settings, bool paused,
         std::shared_ptr<const trail::Skin> skin);  // skin may be null
void stop();
}  // namespace engine

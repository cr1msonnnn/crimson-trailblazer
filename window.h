// The app window (Windows side of ui.h).
#pragma once
#include <windows.h>
#include "model.h"

namespace window {
bool init(HINSTANCE inst, Host& host, float dpiScale);
void open();
HWND handle();     // the app window, to own dialogs
void close(bool thenQuit, HWND owner);  // slides away, then destroys owner if asked
void minimize();
void toggleMaximize();  // fill the screen, or go back to a window
void refresh();     // after settings change elsewhere
int frame();        // draws if due; returns ms until the next frame, or -1 when idle
void shutdown();
}  // namespace window

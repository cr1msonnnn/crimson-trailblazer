// The imported osu! skin, kept in %APPDATA%\CursorTrailblazer\skin.
#pragma once
#include <memory>
#include <string>
#include "trail.h"

namespace skin {
// Extracts the images from an .osk, replacing any earlier import. On failure the
// earlier import is left alone and error says why.
bool import(const wchar_t* oskPath, std::string& error);
std::shared_ptr<const trail::Skin> load();  // null if nothing has been imported
}  // namespace skin

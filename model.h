// What the app window can see and change. Portable: no Windows headers.
#pragma once
#include <memory>
#include "trail.h"

struct Model {
    trail::Settings s;
    bool dot = true;
    bool paused = false;
    bool toTray = true;    // closing the window keeps the app running in the tray
    bool startup = false;  // start with Windows
    bool skinOn = false;   // use the imported skin
    std::shared_ptr<const trail::Skin> skin;  // null until one is imported

    // The skin's images, when they are what should be on screen.
    const trail::Sprite* skinCursor() const {
        return skinOn && skin && !skin->cursor.empty() ? &skin->cursor : nullptr;
    }
    const trail::Sprite* skinTrail() const {
        return skinOn && skin && !skin->trail.empty() ? &skin->trail : nullptr;
    }
};

struct Host {
    virtual ~Host() = default;
    virtual Model& model() = 0;
    virtual void apply() = 0;  // save the model and put it into effect
    virtual void toggleStartup() = 0;
    virtual void quit() = 0;
    virtual void closeWindow() = 0;
    virtual void minimizeWindow() = 0;
    virtual void importSkin() = 0;  // ask for an .osk file and use it
    virtual void toggleMaximize() = 0;
};

// The in-game settings menu (F1, or Back + Start): menu/menu.h drawn with Dear ImGui.
// xenia_bridge.cpp opens it, feeds it and supplies the textures. UI thread only.
#pragma once
#include <cstdint>
#include <functional>

struct ImGuiIO;

namespace wet
{
    struct HostPadState;
}

namespace wet::f1
{
    struct Host
    {
        std::function<void*(int w, int h, const uint8_t* rgba)> texture;   // an ImTextureID
        std::function<void*(uint32_t imageId)> icon;                       // an achievement's, or null
        std::function<bool()> fullscreen;
        std::function<void(bool)> setFullscreen;
        std::function<void()> applyPicture;     // after a change to the picture's options
        std::function<bool()> nisUnsupported;
        std::function<void()> recheckTextures;  // after a change to Rubi's colours
        std::function<void()> close, quit;
    };

    // Before Dear ImGui builds its font texture. The first of the menu's letters also
    // becomes the overlay's font (FPS counter, pop-ups, hints).
    void LoadFonts(ImGuiIO& io);
    void SetUp(Host host);
    void Opened(const HostPadState& pad);   // what is held down now doesn't count as a press
    void Draw(ImGuiIO& io, const HostPadState& pad);
    void Go(int section, int row);          // for pictures of it
}

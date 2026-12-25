// The options' pages, the same in the launcher and in the in-game F1 menu. Each side says how
// an option is read and changed (by its name in wet.ini) and adds what only it has.
#pragma once
#include "menu.h"

namespace menu
{
    struct Pages
    {
        std::function<int(const char*)> get;
        std::function<void(const char*, int)> set;
        bool inGame = false;
        std::function<void()> keyBindings;   // opens that page
        bool customFps = false;              // "Custom" is chosen: any rate, on a slider

        Row Tick(const char* name, const char* key, const char* help)
        {
            return Check(name, [this, key] { return get(key) != 0; }, [this, key](int v) { set(key, v); }, help);
        }
        Row Choice(const char* name, const char* key, std::vector<std::string> items, std::string help)
        {
            return List(name, std::move(items), [this, key] { return get(key); }, [this, key](int v) { set(key, v); }, std::move(help));
        }
        Row Bar(const char* name, const char* key, int lo, int hi, const char* unit, const char* help)
        {
            return Slide(name, lo, hi, unit, [this, key] { return get(key); }, [this, key](int v) { set(key, v); }, help);
        }
        // In the game, what only changes at the next start says so.
        std::string Next(const char* help) const { return std::string(help) + (inGame ? " From the next start." : ""); }

        std::vector<Section> All()
        {
            std::vector<Section> all;
            all.push_back({ "general", "General", "Language, button prompts and saves.", [this] {
                static const int kIds[] = { 0, 1, 3, 4, 5, 6 };
                return std::vector<Row>{
                    List("Language", { "Automatic (Windows)", "English", "Deutsch", "Fran\xC3\xA7" "ais", "Espa\xC3\xB1" "ol", "Italiano" },
                               [this] {
                                   for (int i = 0; i < 6; i++)
                                       if (kIds[i] == get("language"))
                                           return i;
                                   return 0;
                               },
                               [this](int v) { set("language", kIds[std::clamp(v, 0, 5)]); }, Next("Text and speech.")),
                    Choice("Button prompts", "button_prompts", { "Automatic", "A B X Y", "PlayStation", "Keyboard / mouse" },
                         inGame ? "The buttons the game shows, from its next start. Automatic follows what is connected." : "The buttons the game shows. Automatic follows what is connected when it starts."),
                    Tick("FPS counter", "show_fps", "Shows the frame rate while you play."),
                    Tick("Skip intro movies", "skip_intro", "Straight to the title screen at startup."),
                    Tick("Achievement pop-ups", "achievement_popups", "Shows a pop-up when you unlock an achievement."),
                    Tick("Back up saves at start", "save_backups", "Each start copies the saves and achievements; the last 10 are kept."),
                };
            } });
            all.push_back({ "customise", "Customise", "Rubi's colours and the film look.", [this] {
                return std::vector<Row>{
                    Choice("Rubi's outfit", "outfit_colour", { "Original", "Red", "Blue", "Black", "White", "Green", "Purple", "Pink" }, "Recolours her top and leather trousers."),
                    Choice("Rubi's hair", "hair_colour", { "Original", "Blonde", "Platinum", "Red", "Pink", "Blue", "Purple", "Green", "Brown" }, "Recolours her hair."),
                    Bar("Film grain", "film_grain", 0, 100, "%", "100% is the game's own."),
                    Tick("Motion blur", "motion_blur", "Off is also a little faster on slower graphics cards."),
                    Tick("Depth of field", "depth_of_field", "Off is also a little faster on slower graphics cards."),
                    Tick("Camera shake", "camera_shake", "Including the shaky film effect that goes with it."),
                    Tick("Hide screen-edge frame", "hide_borders", "Takes away the dark frame at the edges of the screen."),
                };
            } });
            all.push_back({ "display", "Display", "Window, resolution, ultrawide and field of view.", [this] {
                return std::vector<Row>{
                    Tick("Fullscreen", "fullscreen", "Fills the screen. F11 does the same in the game."),
                    List("Resolution", { "720p (original)", "1440p", "2160p (4K)" }, [this] { return std::clamp(get("resolution_scale"), 1, 3) - 1; },
                               [this](int v) { set("resolution_scale", v + 1); }, Next("The game renders at this resolution.")),
                    Tick("Ultrawide", "widescreen", "Fills 21:9 and 32:9 screens with a wider view."),
                    Tick("HUD in the middle", "widescreen_hud", "Keeps the HUD 16:9 in the middle of an ultrawide screen."),
                    Bar("Field of view", "fov", 60, 130, "\xC2\xB0", "90 is the game's own."),
                    Tick("V-Sync", "vsync", "No tearing. Turn it off for G-Sync / FreeSync."),
                };
            } });
            all.push_back({ "graphics", "Graphics", "Anti-aliasing, scaling and the look of the picture.", [this] {
                return std::vector<Row>{
                    Choice("Anti-aliasing", "antialiasing", { "Off", "FXAA", "FXAA (extreme)", "SMAA (sharper)" }, "Smooths jagged edges. SMAA keeps the picture sharpest."),
                    Choice("Scaling", "filter", { "Bilinear", "AMD CAS (sharpen)", "AMD FSR (upscale)", "NVIDIA NIS (upscale)" }, "How the image is scaled to the window or screen."),
                    Bar("NIS sharpness", "sharpness", 0, 100, "%", "How much NVIDIA NIS sharpens. Only used with that scaling."),
                    Bar("Brightness", "brightness", -50, 50, "", "0 is the game's own."),
                    Bar("Contrast", "contrast", 50, 150, "%", "100% is the game's own."),
                    Bar("Gamma", "gamma", 50, 200, "%", "100% is the game's own."),
                    Bar("Colour", "saturation", 0, 200, "%", "100% is the game's own. 0% is black and white."),
                    Tick("16x texture filtering", "anisotropic_filtering", "Sharper floors and walls seen at an angle."),
                };
            } });
            all.push_back({ "performance", "Performance", "Frame rate, videos and shader loading.", [this] {
                static const int kRates[] = { 30, 40, 60, 120, 144, 165, 240, 360, 0 };
                auto index = [this] {
                    for (int i = 0; i < 9 && !customFps; i++)
                        if (kRates[i] == get("fps"))
                            return i;
                    return 9;
                };
                std::vector<Row> rows;
                rows.push_back(List("Frame rate", { "30 (original)", "40 (handheld)", "60", "120", "144", "165", "240", "360", "Match monitor", "Custom" }, index,
                                          [this](int v) {
                                              customFps = v == 9;
                                              if (v < 9)
                                                  set("fps", kRates[v]);
                                          },
                                          "30 is the game's own. Higher rates keep game time correct."));
                if (index() == 9)
                    rows.push_back(Slide("Custom rate", 30, 360, " FPS", [this] { return std::clamp(get("fps"), 30, 360); }, [this](int v) { set("fps", v); }, "Any rate from 30 to 360."));
                rows.push_back(Tick("Videos at 30 FPS", "video_mode", "Avoids flicker in the game's videos."));
                rows.push_back(Tick("Cutscenes at 30 FPS", "cutscene_30fps", "In-game cutscenes as on the console, which keeps speech in sync."));
                rows.push_back(Tick("Shader cache", "shader_cache", "Less stutter after the first time."));
                rows.push_back(Tick("Don't wait for shaders", "async_shaders", "Less stutter; an object may appear a moment late instead."));
                rows.push_back(Tick("Build shaders first", "shader_preload", "Slower to start, smoother to play."));
                rows.push_back(Tick("Fast memory tracking", "fast_memory_tracking", "A little less work for the processor. Off is safer: textures or models may glitch."));
                rows.push_back(Tick("Low-CPU GPU wait", "gpu_wait", "The render thread sleeps while it waits for the graphics card."));
                return rows;
            } });
            all.push_back({ "controls", "Controls", "Controller, mouse and keyboard.", [this] {
                return std::vector<Row>{
                    Tick("Vibration", "vibration", "Controller rumble."),
                    Tick("Mouse aim", "mouse_aim", "Play with WASD and the mouse: the mouse turns the camera."),
                    Bar("Mouse sensitivity", "mouse_sensitivity", 1, 200, "", "How far the camera turns when the mouse moves."),
                    Tick("Invert mouse Y", "mouse_invert_y", "Moving the mouse up looks down."),
                    Tick("Native mouse look", "mouse_native", "The mouse turns the camera directly, with no stick dead zone."),
                    Tick("Direct mouse aim", "mouse_direct", "The same on turrets, in vehicles and in menus."),
                    Button("Key bindings", "Change", keyBindings, "Which key or mouse button does what."),
                };
            } });
            return all;
        }
    };
}

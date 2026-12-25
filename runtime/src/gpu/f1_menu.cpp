#include "gpu/f1_menu.h"
#include "../../menu/menu.h"
#include "../../menu/bindings.h"
#include "../../menu/pages.h"
#include "achievements.h"
#include "input.h"
#include "music.h"
#include "options.h"
#include "wet_version.h"
#include "third_party/imgui/imgui.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "stb_image.h"

#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX   // no min / max macros
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace wet::f1
{
    // A picture or a font from this exe (menu/menu.rc).
    std::pair<const uint8_t*, size_t> Resource(const std::string& name)
    {
#ifdef _WIN32
        std::wstring id;
        for (char c : name)
            id += c == '-' ? L'_' : wchar_t(c >= 'a' && c <= 'z' ? c - 32 : c);
        HMODULE self = GetModuleHandleW(nullptr);
        HRSRC r = FindResourceW(self, id.c_str(), MAKEINTRESOURCEW(10));   // RT_RCDATA
        HGLOBAL g = r ? LoadResource(self, r) : nullptr;
        if (const void* p = g ? LockResource(g) : nullptr)
            return { static_cast<const uint8_t*>(p), SizeofResource(self, r) };
#endif
        return { nullptr, 0 };
    }

    namespace
    {
        Host s_game;

        // ---- Fonts: each at a few sizes, so letters stay sharp from 720p to 4K ----
        constexpr int kSizes[] = { 20, 30, 44, 62 };
        struct Face { ImFont* at[4] = {}; float tall = 1.2f; };   // tall: a line's height for a size of 1
        Face s_faces[3];

        // A font's line height from its tables: Dear ImGui sizes letters by that, the menu by the em.
        float LineHeight(const uint8_t* p, size_t n)
        {
            auto u16 = [&](size_t o) { return o + 2 <= n ? uint32_t(p[o] << 8 | p[o + 1]) : 0u; };
            auto u32 = [&](size_t o) { return size_t(u16(o)) << 16 | u16(o + 2); };
            size_t head = 0, hhea = 0;
            for (uint32_t i = 0; i < u16(4); i++)
            {
                const size_t t = 12 + size_t(i) * 16;
                if (t + 16 > n)
                    break;
                if (!std::memcmp(p + t, "head", 4))
                    head = u32(t + 8);
                else if (!std::memcmp(p + t, "hhea", 4))
                    hhea = u32(t + 8);
            }
            const uint32_t em = head ? u16(head + 18) : 0;
            return hhea && em ? float(int16_t(u16(hhea + 4)) - int16_t(u16(hhea + 6))) / float(em) : 1.2f;
        }

        // ---- Pictures ----
        struct Level { void* texture = nullptr; };
        struct Art { int w = 0, h = 0; std::vector<uint8_t> rgba; Level levels[3]; };
        std::map<std::string, Art> s_art;

        Art& Get(const std::string& name)
        {
            auto it = s_art.find(name);
            if (it != s_art.end())
                return it->second;
            Art a;
            int n = 0;
            if (auto [p, size] = Resource("art-" + name); p)
                if (stbi_uc* px = stbi_load_from_memory(p, int(size), &a.w, &a.h, &n, 4))
                {
                    a.rgba.assign(px, px + size_t(a.w) * size_t(a.h) * 4);
                    stbi_image_free(px);
                }
            return s_art.emplace(name, std::move(a)).first->second;
        }
        // Half the size, each pixel weighed by how solid it is.
        std::vector<uint8_t> Half(const std::vector<uint8_t>& from, int w, int h)
        {
            const int hw = std::max(1, w / 2), hh = std::max(1, h / 2);
            std::vector<uint8_t> out(size_t(hw) * size_t(hh) * 4);
            for (int y = 0; y < hh; y++)
                for (int x = 0; x < hw; x++)
                {
                    uint32_t c[3] = {}, a = 0;
                    for (int k = 0; k < 4; k++)
                    {
                        const uint8_t* p = &from[(size_t(std::min(y * 2 + k / 2, h - 1)) * size_t(w) + size_t(std::min(x * 2 + k % 2, w - 1))) * 4];
                        for (int i = 0; i < 3; i++)
                            c[i] += uint32_t(p[i]) * p[3];
                        a += p[3];
                    }
                    uint8_t* q = &out[(size_t(y) * size_t(hw) + size_t(x)) * 4];
                    for (int i = 0; i < 3; i++)
                        q[i] = a ? uint8_t(c[i] / a) : 0;
                    q[3] = uint8_t((a + 2) / 4);
                }
            return out;
        }
        // See-through pixels take their neighbours' colour, or edges get a dark rim when smoothed.
        void Bleed(std::vector<uint8_t>& px, int w, int h)
        {
            const std::vector<uint8_t> from = px;
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                {
                    uint8_t* q = &px[(size_t(y) * size_t(w) + size_t(x)) * 4];
                    if (q[3])
                        continue;
                    uint32_t c[3] = {}, n = 0;
                    for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); j++)
                        for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); i++)
                            if (const uint8_t* p = &from[(size_t(j) * size_t(w) + size_t(i)) * 4]; p[3])
                                c[0] += p[0], c[1] += p[1], c[2] += p[2], n++;
                    if (n)
                        q[0] = uint8_t(c[0] / n), q[1] = uint8_t(c[1] / n), q[2] = uint8_t(c[2] / n);
                }
        }
        void* Texture(Art& a, float shrink)   // shrink: the picture's pixels to each one on the screen
        {
            const int level = shrink >= 3.4f ? 2 : shrink >= 1.7f ? 1 : 0;
            Level& l = a.levels[level];
            if (!l.texture && a.w && s_game.texture)
            {
                std::vector<uint8_t> px = a.rgba;
                int w = a.w, h = a.h;
                for (int i = 0; i < level; i++)
                    px = Half(px, w, h), w = std::max(1, w / 2), h = std::max(1, h / 2);
                Bleed(px, w, h);
                l.texture = s_game.texture(w, h, px.data());
            }
            return l.texture;
        }

        class ImGuiCanvas final : public menu::Canvas
        {
        public:
            ImGuiCanvas(ImDrawList* draw, ImVec2 size) : draw_(draw)
            {
                scale_ = std::min(size.x / 1920.0f, size.y / 1080.0f);
                ox_ = std::floor((size.x - 1920 * scale_) * 0.5f), oy_ = std::floor((size.y - 1080 * scale_) * 0.5f);
            }
            float UnitX(float x) const { return (x - ox_) / scale_; }
            float UnitY(float y) const { return (y - oy_) / scale_; }

            bool Size(const char* picture, float& w, float& h) override
            {
                const Art& a = Get(picture);
                w = float(a.w) * 0.5f, h = float(a.h) * 0.5f;
                return a.w > 0;
            }
            void Picture(const char* picture, float x, float y, float w, float h, menu::Col tint, float u0, float v0, float u1, float v1) override
            {
                Art& a = Get(picture);
                if (!a.w || w <= 0 || h <= 0)
                    return;
                const float shrink = std::max(std::fabs(u1 - u0) * float(a.w) / (w * scale_), std::fabs(v1 - v0) * float(a.h) / (h * scale_));
                if (void* t = Texture(a, shrink))
                    draw_->AddImage(reinterpret_cast<ImTextureID>(t), P(x, y), P(x + w, y + h), ImVec2(u0, v0), ImVec2(u1, v1), C(tint));
            }
            void Icon(const void* icon, float x, float y, float w, float h, menu::Col tint) override
            {
                draw_->AddImage(reinterpret_cast<ImTextureID>(const_cast<void*>(icon)), P(x, y), P(x + w, y + h), ImVec2(0, 0), ImVec2(1, 1), C(tint));
            }
            void Rect(float x, float y, float w, float h, menu::Col top, menu::Col bottom) override
            {
                const ImVec2 a = P(x, y);
                ImVec2 b = P(x + w, y + h);
                b.x = std::max(b.x, a.x + 1), b.y = std::max(b.y, a.y + 1);   // thin lines keep a whole pixel
                draw_->AddRectFilledMultiColor(a, b, C(top), C(top), C(bottom), C(bottom));
            }
            float Width(menu::Font font, float size, const std::string& text) override
            {
                float high = 0;
                ImFont* f = Pick(font, size * scale_, text, high);
                return f->CalcTextSizeA(high, FLT_MAX, 0, text.c_str(), text.c_str() + text.size()).x / scale_;
            }
            float Text(menu::Font font, float size, float x, float y, const std::string& text, menu::Col col, menu::Align align, float lean) override
            {
                float high = 0;
                ImFont* f = Pick(font, size * scale_, text, high);
                const char* end = text.c_str() + text.size();
                const float wide = f->CalcTextSizeA(high, FLT_MAX, 0, text.c_str(), end).x;
                float px = ox_ + x * scale_;
                const float mid = oy_ + y * scale_;
                if (align != menu::Align::Left)
                    px -= wide * (align == menu::Align::Centre ? 0.5f : 1.0f);
                const int first = draw_->VtxBuffer.Size;
                draw_->AddText(f, high, ImVec2(px, std::floor(mid - high * 0.5f + 0.5f)), C(col), text.c_str(), end);
                if (lean != 0)
                    for (int i = first; i < draw_->VtxBuffer.Size; i++)
                        draw_->VtxBuffer[i].pos.x += lean * (mid - draw_->VtxBuffer[i].pos.y);
                return wide / scale_;
            }
            void Clip(float x, float y, float w, float h) override { draw_->PushClipRect(P(x, y), P(x + w, y + h), true); }
            void Unclip() override { draw_->PopClipRect(); }

        private:
            ImDrawList* draw_;
            float scale_ = 1, ox_ = 0, oy_ = 0;

            ImVec2 P(float x, float y) const { return ImVec2(std::floor(ox_ + x * scale_ + 0.5f), std::floor(oy_ + y * scale_ + 0.5f)); }
            static ImU32 C(menu::Col c) { return IM_COL32(c >> 16 & 255, c >> 8 & 255, c & 255, c >> 24); }
            static ImFont* Pick(menu::Font font, float px, const std::string& text, float& high)
            {
                const Face* face = &s_faces[int(font)];
                if (!face->at[0])
                    face = &s_faces[0];
                ImFont* f = nullptr;
                for (int i = 0; i < 4 && face->at[i]; i++)
                    if (!f || float(kSizes[i - 1]) < px * 0.88f)
                        f = face->at[i];
                high = px * face->tall;
                // Names in other alphabets: Xenia's own font has Japanese.
                bool plain = f != nullptr;
                for (size_t i = 0; plain && i < text.size();)
                {
                    unsigned c = uint8_t(text[i++]);
                    if (c < 0x80)
                        continue;
                    for (c &= c >= 0xF0 ? 7 : c >= 0xE0 ? 15 : 31; i < text.size() && (uint8_t(text[i]) & 0xC0) == 0x80; i++)
                        c = c << 6 | (uint8_t(text[i]) & 63);
                    plain = c < 0xFFFF && f->FindGlyphNoFallback(ImWchar(c)) != nullptr;
                }
                if (!plain)
                    f = ImGui::GetIO().Fonts->Fonts[0], high = px;
                return f;
            }
        };

        // ---- The options, by their names in wet.ini ----
        struct Option { const char* key; std::function<int()> get; std::function<void(int)> set; };
        void Picture() { s_game.applyPicture(); }
        const std::vector<Option>& Options()
        {
            namespace o = options;
            auto colour = [](int which) {
                return [which](int v) {
                    int c[4] = { o::Brightness(), o::Contrast(), o::Gamma(), o::Saturation() };
                    c[which] = v;
                    o::SetColour(c[0], c[1], c[2], c[3]);
                    Picture();
                };
            };
            static const std::vector<Option> all = {
                { "language", o::LanguageSetting, o::SetLanguage },
                { "button_prompts", o::ButtonPrompts, o::SetButtonPrompts },
                { "show_fps", o::ShowFps, o::SetShowFps },
                { "skip_intro", o::SkipIntro, o::SetSkipIntro },
                { "achievement_popups", o::AchievementPopups, o::SetAchievementPopups },
                { "save_backups", o::SaveBackups, o::SetSaveBackups },
                { "fullscreen", [] { return int(s_game.fullscreen()); }, [](int v) { s_game.setFullscreen(v != 0); o::SetFullscreen(v != 0); } },
                { "resolution_scale", o::ResolutionScale, o::SetResolutionScale },
                { "widescreen", o::Widescreen, o::SetWidescreen },
                { "widescreen_hud", o::WidescreenHud, o::SetWidescreenHud },
                { "fov", o::Fov, o::SetFov },
                { "vsync", o::Vsync, o::SetVsync },
                { "antialiasing", o::Antialiasing, [](int v) { o::SetAntialiasing(v); Picture(); } },
                { "filter", o::Filter, [](int v) { o::SetFilter(v); Picture(); } },
                { "sharpness", o::Sharpness, [](int v) { o::SetSharpness(v); Picture(); } },
                { "brightness", o::Brightness, colour(0) },
                { "contrast", o::Contrast, colour(1) },
                { "gamma", o::Gamma, colour(2) },
                { "saturation", o::Saturation, colour(3) },
                { "anisotropic_filtering", o::AnisotropicFiltering, [](int v) { o::SetAnisotropicFiltering(v != 0); Picture(); } },
                { "fps", o::ConfiguredFps, o::SetFps },
                { "video_mode", o::VideoMode, o::SetVideoMode },
                { "shader_cache", o::ShaderCache, o::SetShaderCache },
                { "async_shaders", o::AsyncShaders, [](int v) { o::SetAsyncShaders(v != 0); Picture(); } },
                { "shader_preload", o::ShaderPreload, o::SetShaderPreload },
                { "fast_memory_tracking", o::AdaptiveWatch, o::SetAdaptiveWatchOption },
                { "vibration", o::Vibration, o::SetVibration },
                { "mouse_aim", o::MouseAim, o::SetMouseAim },
                { "mouse_sensitivity", o::MouseSensitivity, o::SetMouseSensitivity },
                { "mouse_invert_y", o::MouseInvertY, o::SetMouseInvertY },
                { "outfit_colour", o::OutfitColour, [](int v) { o::SetOutfitColour(v); s_game.recheckTextures(); } },
                { "hair_colour", o::HairColour, [](int v) { o::SetHairColour(v); s_game.recheckTextures(); } },
                { "film_grain", o::FilmGrain, [](int v) { o::SetFilmGrain(v); Picture(); } },
                { "motion_blur", o::MotionBlur, o::SetMotionBlur },
                { "depth_of_field", o::DepthOfField, o::SetDepthOfField },
                { "camera_shake", o::CameraShake, o::SetCameraShake },
                { "hide_borders", o::HideBorders, o::SetHideBorders },
                { "cutscene_30fps", o::CutsceneFps30, o::SetCutsceneFps30 },
                { "gpu_wait", o::GpuWait, o::SetGpuWait },
                { "mouse_native", o::MouseNative, o::SetMouseNative },
                { "mouse_direct", o::MouseDirect, o::SetMouseDirect },
            };
            return all;
        }

        // ---- The pages ----
        menu::Menu s_menu(true);
        menu::Pages s_pages;
        menu::Bindings s_bindings;

        std::vector<menu::Row> Achievements()
        {
            std::vector<menu::Row> rows;
            auto list = achievements::List();
            uint32_t got = 0, score = 0, total = 0;
            for (auto& a : list)
            {
                total += a.gamerscore;
                if (a.unlocked)
                    got++, score += a.gamerscore;
            }
            if (list.empty())
                rows.push_back(menu::Note("No achievements found in the game's files."));
            else
                rows.push_back(menu::Note(std::to_string(got) + " of " + std::to_string(list.size()) + " unlocked",
                                          std::to_string(score) + " of " + std::to_string(total) + " G"));
            for (auto& a : list)
            {
                const bool hide = !a.unlocked && a.secret;
                menu::Row r;
                r.kind = menu::Kind::Award;
                r.name = hide ? "Secret achievement" : a.name;
                r.sub = hide ? "Keep playing to find out." : a.unlocked ? a.description : a.lockedDescription;
                r.text = std::to_string(a.gamerscore) + " G";
                r.dim = !a.unlocked;
                r.icon = s_game.icon(a.imageId);
                if (a.unlocked && a.unlockTime)
                {
                    const std::time_t t = std::time_t(a.unlockTime);
                    char when[32] = {};
                    if (std::tm* tm = std::localtime(&t))
                        std::strftime(when, sizeof(when), "%Y-%m-%d     ", tm);
                    r.text = when + r.text;
                }
                rows.push_back(std::move(r));
            }
            return rows;
        }

        // Your own songs (music.cpp).
        std::vector<menu::Row> Music()
        {
            namespace o = options;
            const auto st = music::GetStatus();
            std::vector<menu::Row> rows{
                menu::List("Play your songs", { "Off", "With the game's music", "All the time" }, o::MusicMode,
                           [](int v) {
                               o::SetMusicMode(v);
                               if (v)
                                   music::Start();
                           },
                           "A new song each time the game's music starts, or one after another. Turn the game's own music down in its options."),
                menu::Slide("Volume", 0, 100, "%", o::MusicVolume, o::SetMusicVolume, "How loud your songs play."),
                menu::Check("Shuffle", o::MusicShuffle, [](int v) { o::SetMusicShuffle(v != 0); music::Rescan(); }, "Plays your songs in a random order."),
            };
            if (o::MusicMode())
            {
                rows.push_back(menu::Button("Song", "Next", music::Next, "Media keys work too: next, previous, play / pause."));
                rows.push_back(menu::Button("Song before", "Previous", music::Previous, "Media keys work too: next, previous, play / pause."));
                rows.push_back(menu::Button("Playing", st.paused ? "Play" : "Pause", music::TogglePause, "Media keys work too: next, previous, play / pause."));
            }
            rows.push_back(menu::Button("Music folder", "Open", [folder = st.folder] {
#ifdef _WIN32
                std::error_code ec;
                const std::filesystem::path path = std::filesystem::u8path(folder);
                std::filesystem::create_directories(path, ec);
                ShellExecuteW(nullptr, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
            }, "Put MP3, M4A, FLAC, WAV or WMA files in it. The launcher can choose another folder."));
            rows.push_back(menu::Button("New songs", "Look", music::Rescan, "Looks in the folder again."));
            if (o::MusicMode())
                rows.push_back(menu::Note(st.tracks == 0 ? "No songs yet: add some to the folder." : st.playing ? (st.paused ? "Paused: " : "Now playing: ") + st.title
                                                                                                             : "Waiting for the game's music.",
                                          st.tracks ? std::to_string(st.tracks) + " songs" : ""));
            return rows;
        }

        void Build()
        {
            namespace o = options;
            using menu::Row;
            s_menu.version = std::string(WET_VERSION).substr(0, std::string(WET_VERSION).find(' '));
            s_pages.inGame = true;
            s_pages.get = [](const char* key) {
                for (auto& option : Options())
                    if (!std::strcmp(option.key, key))
                        return option.get();
                return 0;
            };
            s_pages.set = [](const char* key, int v) {
                for (auto& option : Options())
                    if (!std::strcmp(option.key, key))
                        option.set(v);
            };
            s_pages.keyBindings = [] {
                s_menu.Open({ "key-bindings", "Key bindings", "Which key or mouse button does what.", [] { return s_bindings.Rows(); } });
            };
            s_bindings.key = o::KeyBinding;
            s_bindings.setKey = o::SetKeyBinding;
            s_bindings.mouse = o::MouseBinding;
            s_bindings.setMouse = o::SetMouseBinding;
#ifdef _WIN32
            s_bindings.down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
#else
            s_bindings.down = [](int) { return false; };
#endif
            s_menu.busy = [] { return s_bindings.Waiting(); };
            s_menu.sections = s_pages.All();
            auto& all = s_menu.sections;
            // What only the game knows, under the options.
            auto add = [&all](const std::string& id, std::function<void(std::vector<Row>&)> more) {
                for (auto& s : all)
                    if (s.id == id)
                        s.rows = [rows = s.rows, more] {
                            auto a = rows();
                            more(a);
                            return a;
                        };
            };
            add("display", [](std::vector<Row>& rows) {
                if (o::ResolutionScale() != o::RunningResolutionScale())
                    rows.push_back(menu::Note("Restart the game to change the resolution."));
            });
            add("graphics", [](std::vector<Row>& rows) {
                if (o::Filter() == 3 && s_game.nisUnsupported())
                    rows.push_back(menu::Note("NIS needs Direct3D 12: AMD FSR is used instead."));
            });
            add("performance", [](std::vector<Row>& rows) {
                const int running = o::Fps(), wanted = o::ConfiguredFps() ? o::ConfiguredFps() : o::MonitorRefreshRate();
                if (running != wanted)
                    rows.push_back(menu::Note("A video or cutscene is playing: " + std::to_string(running) + " FPS until it ends."));
            });
            add("controls", [](std::vector<Row>& rows) {
                const auto pads = ConnectedControllers();
                bool any = false;
                for (size_t i = 0; i < pads.size(); i++)
                    if (!pads[i].empty())
                        rows.push_back(menu::Note("Controller " + std::to_string(i + 1), pads[i])), any = true;
                if (!any)
                    rows.push_back(menu::Note("No controller connected."));
            });
            all.push_back({ "music", "Music", "Your own songs in place of the game's music.", Music });
            all.push_back({ "achievements", "Achievements", "What you have unlocked so far.", Achievements });

            s_menu.reset = [] {
                s_menu.Ask({ "Reset all options?",
                             { "Every option goes back to its default.", "Kept: key bindings, monitor, fullscreen, resolution, anti-aliasing and scaling." },
                             "Reset", [] {
                                 o::ResetDefaults();
                                 s_pages.customFps = false;
                                 s_game.applyPicture();
                                 s_game.recheckTextures();
                                 s_menu.notice = "The options are back to their defaults.";
                             }, true });
            };
            s_menu.handheld = [] {
                s_menu.Ask({ "Use the handheld preset?",
                             { "For handheld PCs (Ryzen Z1 Extreme and similar): 720p with AMD FSR, FXAA,", "40 FPS, V-Sync on, and shaders built before play. The resolution changes at the next start." },
                             "Apply", [] {
                                 o::ApplyHandheldPreset();
                                 s_pages.customFps = false;
                                 s_game.applyPicture();
                                 s_menu.notice = "Handheld settings are on. Restart the game for the resolution.";
                             } });
            };
            s_menu.quit = [] { s_menu.Ask({ "Quit to desktop?", { "Progress since the last checkpoint is lost." }, "Quit", s_game.quit, true }); };
            s_menu.close = [] { s_game.close(); };
        }

        // ---- Input ----
        double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
        uint16_t s_before = 0;
        int s_held = 0;              // the direction held: 1 up, 2 down, 3 left, 4 right
        double s_repeat = 0;
        bool s_usesPad = false;
        ImVec2 s_mouse(-1, -1);

        void FeedPad(const HostPadState& p, double now, menu::Input& in)
        {
            const uint16_t pressed = uint16_t(p.buttons & ~s_before);
            s_before = p.buttons;
            // The d-pad or the left stick; held, it repeats.
            constexpr int kDead = 16000;
            const bool tall = std::abs(int(p.ly)) >= std::abs(int(p.lx));
            int way = p.buttons & 1 ? 1 : p.buttons & 2 ? 2 : p.buttons & 4 ? 3 : p.buttons & 8 ? 4 : 0;
            if (!way && tall)
                way = p.ly > kDead ? 1 : p.ly < -kDead ? 2 : 0;
            else if (!way)
                way = p.lx < -kDead ? 3 : p.lx > kDead ? 4 : 0;
            if (way && (way != s_held || now >= s_repeat))
            {
                s_repeat = now + (way != s_held ? 0.38 : way > 2 ? 0.05 : 0.10);
                in.up |= way == 1, in.dn |= way == 2, in.left |= way == 3, in.right |= way == 4;
            }
            s_held = way;
            in.ok |= (pressed & 0x1000) != 0;
            in.back |= (pressed & 0x2000) != 0;
            in.prev |= (pressed & 0x0100) != 0;
            in.next |= (pressed & 0x0200) != 0;
            if (std::abs(int(p.ry)) > 9000)
                in.wheel += float(p.ry) / 32767.0f * 0.2f;
            if (pressed || way)
                s_usesPad = true;
        }
    }

    void LoadFonts(ImGuiIO& io)
    {
        static const ImWchar kRanges[] = { 0x0020, 0x00FF, 0x2013, 0x2026, 0 };
        const char* names[3] = { "font-body", "font-strong", "font-head" };
        for (int i = 0; i < 3; i++)
        {
            auto [data, size] = Resource(names[i]);
            if (!data)
                continue;
            s_faces[i].tall = LineHeight(data, size);
            for (int k = 0; k < 4; k++)
            {
                ImFontConfig cfg;
                cfg.FontDataOwnedByAtlas = false;
                cfg.OversampleH = 2;
                cfg.OversampleV = 1;
                s_faces[i].at[k] = io.Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(data), int(size), float(kSizes[k]) * s_faces[i].tall, &cfg, kRanges);
            }
        }
        if (ImFont* f = s_faces[0].at[1])
        {
            // The overlay scales a 10-pixel font up; these letters are finer. (FontSize is not
            // known until the font texture is built.)
            f->Scale = 13.0f / (float(kSizes[1]) * s_faces[0].tall);
            io.FontDefault = f;
        }
    }

    void SetUp(Host host)
    {
        s_game = std::move(host);
        Build();
    }

    void Go(int section, int row) { s_menu.Go(section, row); }

    void Opened(const HostPadState& pad)
    {
        s_before = pad.buttons;
        s_held = 0, s_repeat = Now() + 0.4;
        s_usesPad = pad.buttons != 0;
        s_mouse = ImGui::GetIO().MousePos;
        s_bindings.Stop();
        s_menu.Opened();
    }

    void Draw(ImGuiIO& io, const HostPadState& pad)
    {
        ImGuiCanvas canvas(ImGui::GetBackgroundDrawList(), io.DisplaySize);
        const double now = Now();
        s_bindings.Poll();

        menu::Input in;
        in.x = canvas.UnitX(io.MousePos.x), in.y = canvas.UnitY(io.MousePos.y);
        in.moved = io.MousePos.x != s_mouse.x || io.MousePos.y != s_mouse.y;
        s_mouse = io.MousePos;
        in.down = io.MouseDown[0];
        in.click = ImGui::IsMouseClicked(0);
        in.rightClick = ImGui::IsMouseClicked(1);
        in.wheel = io.MouseWheel;
        if (in.click)
            s_bindings.Stop();
        in.up = ImGui::IsKeyPressed(ImGuiKey_UpArrow), in.dn = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
        in.left = ImGui::IsKeyPressed(ImGuiKey_LeftArrow), in.right = ImGui::IsKeyPressed(ImGuiKey_RightArrow);
        in.ok = ImGui::IsKeyPressed(ImGuiKey_Enter, false);
        in.back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false);
        if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
        {
#ifdef _WIN32
            (GetAsyncKeyState(VK_SHIFT) & 0x8000 ? in.prev : in.next) = true;
#else
            in.next = true;
#endif
        }
        if (in.moved || in.click || in.up || in.dn || in.left || in.right || in.ok || in.back || in.next || in.prev)
            s_usesPad = false;
        FeedPad(pad, now, in);
        in.pad = s_usesPad;
        in.playstation = options::ButtonPrompts() == 2 || (options::ButtonPrompts() != 1 && PlayStationControllerConnected());
        s_menu.Draw(canvas, in, now);
    }
}

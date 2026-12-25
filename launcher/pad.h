// The launcher with a controller: D-pad or left stick moves, left / right change an
// option, A selects, B goes back, LB / RB change section, Start plays. Message boxes work too.
//
// Controllers are read through SDL, as in the game (PlayStation and others too), on a
// thread of their own; a timer on the window's thread turns presses into the keys the
// window already understands. Without SDL: XInput controllers only.
#pragma once

#include <windows.h>
#include <xinput.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <string>
#include <thread>

#if LAUNCHER_HAVE_SDL
#define SDL_MAIN_HANDLED
#include <SDL.h>
#endif

namespace launcher_pad
{
    // What differs between the launchers.
    struct Host
    {
        HWND window = nullptr;
        std::function<void(int)> section;       // go this many sections on
        std::function<void()> play, back;
        std::function<bool()> testing;          // the controller test is open: every button is being tried
        std::function<void(bool, bool)> changed;   // connected, PlayStation
    };
    inline Host s_host;

    enum : uint32_t { kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kA = 16, kB = 32, kLB = 64, kRB = 128, kStart = 256 };

    // ---- Reading the controllers ----
    inline std::atomic<uint32_t> s_buttons{ 0 };
    inline std::atomic<bool> s_connected{ false }, s_playstation{ false }, s_stop{ false };
    inline std::thread s_thread;

    // A stick pushed most of the way, one direction at a time. y: down is positive.
    inline uint32_t Stick(int x, int y)
    {
        constexpr int kReach = 17000;
        if (std::max(std::abs(x), std::abs(y)) < kReach)
            return 0;
        return std::abs(x) > std::abs(y) ? (x < 0 ? kLeft : kRight) : (y < 0 ? kUp : kDown);
    }

    inline void ReadXInput()
    {
        typedef DWORD(WINAPI * GetState)(DWORD, XINPUT_STATE*);
        GetState get = nullptr;
        for (const wchar_t* name : { L"xinput1_4.dll", L"xinput9_1_0.dll" })
            if (HMODULE x = get ? nullptr : LoadLibraryW(name))
                get = reinterpret_cast<GetState>(reinterpret_cast<void*>(GetProcAddress(x, "XInputGetState")));
        for (int wait[4] = {}; get && !s_stop; Sleep(8))
        {
            uint32_t all = 0;
            bool any = false;
            for (DWORD i = 0; i < 4; i++)
            {
                if (wait[i] > 0 && wait[i]--)   // asking for a missing controller is slow: once a second
                    continue;
                XINPUT_STATE st{};
                if (get(i, &st) != ERROR_SUCCESS)
                {
                    wait[i] = 125;
                    continue;
                }
                any = true;
                static const struct { WORD from; uint32_t to; } kMap[] = {
                    { XINPUT_GAMEPAD_DPAD_UP, kUp }, { XINPUT_GAMEPAD_DPAD_DOWN, kDown }, { XINPUT_GAMEPAD_DPAD_LEFT, kLeft },
                    { XINPUT_GAMEPAD_DPAD_RIGHT, kRight }, { XINPUT_GAMEPAD_A, kA }, { XINPUT_GAMEPAD_B, kB },
                    { XINPUT_GAMEPAD_LEFT_SHOULDER, kLB }, { XINPUT_GAMEPAD_RIGHT_SHOULDER, kRB }, { XINPUT_GAMEPAD_START, kStart } };
                for (auto& m : kMap)
                    if (st.Gamepad.wButtons & m.from)
                        all |= m.to;
                all |= Stick(st.Gamepad.sThumbLX, -int(st.Gamepad.sThumbLY));
            }
            s_buttons = all;
            s_connected = any;
        }
    }

    inline void Read()
    {
#if LAUNCHER_HAVE_SDL
        SDL_SetMainReady();
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");   // SDL has no window here; Tick() checks ours
        SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
        if (SDL_Init(SDL_INIT_GAMECONTROLLER) == 0)
        {
            SDL_GameController* pads[8] = {};
            while (!s_stop)
            {
                SDL_Event e;
                while (SDL_PollEvent(&e))
                {
                    if (e.type == SDL_CONTROLLERDEVICEADDED)
                    {
                        SDL_GameController* c = SDL_GameControllerOpen(e.cdevice.which);
                        auto free = std::find(std::begin(pads), std::end(pads), nullptr);
                        if (c && free != std::end(pads) && std::find(std::begin(pads), std::end(pads), c) == std::end(pads))
                            *free = c;
                        else if (c)
                            SDL_GameControllerClose(c);   // one open too many
                    }
                    else if (e.type == SDL_CONTROLLERDEVICEREMOVED)
                        for (auto& c : pads)
                            if (c && c == SDL_GameControllerFromInstanceID(e.cdevice.which))
                            {
                                SDL_GameControllerClose(c);
                                c = nullptr;
                            }
                }
                // All of them together: Steam can show one controller as two.
                uint32_t all = 0;
                bool any = false, ps = false;
                for (auto* c : pads)
                {
                    if (!c)
                        continue;
                    static const struct { SDL_GameControllerButton from; uint32_t to; } kMap[] = {
                        { SDL_CONTROLLER_BUTTON_DPAD_UP, kUp }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, kDown },
                        { SDL_CONTROLLER_BUTTON_DPAD_LEFT, kLeft }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kRight },
                        { SDL_CONTROLLER_BUTTON_A, kA }, { SDL_CONTROLLER_BUTTON_B, kB },
                        { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kLB }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kRB },
                        { SDL_CONTROLLER_BUTTON_START, kStart } };
                    for (auto& m : kMap)
                        if (SDL_GameControllerGetButton(c, m.from))
                            all |= m.to;
                    all |= Stick(SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX), SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY));
                    const SDL_GameControllerType type = SDL_GameControllerGetType(c);
                    ps |= type == SDL_CONTROLLER_TYPE_PS3 || type == SDL_CONTROLLER_TYPE_PS4 || type == SDL_CONTROLLER_TYPE_PS5;
                    any = true;
                }
                s_buttons = all;
                s_playstation = ps;
                s_connected = any;
                SDL_Delay(8);
            }
            for (auto* c : pads)
                if (c)
                    SDL_GameControllerClose(c);
            SDL_Quit();
            return;
        }
#endif
        ReadXInput();
    }

    // ---- Keys ----
    // Steam can also turn the controller into arrow keys, Enter and Escape. Whichever
    // comes first counts; the same key from the other within this time is dropped.
    constexpr ULONGLONG kTwice = 120;   // ms
    constexpr LPARAM kOurs = 1 << 25;   // a bit of WM_KEYDOWN's lParam that Windows leaves alone
    inline ULONGLONG s_padKey[256] = {}, s_otherKey[256] = {};

    inline LRESULT CALLBACK KeyHook(int code, WPARAM remove, LPARAM lp)
    {
        MSG& m = *reinterpret_cast<MSG*>(lp);
        if (code == HC_ACTION && remove == PM_REMOVE && m.message == WM_KEYDOWN && m.wParam < 256)
        {
            const ULONGLONG now = GetTickCount64();
            if (m.lParam & kOurs)
                m.lParam &= ~kOurs;
            else if (s_padKey[m.wParam] && now - s_padKey[m.wParam] < kTwice)
                m.message = WM_NULL;
            else
                s_otherKey[m.wParam] = now;
        }
        return CallNextHookEx(nullptr, code, remove, lp);
    }
    inline bool Claim(WPARAM key)   // false: the keyboard (or Steam) has just done it
    {
        const ULONGLONG now = GetTickCount64();
        if (s_otherKey[key] && now - s_otherKey[key] < kTwice)
            return false;
        s_padKey[key] = now;
        return true;
    }
    inline void Key(HWND to, WPARAM key)
    {
        if (to)
            PostMessageW(to, WM_KEYDOWN, key, 1 | kOurs);
    }

    // ---- The smaller windows ----
    inline bool Is(HWND h, const wchar_t* cls)
    {
        wchar_t name[64] = {};
        return h && GetClassNameW(h, name, 64) && !lstrcmpiW(name, cls);
    }

    // ---- What a press does ----
    inline void Press(uint32_t button)
    {
        const WPARAM arrow = button == kUp ? VK_UP : button == kDown ? VK_DOWN : button == kLeft ? VK_LEFT : button == kRight ? VK_RIGHT : 0;
        const WPARAM key = arrow ? arrow : button == kA ? WPARAM(VK_RETURN) : button == kB ? WPARAM(VK_ESCAPE) : 0;
        if (key && !Claim(key))
            return;

        HWND focus = GetFocus();
        HWND window = focus ? GetAncestor(focus, GA_ROOT) : GetActiveWindow();
        GUITHREADINFO gui{};
        gui.cbSize = sizeof(gui);
        if (GetGUIThreadInfo(GetCurrentThreadId(), &gui) && (gui.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE)))
        {
            if (key)
                Key(gui.hwndMenuOwner ? gui.hwndMenuOwner : window, key);   // an open list
            return;
        }
        if (!window)
            return;

        if (window == s_host.window)
        {
            if (s_host.testing())
                return;   // (Tick closes it)
            if (button == kLB || button == kRB)
                s_host.section(button == kLB ? -1 : 1);
            else if (button == kStart)
                s_host.play();
            else
                Key(window, key);
            return;
        }
        if (Is(window, L"#32770"))   // a message box, or Windows' own file window
        {
            if (key)
                Key(focus ? focus : window, key);
            return;
        }
    }

    // Every 15 ms on the window's thread, also while a list or a message box is open.
    inline void CALLBACK Tick(HWND, UINT, UINT_PTR, DWORD)
    {
        static bool connected = false, playstation = false;
        if (connected != s_connected || playstation != s_playstation)
        {
            connected = s_connected, playstation = s_playstation;
            s_host.changed(connected, playstation);
        }

        static uint32_t before = ~0u;   // held since before the window opened: not a press
        static uint32_t repeating = 0;
        static ULONGLONG next = 0, backSince = 0;
        const uint32_t now = s_buttons;
        const ULONGLONG time = GetTickCount64();
        if (GetWindowThreadProcessId(GetForegroundWindow(), nullptr) != GetCurrentThreadId())
        {
            before = now, repeating = 0, backSince = 0;
            return;
        }

        // Back held for a second closes the controller test.
        if (now & kB)
        {
            if (!(before & kB))
                backSince = time;
            if (backSince && time - backSince > 1000 && s_host.testing())
            {
                backSince = 0;
                s_host.back();
            }
        }

        const uint32_t pressed = now & ~before;
        before = now;
        constexpr uint32_t kWays = kUp | kDown | kLeft | kRight;
        if (!(now & repeating))
            repeating = 0;
        for (uint32_t b = kUp; b <= kStart; b <<= 1)
            if (pressed & b)
            {
                if (b & kWays)
                    repeating = b, next = time + 400;
                Press(b);
                return;   // one at a time
            }
        if (repeating && time >= next)
        {
            next = time + 90;
            Press(repeating);
        }
    }

    inline HHOOK s_hook = nullptr;
    inline void Start(Host host)
    {
        s_host = std::move(host);
        s_hook = SetWindowsHookExW(WH_GETMESSAGE, KeyHook, nullptr, GetCurrentThreadId());
        s_thread = std::thread(Read);
        SetTimer(nullptr, 0, 15, Tick);
    }
    inline void Stop()
    {
        s_stop = true;
        if (s_thread.joinable())
            s_thread.join();
        if (s_hook)
            UnhookWindowsHookEx(s_hook);
        s_hook = nullptr;
    }
}

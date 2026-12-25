// The key bindings page, for the launcher and the in-game F1 menu.
#pragma once
#include "keybinds.h"
#include "menu.h"
#include <chrono>

namespace menu
{
    struct Bindings
    {
        std::function<std::string(int)> key;                 // an action's key(s), "NONE" for none
        std::function<void(int, const std::string&)> setKey;
        std::function<std::string(int)> mouse;               // what a mouse button presses
        std::function<void(int, const std::string&)> setMouse;
        std::function<bool(int)> down;                       // is that key (Windows' virtual-key code) held?

        // Waiting for a key: the menu stays still, and for a moment after, so that the key
        // that was just bound doesn't also do something in the menu.
        bool Waiting() const { return action_ >= 0 || Now() < quiet_; }
        void Stop() { action_ = -1; }

        // Often, while waiting: takes the first key that goes down (ones already held, like
        // the Enter that started this, don't count). True when it took one.
        bool Poll()
        {
            namespace kb = wet::keybinds;
            if (action_ < 0)
                return false;
            for (int k = 0; k < kb::kKeyCount; k++)
            {
                const bool now = down(kb::kKeys[k].vk);
                if (now && !held_[k])
                {
                    setKey(action_, kb::kKeys[k].name);
                    action_ = -1, quiet_ = Now() + 0.3;
                    return true;
                }
                held_[k] = now;
            }
            return false;
        }

        std::vector<Row> Rows()
        {
            namespace kb = wet::keybinds;
            std::vector<Row> rows;
            for (int i = 0; i < kb::kActionCount; i++)
            {
                const std::string keys = key(i);
                Row r = Button(kb::kActions[i].label, action_ == i ? "Press a key..." : keys.empty() || keys == "NONE" ? "None" : keys,
                               [this, i] {
                                   action_ = i;
                                   for (int k = 0; k < kb::kKeyCount; k++)
                                       held_[k] = down(kb::kKeys[k].vk);
                               },
                               "Select it, then press the key. A right click clears it.");
                r.clear = [this, i] { setKey(i, "NONE"); };
                rows.push_back(std::move(r));
            }
            std::vector<std::string> buttons;
            for (int c = 0; c < kb::kPadChoiceCount; c++)
                buttons.push_back(kb::kPadChoices[c].label);
            for (int b = 0; b < 5; b++)
                rows.push_back(List(std::string("Mouse: ") + kb::kMouseButtons[b].label, buttons,
                                    [this, b] {
                                        const std::string now = mouse(b);
                                        for (int c = 0; c < kb::kPadChoiceCount; c++)
                                            if (now == kb::kPadChoices[c].name)
                                                return c;
                                        return 0;
                                    },
                                    [this, b](int c) { setMouse(b, kb::kPadChoices[c].name); }, "The controller button this mouse button presses."));
            rows.push_back(Button("Keyboard and mouse", "Reset",
                                  [this] {
                                      for (int i = 0; i < kb::kActionCount; i++)
                                          setKey(i, kb::kActions[i].fallback);
                                      for (int b = 0; b < 5; b++)
                                          setMouse(b, kb::kMouseButtons[b].fallback);
                                  },
                                  "Puts every key and mouse button back to how it came."));
            return rows;
        }

    private:
        int action_ = -1;
        bool held_[wet::keybinds::kKeyCount] = {};
        double quiet_ = 0;
        static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    };
}

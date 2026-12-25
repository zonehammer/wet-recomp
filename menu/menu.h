// The settings menu, shared by the launcher's window and the in-game F1 menu: the same
// sections, rows, pictures and lettering, drawn through a Canvas that each side supplies
// (launcher/canvas.h paints into a bitmap, gpu/xenia_bridge.cpp uses Dear ImGui).
//
// Everything is laid out on a page of 1920 x 1080 units; the canvas scales it. What is
// particular to this game's look is in look.h, the pictures in art/, the fonts in fonts/.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace menu
{
    using Col = uint32_t;   // 0xAARRGGBB
    enum class Font { Body, Strong, Head };
    enum class Align { Left, Centre, Right };

    struct Canvas
    {
        virtual ~Canvas() = default;
        // A picture's own size in units (they are drawn at twice that); false: there is none.
        virtual bool Size(const char* picture, float& w, float& h) = 0;
        // The part u0, v0 - u1, v1 (0..1) of a picture, tinted.
        virtual void Picture(const char* picture, float x, float y, float w, float h, Col tint = 0xFFFFFFFF,
                             float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1) = 0;
        // An achievement's own picture.
        virtual void Icon(const void*, float, float, float, float, Col) {}
        virtual void Rect(float x, float y, float w, float h, Col top, Col bottom) = 0;
        // One line of UTF-8, its middle at y; returns its width. lean: how far it slants.
        virtual float Text(Font font, float size, float x, float y, const std::string& text, Col col,
                           Align align = Align::Left, float lean = 0) = 0;
        virtual float Width(Font font, float size, const std::string& text) = 0;
        virtual void Clip(float x, float y, float w, float h) = 0;
        virtual void Unclip() = 0;
    };

    inline Col Alpha(Col c, float a) { return (c & 0xFFFFFF) | (Col(std::clamp(a, 0.0f, 1.0f) * 255 + 0.5f) << 24); }

    // ---- What there is to show ----
    enum class Kind { List, Slide, Button, Note, Award };

    struct Row
    {
        Kind kind = Kind::Note;
        std::string name, help;
        std::vector<std::string> items;         // List
        int lo = 0, hi = 100;                   // Slide
        std::string unit;
        std::function<int()> get;
        std::function<void(int)> set;
        std::string text;                       // Button: its label; Note, Award: what stands at the right
        std::function<void()> press, clear;     // Button; clear: the right mouse button
        std::string sub;                        // Award: the second line
        const void* icon = nullptr;
        bool dim = false;
    };

    inline Row List(std::string name, std::vector<std::string> items, std::function<int()> get, std::function<void(int)> set, std::string help)
    {
        Row r;
        r.kind = Kind::List, r.name = std::move(name), r.items = std::move(items), r.get = std::move(get), r.set = std::move(set), r.help = std::move(help);
        return r;
    }
    inline Row Check(std::string name, std::function<int()> get, std::function<void(int)> set, std::string help)
    {
        return List(std::move(name), { "Off", "On" }, std::move(get), std::move(set), std::move(help));
    }
    inline Row Slide(std::string name, int lo, int hi, std::string unit, std::function<int()> get, std::function<void(int)> set, std::string help)
    {
        Row r;
        r.kind = Kind::Slide, r.name = std::move(name), r.lo = lo, r.hi = hi, r.unit = std::move(unit), r.get = std::move(get), r.set = std::move(set), r.help = std::move(help);
        return r;
    }
    inline Row Button(std::string name, std::string label, std::function<void()> press, std::string help)
    {
        Row r;
        r.kind = Kind::Button, r.name = std::move(name), r.text = std::move(label), r.press = std::move(press), r.help = std::move(help);
        return r;
    }
    inline Row Note(std::string name, std::string right = {})
    {
        Row r;
        r.name = std::move(name), r.text = std::move(right);
        return r;
    }

    struct Section
    {
        std::string id, name, help;   // id: its title's picture, "t-<id>"
        std::function<std::vector<Row>()> rows;
    };

    // A question over the menu.
    struct Question
    {
        std::string title;
        std::vector<std::string> lines;
        std::string yes;
        std::function<void()> act;
        bool careful = false;   // starts on Cancel
    };

    // What the player did since the last time the menu was drawn.
    struct Input
    {
        float x = -1, y = -1;               // the mouse, in units
        bool moved = false, down = false;   // held
        bool click = false, rightClick = false;
        float wheel = 0;
        bool up = false, dn = false, left = false, right = false, ok = false, back = false, prev = false, next = false;
        bool pad = false, playstation = false;   // which buttons the foot shows
    };
}

#include "look.h"

namespace menu
{
    class Menu
    {
    public:
        explicit Menu(bool inGame) : inGame_(inGame), g_(look::Geometry(inGame)) { area_ = inGame ? kTabs : kFoot, foot_ = inGame ? 0 : 1; }

        std::vector<Section> sections;
        std::string version, status;            // status: the launcher's line at the foot
        std::string notice;                     // shown in place of the help line until something else is picked
        bool canPlay = true;
        std::function<void()> handheld, play, reset, quit, close;
        std::function<bool()> busy;             // waiting for a key to bind: the menu keeps still

        void Ask(Question q) { question_ = std::move(q), asking_ = true, answer_ = question_.careful ? 1 : 0; }
        // A page of its own over the section (key bindings).
        void Open(Section page) { page_ = std::move(page), paged_ = true, back_ = { row_, scroll_ }, row_ = 0, scroll_ = 0, area_ = kRows, list_ = -1; }
        void ClosePage()
        {
            if (paged_)
                paged_ = false, row_ = back_.first, scroll_ = back_.second, area_ = kRows, list_ = -1;
        }
        bool Paged() const { return paged_; }
        int section() const { return section_; }
        void Go(int section, int row = -1)
        {
            section_ = std::clamp(section, 0, int(sections.size()) - 1), paged_ = false, list_ = -1, scroll_ = 0, row_ = std::max(row, 0);
            area_ = row >= 0 ? kRows : kTabs;
            notice.clear();
        }
        bool Asking() const { return asking_; }
        void Opened()   // F1 has just been pressed
        {
            asking_ = false, list_ = -1, drag_ = -1, paged_ = false, scroll_ = 0, row_ = 0, area_ = kTabs;
            notice.clear();
        }

        void Draw(Canvas& c, Input in, double time)
        {
            if (sections.empty())
                return;
            section_ = std::clamp(section_, 0, int(sections.size()) - 1);
            const bool still = busy && busy();
            if (still)
                in.up = in.dn = in.left = in.right = in.ok = in.back = in.prev = in.next = in.click = in.rightClick = in.moved = false, in.wheel = 0;
            rows_ = (paged_ ? page_ : sections[size_t(section_)]).rows();
            Measure();
            // One thing at a time takes the input: a question, an open list, the page.
            if (asking_)
                AskInput(in);
            else if (list_ >= 0)
                ListInput(in);
            else
                PageInput(in, time);
            if (sections.empty())
                return;
            rows_ = (paged_ ? page_ : sections[size_t(section_)]).rows();   // what it changed shows at once
            Measure();
            Paint(c, in);
        }

    private:
        enum Area { kTabs, kRows, kFoot };
        struct Box
        {
            float x, y, w, h;
            bool Has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
        };

        bool inGame_;
        look::Geo g_;
        std::vector<Row> rows_;
        Section page_;
        bool paged_ = false;
        std::pair<int, float> back_{ 0, 0.0f };
        int section_ = 0, row_ = 0, foot_ = 0;
        Area area_, from_ = kTabs;
        float scroll_ = 0;
        int drag_ = -1;                 // the slider held by the mouse
        int list_ = -1, pick_ = 0, listTop_ = 0;
        Question question_;
        bool asking_ = false;
        int answer_ = 0;
        double lastStep_ = -1;
        int steps_ = 0;
        float rowH_ = 0, top_ = 0, all_ = 0;

        // ---- Where things are ----
        static bool Stops(const Row& r) { return r.kind != Kind::Note; }
        static bool Toggle(const Row& r) { return r.items.size() <= 2; }
        static float Tall(const Row& r) { return r.kind == Kind::Award ? 1.45f : 1.0f; }
        void Measure()
        {
            float n = 0;
            for (auto& r : rows_)
                n += Tall(r);
            const float inside = g_.ph - 2 * look::kPad;
            rowH_ = n <= 8 ? g_.rh : std::max(inside / n, g_.rh * 0.80f);
            top_ = n <= 8 ? g_.py + (g_.ph - 8 * g_.rh) * 0.5f : g_.py + look::kPad;
            all_ = std::max(0.0f, n * rowH_ - inside);
            if (n <= 8)
                all_ = 0;
            scroll_ = std::clamp(scroll_, 0.0f, all_);
            row_ = std::clamp(row_, 0, std::max(0, int(rows_.size()) - 1));
            if (area_ == kRows && !rows_.empty() && !Stops(rows_[size_t(row_)]))
                for (int i = 0; i < int(rows_.size()); i++)
                    if (Stops(rows_[size_t(i)]))
                    {
                        row_ = i;
                        break;
                    }
        }
        float RowTop(int i) const
        {
            float y = top_ - scroll_;
            for (int k = 0; k < i; k++)
                y += Tall(rows_[size_t(k)]) * rowH_;
            return y;
        }
        void KeepInView()
        {
            const float lo = g_.py + look::kPad, hi = g_.py + g_.ph - look::kPad, y = RowTop(row_), b = y + Tall(rows_[size_t(row_)]) * rowH_;
            if (y < lo)
                scroll_ -= lo - y;
            else if (b > hi)
                scroll_ += b - hi;
            scroll_ = std::clamp(scroll_, 0.0f, all_);
        }
        int RowAt(float x, float y) const
        {
            if (x < g_.L - 30 || x > g_.R + 24 || y < g_.py + 4 || y > g_.py + g_.ph - 4)
                return -1;
            for (int i = 0; i < int(rows_.size()); i++)
                if (float t = RowTop(i); y >= t && y < t + Tall(rows_[size_t(i)]) * rowH_)
                    return i;
            return -1;
        }
        Box Tab(int i) const { return { g_.tabX - 34, g_.tabY + (float(i) - 0.5f) * g_.tabP, g_.tabW, g_.tabP }; }
        int Feet() const { return inGame_ ? 3 : 2; }
        Box Foot(int i) const
        {
            const look::Button& b = g_.foot[size_t(i)];
            return { b.x, b.y - b.h * 0.5f, b.w, b.h };
        }
        Box Close() const { return { g_.closeX - 24, g_.closeY - 24, 48, 48 }; }

        // ---- Changing things ----
        void Set(Row& r, int v)
        {
            notice.clear();
            if (r.set && r.get && v != r.get())
                r.set(v);
        }
        void Step(Row& r, int way, double time)
        {
            if (r.kind == Kind::List && !r.items.empty())
            {
                const int n = int(r.items.size());
                Set(r, (std::clamp(r.get(), 0, n - 1) + way + n) % n);
            }
            else if (r.kind == Kind::Slide)
            {
                steps_ = time - lastStep_ < 0.2 ? steps_ + 1 : 0;   // held: one at a time, then faster
                lastStep_ = time;
                Set(r, std::clamp(r.get() + way * (steps_ < 6 ? 1 : std::max(1, (r.hi - r.lo) / 40)), r.lo, r.hi));
            }
        }
        void Press(int i)
        {
            Row& r = rows_[size_t(i)];
            if (r.kind == Kind::Button && r.press)
            {
                notice.clear();
                auto act = r.press;   // it can change the rows
                act();
            }
            else if (r.kind == Kind::List && Toggle(r))
                Step(r, 1, 0);
            else if (r.kind == Kind::List)
                list_ = i, pick_ = std::clamp(r.get(), 0, int(r.items.size()) - 1), listTop_ = std::max(0, pick_ - kShown + 2);
        }
        void PressFoot(int i)
        {
            auto act = inGame_ ? (i == 0 ? reset : i == 1 ? handheld : quit) : (i == 0 ? handheld : canPlay ? play : nullptr);
            if (act)
                act();
        }
        void Section_(int i)
        {
            Go((i + int(sections.size())) % int(sections.size()));
        }

        void PageInput(const Input& in, double time)
        {
            const int n = int(rows_.size());
            // The mouse.
            if (drag_ >= 0)
            {
                if (!in.down || drag_ >= n)
                    drag_ = -1;
                else
                {
                    Row& r = rows_[size_t(drag_)];
                    Set(r, r.lo + int(std::lround(look::SliderAt(g_, in.x) * float(r.hi - r.lo))));
                    return;
                }
            }
            if (in.moved || in.click)
            {
                const int r = RowAt(in.x, in.y);
                if (r >= 0 && Stops(rows_[size_t(r)]))
                    area_ = kRows, row_ = r;
                else
                    for (int i = 0; i < Feet(); i++)
                        if (Foot(i).Has(in.x, in.y))
                            area_ = kFoot, foot_ = i;
            }
            if (in.wheel != 0)
                scroll_ = std::clamp(scroll_ - in.wheel * rowH_, 0.0f, all_);
            if (in.click)
            {
                if (inGame_ && Close().Has(in.x, in.y))
                {
                    if (close)
                        close();
                    return;
                }
                for (int i = 0; i < int(sections.size()); i++)
                    if (Tab(i).Has(in.x, in.y))
                    {
                        Go(i);
                        return;
                    }
                for (int i = 0; i < Feet(); i++)
                    if (Foot(i).Has(in.x, in.y))
                    {
                        PressFoot(i);
                        return;
                    }
                if (int i = RowAt(in.x, in.y); i >= 0)
                {
                    Row& r = rows_[size_t(i)];
                    if (r.kind == Kind::Slide)
                    {
                        if (in.x > g_.vL - 40)
                            drag_ = i, Set(r, r.lo + int(std::lround(look::SliderAt(g_, in.x) * float(r.hi - r.lo))));
                    }
                    else if (r.kind == Kind::List && in.x > g_.vL - 24 && in.x < g_.vL + 50)
                        Step(r, -1, time);
                    else if (r.kind == Kind::List && in.x > g_.R - 50)
                        Step(r, 1, time);
                    else
                        Press(i);
                    return;
                }
            }
            if (in.rightClick)
                if (int i = RowAt(in.x, in.y); i >= 0 && rows_[size_t(i)].clear)
                {
                    rows_[size_t(i)].clear();
                    return;
                }

            // The controller or the keyboard.
            if (in.prev || in.next)
            {
                Section_(section_ + (in.next ? 1 : -1));
                return;
            }
            if (area_ == kTabs)
            {
                if (in.back)
                {
                    if (inGame_ && close)
                        close();
                }
                else if (in.right || in.ok)
                    EnterRows();
                else if (in.dn && section_ == int(sections.size()) - 1)
                    from_ = kTabs, area_ = kFoot, foot_ = 0;
                else if (in.dn)
                    Go(section_ + 1);
                else if (in.up && section_ > 0)
                    Go(section_ - 1);
            }
            else if (area_ == kRows)
            {
                if (in.back)
                {
                    if (paged_)
                        ClosePage();
                    else
                        area_ = kTabs;
                }
                else if (n == 0)
                    area_ = kTabs;
                else if (in.up || in.dn)
                {
                    int i = row_;
                    do
                        i += in.dn ? 1 : -1;
                    while (i >= 0 && i < n && !Stops(rows_[size_t(i)]));
                    if (i >= n)
                        from_ = kRows, area_ = kFoot, foot_ = 0;
                    else if (i >= 0)
                        row_ = i, KeepInView();
                    else
                        scroll_ = 0;
                    notice.clear();
                }
                else if (in.left || in.right)
                    Step(rows_[size_t(row_)], in.right ? 1 : -1, time);
                else if (in.ok)
                    Press(row_);
            }
            else
            {
                if (in.back)
                    area_ = kTabs;
                else if (in.up)
                {
                    area_ = from_;
                    if (area_ == kRows)
                        KeepInView();
                }
                else if (in.left || in.right)
                    foot_ = std::clamp(foot_ + (in.right ? 1 : -1), 0, Feet() - 1);
                else if (in.ok)
                    PressFoot(foot_);
            }
            if (paged_ && area_ == kTabs)
                ClosePage(), area_ = kTabs;
        }
        void EnterRows()
        {
            for (int i = 0; i < int(rows_.size()); i++)
                if (Stops(rows_[size_t(i)]))
                {
                    area_ = kRows, row_ = i;
                    KeepInView();
                    return;
                }
        }

        // ---- A list that is open ----
        static constexpr int kShown = 10;
        static constexpr float kItem = 46;
        Box ListBox() const
        {
            const int n = std::min(kShown, int(rows_[size_t(list_)].items.size()));
            const float h = float(n) * kItem + 24, mid = RowTop(list_) + rowH_ * 0.5f;
            return { g_.vL - 34, std::clamp(mid - h * 0.5f, 60.0f, 1040.0f - h), g_.R - g_.vL + 68, h };
        }
        void ListInput(const Input& in)
        {
            if (list_ >= int(rows_.size()) || rows_[size_t(list_)].kind != Kind::List)
            {
                list_ = -1;
                return;
            }
            Row& r = rows_[size_t(list_)];
            const int n = int(r.items.size());
            const Box b = ListBox();
            const int at = b.Has(in.x, in.y) && in.y > b.y + 12 ? listTop_ + int((in.y - b.y - 12) / kItem) : -1;
            const bool on = at >= 0 && at < std::min(n, listTop_ + kShown);
            if (in.moved && on)
                pick_ = at;
            if (in.wheel != 0)
                listTop_ = std::clamp(listTop_ - int(in.wheel > 0 ? 1 : -1), 0, std::max(0, n - kShown));
            if (in.up || in.dn)
            {
                pick_ = std::clamp(pick_ + (in.dn ? 1 : -1), 0, n - 1);
                listTop_ = std::clamp(listTop_, std::max(0, pick_ - kShown + 1), pick_);
            }
            if (in.ok || (in.click && on))
            {
                const int pick = in.ok ? pick_ : at;
                list_ = -1;
                Set(r, pick);
            }
            else if (in.back || in.click || in.rightClick)
                list_ = -1;
        }

        // ---- A question ----
        float AskHigh() const { return 230 + 38 * float(question_.lines.size()); }
        Box Answer(int i) const
        {
            const float bottom = 540 + AskHigh() * 0.5f;
            return { i == 0 ? 960.0f - 220 : 960.0f + 20, bottom - 84, 200, 48 };
        }
        void AskInput(const Input& in)
        {
            int pressed = -1;
            for (int i = 0; i < 2; i++)
                if (Answer(i).Has(in.x, in.y))
                {
                    if (in.moved)
                        answer_ = i;
                    if (in.click)
                        pressed = i;
                }
            if (in.left || in.right)
                answer_ = in.right ? 1 : 0;
            if (in.ok)
                pressed = answer_;
            if (in.back)
                pressed = 1;
            if (pressed < 0)
                return;
            asking_ = false;
            if (pressed == 0 && question_.act)
            {
                auto act = question_.act;
                act();
            }
        }

        // ---- Painting ----
        static float Fit(Canvas& c, Font f, float size, const std::string& t, float room)
        {
            const float w = c.Width(f, size, t);
            return w > room && w > 0 ? size * std::max(0.55f, room / w) : size;
        }
        static std::string Cut(Canvas& c, Font f, float size, std::string t, float room)   // still too long: "..."
        {
            if (c.Width(f, size, t) <= room)
                return t;
            while (!t.empty() && c.Width(f, size, t + "...") > room)
            {
                while (!t.empty() && (uint8_t(t.back()) & 0xC0) == 0x80)
                    t.pop_back();
                if (!t.empty())
                    t.pop_back();
            }
            return t + "...";
        }
        static void Line(Canvas& c, Font f, float size, float x, float y, const std::string& t, Col col, Align a, float room)
        {
            size = Fit(c, f, size, t, room);
            look::Letters(c, f, size, x, y, Cut(c, f, size, t, room), col, a);
        }

        void Paint(Canvas& c, const Input& in)
        {
            const Section& s = paged_ ? page_ : sections[size_t(section_)];
            look::Backdrop(c, g_, inGame_);
            look::Heading(c, g_, inGame_, s.id, s.name, version);
            for (int i = 0; i < int(sections.size()); i++)
                look::Tab(c, g_, inGame_, g_.tabY + float(i) * g_.tabP, sections[size_t(i)].name, i == section_,
                          (area_ == kTabs && i == section_) || (!asking_ && list_ < 0 && Tab(i).Has(in.x, in.y)));
            look::Panel(c, g_, inGame_);

            c.Clip(g_.px, g_.py + look::kPad * 0.6f, g_.pw, g_.ph - look::kPad * 1.2f);
            for (int i = 0; i < int(rows_.size()); i++)
            {
                const float h = Tall(rows_[size_t(i)]) * rowH_, y = RowTop(i);
                if (y + h > g_.py && y < g_.py + g_.ph)
                    PaintRow(c, rows_[size_t(i)], y, h, i, area_ == kRows && i == row_ && Stops(rows_[size_t(i)]));
            }
            c.Unclip();
            if (all_ > 0)   // how far down a long page is
            {
                const float t = g_.py + 40, h = g_.ph - 80, k = h * h / (h + all_), x = g_.R + 30;
                c.Rect(x, t, 3, h, Alpha(look::kDim, 0.25f), Alpha(look::kDim, 0.25f));
                c.Rect(x - 1, t + (h - k) * scroll_ / all_, 5, k, look::kValue, look::kValue);
            }

            const std::string* help = &s.help;
            if (area_ == kRows && row_ < int(rows_.size()) && !rows_[size_t(row_)].help.empty())
                help = &rows_[size_t(row_)].help;
            if (area_ == kFoot)
                help = &g_.foot[size_t(foot_)].help;
            if (!notice.empty())
                help = &notice;
            Line(c, Font::Body, g_.helpZ, g_.helpX, g_.helpY, *help, look::kHelp, Align::Centre, g_.helpW);

            look::FootLine(c, g_, inGame_);
            for (int i = 0; i < Feet(); i++)
            {
                const look::Button& b = g_.foot[size_t(i)];
                const bool lit = area_ == kFoot && foot_ == i && !asking_;
                if (!inGame_ && i == 1)
                    look::Play(c, b, lit, canPlay);
                else
                    look::BigButton(c, b.x, b.y, b.w, b.h, g_.footZ, b.text, lit);
            }
            if (inGame_)
                look::Prompts(c, g_, in.pad, in.playstation);
            else
                Line(c, Font::Body, g_.footZ - 2, g_.foot[0].x + g_.foot[0].w + 32, g_.foot[0].y, status, look::kDim, Align::Left, 1090);

            if (list_ >= 0 && list_ < int(rows_.size()))
                PaintList(c);
            if (asking_)
                PaintQuestion(c);
        }

        void PaintRow(Canvas& c, const Row& r, float top, float h, int i, bool lit)
        {
            const float y = top + h * 0.5f, z = g_.rowZ - (rowH_ < g_.rh - 4 ? 3 : 0), vc = (g_.vL + g_.R) * 0.5f;
            const Col ink = lit ? look::kHot : look::kInk;
            if (i && r.kind != Kind::Note)
                look::Between(c, g_, top);
            if (lit)
                look::Lit(c, g_, top, h);
            if (r.kind == Kind::Note || r.kind == Kind::Award)
            {
                float x = g_.L, room = g_.R - g_.L;
                if (r.icon)
                {
                    const float s = h - 12;
                    c.Icon(r.icon, x, top + 6, s, s, r.dim ? 0xFF5A5A5A : 0xFFFFFFFF);
                    x += s + 16, room -= s + 16;
                }
                if (!r.text.empty())
                {
                    const float w = c.Width(Font::Body, z - 4, r.text);
                    look::Letters(c, Font::Body, z - 4, g_.R, r.sub.empty() ? y : y - h * 0.20f, r.text, r.dim ? look::kDim : look::kValue, Align::Right);
                    room -= w + 20;
                }
                const Col name = r.kind == Kind::Note || (r.dim && !lit) ? look::kDim : ink;
                if (r.sub.empty())
                    Line(c, Font::Body, z, x, y, r.name, name, Align::Left, room);
                else
                {
                    Line(c, Font::Body, z - 1, x, y - h * 0.20f, r.name, name, Align::Left, room);
                    Line(c, Font::Body, z - 7, x, y + h * 0.22f, r.sub, look::kDim, Align::Left, g_.R - x);
                }
                return;
            }
            Line(c, Font::Body, z, g_.L, y, r.name, ink, Align::Left, g_.vL - g_.L - 40);
            if (r.kind == Kind::List && !r.items.empty())
            {
                const int v = std::clamp(r.get(), 0, int(r.items.size()) - 1);
                const bool off = v == 0 && r.items.size() == 2 && r.items[0] == "Off";
                Line(c, Font::Strong, z, vc, y, r.items[size_t(v)], off ? (lit ? look::kOffLit : look::kDim) : lit ? look::kHot : look::kValue,
                     Align::Centre, g_.R - g_.vL - 44);
                const Col a = lit ? look::kArrowLit : look::kArrow;
                c.Picture("arrow", g_.vL, y - 9, 12, 18, a);
                c.Picture("arrow", g_.R - 12, y - 9, 12, 18, a, 1, 0, 0, 1);
            }
            else if (r.kind == Kind::Slide)
            {
                const int v = r.get();
                look::Slider(c, g_, y, r.hi > r.lo ? std::clamp(float(v - r.lo) / float(r.hi - r.lo), 0.0f, 1.0f) : 0);
                look::Letters(c, Font::Strong, z, g_.R + 3, y, std::to_string(v) + r.unit, lit ? look::kHot : look::kValue, Align::Right);
            }
            else if (r.kind == Kind::Button)
                look::SmallButton(c, vc, y, std::min(46.0f, h - 8), z - 3, Cut(c, Font::Strong, z - 3, r.text, g_.R - g_.vL - 30), lit);
        }

        void PaintList(Canvas& c)
        {
            const Row& r = rows_[size_t(list_)];
            const Box b = ListBox();
            const int n = int(r.items.size()), shown = std::min(kShown, n);
            look::Popup(c, b.x, b.y, b.w, b.h);
            for (int k = 0; k < shown; k++)
            {
                const int i = listTop_ + k;
                const float top = b.y + 12 + float(k) * kItem;
                if (i == pick_)
                    look::LitIn(c, b.x + 8, top + 1, b.w - 16, kItem - 2);
                Line(c, Font::Body, g_.rowZ - 3, b.x + b.w * 0.5f, top + kItem * 0.5f, r.items[size_t(i)],
                     i == pick_ ? look::kHot : i == r.get() ? look::kValue : look::kInk, Align::Centre, b.w - 40);
            }
            if (n > shown)
            {
                const float t = b.y + 14, h = b.h - 28;
                c.Rect(b.x + b.w - 9, t + h * float(listTop_) / float(n), 4, h * float(shown) / float(n), look::kValue, look::kValue);
            }
        }

        void PaintQuestion(Canvas& c)
        {
            c.Rect(-2000, -2000, 6000, 6000, 0xA0000000, 0xA0000000);
            const float h = AskHigh(), w = 1040, x = 960 - w * 0.5f, y = 540 - h * 0.5f;
            look::Popup(c, x, y, w, h);
            look::Letters(c, Font::Head, 40, 960, y + 62, question_.title, look::kHot, Align::Centre);
            for (size_t i = 0; i < question_.lines.size(); i++)
                Line(c, Font::Body, 28, 960, y + 122 + 38 * float(i), question_.lines[i], look::kInk, Align::Centre, w - 80);
            const std::string label[2] = { question_.yes, "Cancel" };
            for (int i = 0; i < 2; i++)
            {
                const Box b = Answer(i);
                look::BigButton(c, b.x, b.y + b.h * 0.5f, b.w, b.h, 24, label[i], answer_ == i);
            }
        }
    };
}

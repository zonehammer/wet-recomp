// WET's look, grindhouse film: strips of film, worn poster ink over a katana, paper tickets, bullets.
// Included by menu.h. All positions are in the page's 1920 x 1080 units.
#pragma once

namespace menu::look
{
    constexpr Col kInk = 0xFFE6DAC2, kDim = 0xFF9D8F79, kHot = 0xFFFFFFFF, kValue = 0xFFE4B144, kOffLit = 0xFFE0C9BB, kHelp = 0xFFE0D2B8,
                  kArrow = 0xFF80622C, kArrowLit = 0xFFFFD772, kMustard = 0xFFE4B144, kPrint = 0xFF1D1006;
    constexpr float kPad = 14;   // the panel's rows keep this far from its frame

    struct Button { float x, y, w, h; std::string text, help; };
    struct Geo
    {
        float x, y, w, h;                       // F1: the window
        float cx, ty, k, blade, sy;             // the title and the katana under it
        float tabX, tabY, tabP, tabW;
        float px, py, pw, ph, rh, L, R, vL, rowZ;   // the panel, its rows; names from L, values from vL to R
        float helpX, helpY, helpZ, helpW;
        float footZ, lineY, closeX, closeY;
        std::vector<Button> foot;
    };

    inline Geo Geometry(bool inGame)
    {
        const std::string handheld = "720p with AMD FSR, FXAA, 40 FPS and V-Sync: for handheld PCs.";
        if (inGame)
            return { 250, 102, 1420, 876, 960, 186, 0.86f, 0.70f, 254, 306, 336, 62, 330,
                     652, 306, 982, 456, 55, 680, 1610, 1145, 28, 1145, 797, 25, 960, 22, 852, 1612, 174,
                     { { 290, 893, 200, 48, "Reset to defaults", "Puts the options back to how they came." },
                       { 504, 893, 200, 48, "Handheld preset", handheld },
                       { 718, 893, 200, 48, "Quit to desktop", "Progress since the last checkpoint is lost." } } };
        return { 0, 0, 1920, 1080, 755, 74, 1.04f, 0.755f, 156, 78, 300, 76, 360,
                 401, 246, 708, 620, 68, 451, 1059, 743, 32, 755, 904, 28, 1060, 27, 950, -100, -100,
                 { { 70, 1010, 250, 58, "Handheld preset", handheld }, { 1512, 1010, 340, 104, "Play", "Saves the settings and starts the game." } } };
    }

    inline void Mid(Canvas& c, const char* p, float cx, float cy, float k = 1, Col tint = 0xFFFFFFFF)
    {
        float w, h;
        if (c.Size(p, w, h))
            c.Picture(p, cx - w * k * 0.5f, cy - h * k * 0.5f, w * k, h * k, tint);
    }
    inline void Letters(Canvas& c, Font f, float z, float x, float y, const std::string& t, Col col, Align a = Align::Left)
    {
        c.Text(f, z, x + 1, y + 2, t, 0xC8000000, a);
        c.Text(f, z, x, y, t, col, a);
    }
    // Cut in nine: the corners keep their shape, the rest stretches. corner: in the picture's own units.
    inline void Nine(Canvas& c, const char* p, float x, float y, float w, float h, float corner, Col tint = 0xFFFFFFFF, float k = 1)
    {
        float pw, ph;
        if (!c.Size(p, pw, ph))
            return;
        const float cw = std::min(corner * k, w * 0.5f), ch = std::min(corner * k, h * 0.5f);
        const float X[4] = { x, x + cw, x + w - cw, x + w }, Y[4] = { y, y + ch, y + h - ch, y + h };
        const float U[4] = { 0, corner / pw, 1 - corner / pw, 1 }, V[4] = { 0, corner / ph, 1 - corner / ph, 1 };
        for (int j = 0; j < 3; j++)
            for (int i = 0; i < 3; i++)
                if (X[i + 1] > X[i] && Y[j + 1] > Y[j])
                    c.Picture(p, X[i], Y[j], X[i + 1] - X[i], Y[j + 1] - Y[j], tint, U[i], V[j], U[i + 1], V[j + 1]);
    }
    inline void Shade(Canvas& c, float x, float y, float w, float h, float alpha) { Nine(c, "shade", x - 32, y - 32, w + 64, h + 64, 60, Alpha(0, alpha)); }
    inline void Rule(Canvas& c, float x, float y, float w, float a) { c.Picture("line", x, y, w, 1.5f, Alpha(kMustard, a)); }
    inline void Edge(Canvas& c, float x, float y, float w, float h, Col col)
    {
        c.Rect(x, y, w, 1.5f, col, col), c.Rect(x, y + h - 1.5f, w, 1.5f, col, col);
        c.Rect(x, y, 1.5f, h, col, col), c.Rect(x + w - 1.5f, y, 1.5f, h, col, col);
    }

    inline void Backdrop(Canvas& c, const Geo& g, bool inGame)
    {
        if (!inGame)
        {
            c.Picture("back", 0, 0, 1920, 1080);
            return;
        }
        c.Rect(-4000, -4000, 10000, 10000, 0x70000000, 0x70000000);   // the game behind it, darkened
        Shade(c, g.x - 10, g.y, g.w + 20, g.h + 30, 0.9f);
        c.Picture("film-f", g.x, g.y, 1420, 876);
        c.Picture("plate", g.x + 11, g.y + 45, 1398, 786, 0xDBFFFFFF, 11 / 1420.0f, 45 / 876.0f, 1409 / 1420.0f, 831 / 876.0f);
    }
    inline void Heading(Canvas& c, const Geo& g, bool inGame, const std::string& id, const std::string& name, const std::string& version)
    {
        Mid(c, "katana", g.cx + 2, g.sy + 7, g.blade, 0x90000000);
        Mid(c, "katana", g.cx, g.sy, g.blade);
        float w, h;
        if (c.Size(("t-" + id).c_str(), w, h))
            Mid(c, ("t-" + id).c_str(), g.cx, g.ty, g.k);
        else
            Letters(c, Font::Head, 70 * g.k, g.cx, g.ty, name, kInk, Align::Centre);
        if (c.Size("logo", w, h))
            c.Picture("logo", inGame ? 272.0f : 44.0f, inGame ? 142.0f : 8.0f, w * (inGame ? 0.62f : 0.98f), h * (inGame ? 0.62f : 0.98f));
        Letters(c, Font::Body, inGame ? 20.0f : 25.0f, inGame ? 300.0f : 82.0f, inGame ? 231.0f : 146.0f, "Recompiled for PC", kDim);
        Letters(c, Font::Body, inGame ? 22.0f : 25.0f, inGame ? 1572.0f : 1850.0f, inGame ? 176.0f : 60.0f, version, inGame ? kDim : 0xFFC9BBA2, Align::Right);
        if (inGame)
            Letters(c, Font::Body, 36, g.closeX, g.closeY, "\xC3\x97", kMustard, Align::Centre);
    }
    inline void Tab(Canvas& c, const Geo& g, bool inGame, float y, const std::string& name, bool on, bool hot)
    {
        const float z = inGame ? 30.0f : 38.0f;
        if (on)
        {
            const float h = inGame ? 60.0f : 74.0f;
            c.Picture("band", g.tabX - (inGame ? 42.0f : 52.0f), y - h * 0.5f, inGame ? 372.0f : 440.0f, h, hot ? 0xFFFFFFFF : 0xFFD8D0CC);
        }
        c.Text(Font::Head, z, g.tabX + 1, y + 2, name, 0xC8000000, Align::Left, 0.123f);
        c.Text(Font::Head, z, g.tabX, y, name, on ? kHot : hot ? kValue : 0xFFD8CBB0, Align::Left, 0.123f);
    }
    inline void Panel(Canvas& c, const Geo& g, bool inGame)
    {
        if (inGame)
        {
            c.Rect(g.px, g.py, g.pw, g.ph, 0xB0050404, 0xB0050404);
            Edge(c, g.px, g.py, g.pw, g.ph, 0xFF8A642A);
            return;
        }
        Shade(c, 345, g.py + 14, 820, g.ph, 0.8f);
        c.Picture("film-l", 345, g.py, 820, 620);
    }
    inline void Between(Canvas& c, const Geo& g, float y) { c.Rect(g.L - 4, y - 0.75f, g.R - g.L + 8, 1.5f, Alpha(kMustard, 0.24f), Alpha(kMustard, 0.24f)); }
    inline void LitIn(Canvas& c, float x, float y, float w, float h) { c.Picture("row", x, y, w, h); }
    inline void Lit(Canvas& c, const Geo& g, float y, float h) { LitIn(c, g.L - 26, y + 1, g.R - g.L + 46, h - 2); }

    // The slider: a bullet and the red streak behind it.
    inline float SliderWide(const Geo& g) { return g.R - g.vL - 84; }
    inline float SliderAt(const Geo& g, float x) { return std::clamp((x - g.vL - 31) / (SliderWide(g) - 62), 0.0f, 1.0f); }
    inline void Slider(Canvas& c, const Geo& g, float y, float f)
    {
        const float w = SliderWide(g), bw = 62 + (w - 62) * f, seen = bw - 52;
        Nine(c, "groove", g.vL - 1.5f, y - 6.5f, w + 3, 13, 6.5f);
        if (f > 0.02f)
            c.Picture("streak", g.vL, y - 8, seen, 16, 0xFFFFFFFF, 6 / w, 0, std::min(1.0f, (6 + seen) / w), 1);
        c.Picture("bullet", g.vL + bw - 63, y - 8, 70.2f, 21.6f, 0x80000000);
        c.Picture("bullet", g.vL + bw - 64, y - 11, 70.2f, 21.6f);
    }
    // The tickets keep their punched ends.
    inline void Ticket(Canvas& c, const char* p, float x, float y, float w, float h)
    {
        float pw, ph;
        if (!c.Size(p, pw, ph))
            return;
        const float e = 24 * h / ph, u = 24 / pw;
        c.Picture(p, x, y, e, h, 0xFFFFFFFF, 0, 0, u, 1);
        c.Picture(p, x + e, y, w - 2 * e, h, 0xFFFFFFFF, u, 0, 1 - u, 1);
        c.Picture(p, x + w - e, y, e, h, 0xFFFFFFFF, 1 - u, 0, 1, 1);
    }
    inline void SmallButton(Canvas& c, float cx, float y, float h, float z, const std::string& t, bool lit)
    {
        const float w = std::max(180.0f, c.Width(Font::Strong, z, t) + 48);
        Ticket(c, lit ? "btn-s-lit" : "btn-s", cx - w * 0.5f, y - h * 0.5f, w, h);
        c.Text(Font::Strong, z, cx, y, t, kPrint, Align::Centre);
    }
    inline void BigButton(Canvas& c, float x, float y, float w, float h, float z, const std::string& t, bool lit)
    {
        Shade(c, x + 10, y - h * 0.5f + 12, w - 20, h - 16, 0.6f);
        Ticket(c, lit ? "btn-s-lit" : "btn", x, y - h * 0.5f, w, h);
        c.Text(Font::Strong, z, x + w * 0.5f, y, t, kPrint, Align::Centre);
    }
    inline void Play(Canvas& c, const Button& b, bool lit, bool can)
    {
        const Col tint = can ? 0xFFFFFFFF : 0xFF605850;
        if (lit && can)
            c.Picture("glow", b.x - 90, b.y - 110, b.w + 180, 220, 0xA0FF4A30);
        Shade(c, b.x + 14, b.y - 30, 312, 72, 0.7f);
        c.Picture("play", b.x, b.y - 52, 340, 104, tint);
        Mid(c, "t-play", b.x + 170, b.y - 4, lit ? 1.08f : 1.02f, tint);
    }
    inline void Popup(Canvas& c, float x, float y, float w, float h)
    {
        Shade(c, x, y + 10, w, h, 0.95f);
        c.Rect(x, y, w, h, 0xFF120D0B, 0xFF080605);
        Edge(c, x, y, w, h, 0xFFB98A32);
        Edge(c, x + 4, y + 4, w - 8, h - 8, 0x608A642A);
    }
    inline void FootLine(Canvas& c, const Geo& g, bool inGame)
    {
        const Col col = Alpha(kMustard, inGame ? 0.40f : 0.45f);
        c.Rect(inGame ? 290.0f : 60.0f, g.lineY, inGame ? 1340.0f : 1800.0f, 1.5f, col, col);
    }
    inline void Prompts(Canvas& c, const Geo& g, bool pad, bool ps)
    {
        const float y = g.foot[0].y;
        if (!pad)
        {
            Mid(c, "pad-f1", 1532, y);
            Letters(c, Font::Body, 25, 1572, y, "Close", kInk);
            return;
        }
        Mid(c, ps ? "pad-l1" : "pad-lb", 1164, y), Mid(c, ps ? "pad-r1" : "pad-rb", 1228, y);
        Letters(c, Font::Body, 25, 1268, y, "Section", kInk);
        Mid(c, ps ? "pad-cross" : "pad-a", 1366, y);
        Letters(c, Font::Body, 25, 1396, y, "Select", kInk);
        Mid(c, ps ? "pad-circle" : "pad-b", 1492, y);
        Letters(c, Font::Body, 25, 1522, y, "Back", kInk);
    }
}

// Paints the menu (menu/menu.h) into a bitmap: the launcher's window, and its --snapshot
// pictures. Pictures are scaled once per size with a proper filter and kept, letters come
// from the menu's own fonts (stb_truetype), so it looks the same on every PC.
#pragma once
#include "../menu/menu.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <cstring>
#include <map>
#include <memory>
#include <tuple>

namespace launcher
{
    using Bytes = std::vector<uint8_t>;

    class BitmapCanvas final : public menu::Canvas
    {
    public:
        // load: a picture's or a font's file by name; fallback: other fonts, for letters ours don't have.
        BitmapCanvas(std::function<Bytes(const std::string&)> load, std::function<std::vector<Bytes>()> fallback)
            : load_(std::move(load)), fallback_(std::move(fallback))
        {
        }

        void Resize(int w, int h)
        {
            if (w == w_ && h == h_)
                return;
            w_ = w, h_ = h;
            px_.assign(size_t(w) * size_t(h), 0xFF000000);
            scale_ = std::min(float(w) / 1920.0f, float(h) / 1080.0f);
            ox_ = std::floor((float(w) - 1920 * scale_) * 0.5f), oy_ = std::floor((float(h) - 1080 * scale_) * 0.5f);
            clip_ = { 0, 0, w, h };
            scaled_.clear(), glyphs_.clear(), held_ = 0;
        }
        void Clear() { std::fill(px_.begin(), px_.end(), 0xFF000000); }
        const uint32_t* Pixels() const { return px_.data(); }
        int Wide() const { return w_; }
        int High() const { return h_; }
        float UnitX(int x) const { return (float(x) - ox_) / scale_; }
        float UnitY(int y) const { return (float(y) - oy_) / scale_; }

        bool Size(const char* picture, float& w, float& h) override
        {
            const Image& i = Get(picture);
            w = float(i.w) * 0.5f, h = float(i.h) * 0.5f;
            return i.w > 0;
        }

        void Picture(const char* picture, float x, float y, float w, float h, menu::Col tint, float u0, float v0, float u1, float v1) override
        {
            const int x0 = X(x), y0 = Y(y), x1 = X(x + w), y1 = Y(y + h);
            if (x1 <= x0 || y1 <= y0 || x1 <= clip_.x0 || y1 <= clip_.y0 || x0 >= clip_.x1 || y0 >= clip_.y1 || x1 - x0 > 8192 || y1 - y0 > 8192)
                return;
            const Image& from = Get(picture);
            if (!from.w)
                return;
            auto q = [](float v) { return int(std::lround(v * 65536)); };
            const Key key{ &from, x1 - x0, y1 - y0, q(u0), q(v0), q(u1), q(v1) };
            auto it = scaled_.find(key);
            if (it == scaled_.end())
            {
                if (held_ > (96u << 20))
                    scaled_.clear(), held_ = 0;
                it = scaled_.emplace(key, Scale(from, x1 - x0, y1 - y0, u0, v0, u1, v1)).first;
                held_ += it->second.size() * 4;
            }
            const uint32_t* s = it->second.data();
            const uint32_t ta = tint >> 24, tr = (tint >> 16 & 255) * ta / 255, tg = (tint >> 8 & 255) * ta / 255, tb = (tint & 255) * ta / 255;
            const bool plain = tint == 0xFFFFFFFF;
            for (int j = std::max(y0, clip_.y0); j < std::min(y1, clip_.y1); j++)
            {
                const uint32_t* line = s + size_t(j - y0) * size_t(x1 - x0);
                uint32_t* out = &px_[size_t(j) * size_t(w_)];
                for (int i = std::max(x0, clip_.x0); i < std::min(x1, clip_.x1); i++)
                {
                    uint32_t c = line[i - x0];
                    if (!c)
                        continue;
                    if (!plain)
                        c = (Mul(c >> 24, ta) << 24) | (Mul(c >> 16 & 255, tr) << 16) | (Mul(c >> 8 & 255, tg) << 8) | Mul(c & 255, tb);
                    Over(out[i], c);
                }
            }
        }

        void Rect(float x, float y, float w, float h, menu::Col top, menu::Col bottom) override
        {
            // Thin lines keep at least one whole pixel.
            const int x0 = X(x), y0 = Y(y), x1 = std::max(X(x + w), x0 + 1), y1 = std::max(Y(y + h), y0 + 1);
            for (int j = std::max(y0, clip_.y0); j < std::min(y1, clip_.y1); j++)
            {
                const uint32_t t = y1 - y0 > 1 ? uint32_t((j - y0) * 255 / (y1 - y0 - 1)) : 0;
                uint32_t part[4];
                for (int k = 0; k < 4; k++)
                    part[k] = ((top >> (k * 8) & 255) * (255 - t) + (bottom >> (k * 8) & 255) * t) / 255;
                const uint32_t a = part[3], c = (a << 24) | (Mul(part[2], a) << 16) | (Mul(part[1], a) << 8) | Mul(part[0], a);
                if (!a)
                    continue;
                uint32_t* out = &px_[size_t(j) * size_t(w_)];
                for (int i = std::max(x0, clip_.x0); i < std::min(x1, clip_.x1); i++)
                    Over(out[i], c);
            }
        }

        float Width(menu::Font font, float size, const std::string& text) override { return Run(font, size, text, nullptr); }

        float Text(menu::Font font, float size, float x, float y, const std::string& text, menu::Col col, menu::Align align, float lean) override
        {
            if (align != menu::Align::Left)
                x -= Width(font, size, text) * (align == menu::Align::Centre ? 0.5f : 1.0f);
            Place at{ ox_ + x * scale_, oy_ + y * scale_, col, lean };
            return Run(font, size, text, &at);
        }

        void Clip(float x, float y, float w, float h) override { clip_ = { std::max(0, X(x)), std::max(0, Y(y)), std::min(w_, X(x + w)), std::min(h_, Y(y + h)) }; }
        void Unclip() override { clip_ = { 0, 0, w_, h_ }; }

    private:
        struct Image { int w = 0, h = 0; std::vector<uint8_t> rgba; };
        struct Box { int x0, y0, x1, y1; };
        using Key = std::tuple<const Image*, int, int, int, int, int, int>;
        struct Face { Bytes file; stbtt_fontinfo info{}; bool ok = false; float em = 1, middle = 0; };
        struct Glyph { int x = 0, y = 0, w = 0, h = 0; std::vector<uint8_t> a; };
        struct Place { float x, y; menu::Col col; float lean; };

        std::function<Bytes(const std::string&)> load_;
        std::function<std::vector<Bytes>()> fallback_;
        std::vector<uint32_t> px_;   // premultiplied, 0xAARRGGBB
        int w_ = 0, h_ = 0;
        float scale_ = 1, ox_ = 0, oy_ = 0;
        Box clip_{};
        std::map<std::string, Image> images_;
        std::map<Key, std::vector<uint32_t>> scaled_;
        size_t held_ = 0;
        std::vector<std::unique_ptr<Face>> faces_;   // Body, Strong, Head, then the others
        std::map<std::tuple<int, int, int, int>, Glyph> glyphs_;

        int X(float x) const { return int(std::floor(ox_ + x * scale_ + 0.5f)); }
        int Y(float y) const { return int(std::floor(oy_ + y * scale_ + 0.5f)); }
        static uint32_t Mul(uint32_t a, uint32_t b) { return (a * b + 127) / 255; }
        static void Over(uint32_t& to, uint32_t c)
        {
            const uint32_t k = 255 - (c >> 24);
            if (!k)
            {
                to = c;
                return;
            }
            const uint32_t rb = (to & 0xFF00FF) * k + 0x7F007F, g = (to >> 8 & 0xFF) * k + 0x7F;
            to = 0xFF000000 | (((rb >> 8) & 0xFF00FF) + (c & 0xFF00FF)) | ((((g >> 8) & 0xFF) + (c >> 8 & 0xFF)) << 8);
        }

        const Image& Get(const std::string& name)
        {
            auto it = images_.find(name);
            if (it != images_.end())
                return it->second;
            Image im;
            const Bytes file = load_(name);
            int n = 0;
            if (!file.empty())
                if (stbi_uc* p = stbi_load_from_memory(file.data(), int(file.size()), &im.w, &im.h, &n, 4))
                {
                    im.rgba.assign(p, p + size_t(im.w) * size_t(im.h) * 4);
                    stbi_image_free(p);
                }
            return images_.emplace(name, std::move(im)).first->second;
        }

        // The weights of one axis: a triangle as wide as the pixels it covers.
        struct Taps { int first = 0; std::vector<float> k; };
        static std::vector<Taps> Weights(int from, int to, float a, float b)
        {
            std::vector<Taps> out(static_cast<size_t>(to));
            const float lo = a * float(from), step = (b - a) * float(from) / float(to), reach = std::max(1.0f, std::fabs(step));
            const int least = int(std::floor(std::min(a, b) * float(from) + 0.001f)), most = std::max(least, int(std::ceil(std::max(a, b) * float(from) - 0.001f)) - 1);
            for (int i = 0; i < to; i++)
            {
                const float at = lo + (float(i) + 0.5f) * step - 0.5f;
                const int f = std::clamp(int(std::ceil(at - reach)), least, most), l = std::clamp(int(std::floor(at + reach)), least, most);
                Taps& t = out[size_t(i)];
                t.first = f;
                float sum = 0;
                for (int s = f; s <= l; s++)
                    t.k.push_back(std::max(1e-6f, 1 - std::fabs(float(s) - at) / reach)), sum += t.k.back();
                for (auto& k : t.k)
                    k /= sum;
            }
            return out;
        }
        static std::vector<uint32_t> Scale(const Image& im, int w, int h, float u0, float v0, float u1, float v1)
        {
            const auto tx = Weights(im.w, w, u0, u1), ty = Weights(im.h, h, v0, v1);
            int top = im.h, end = 0;
            for (auto& t : ty)
                top = std::min(top, t.first), end = std::max(end, t.first + int(t.k.size()));
            std::vector<float> mid(size_t(end - top) * size_t(w) * 4);
            for (int j = top; j < end; j++)
                for (int i = 0; i < w; i++)
                {
                    const Taps& t = tx[size_t(i)];
                    float c[4] = {};
                    const uint8_t* p = &im.rgba[(size_t(j) * size_t(im.w) + size_t(t.first)) * 4];
                    for (float k : t.k)
                    {
                        const float a = float(p[3]) * k;
                        c[0] += float(p[0]) * a, c[1] += float(p[1]) * a, c[2] += float(p[2]) * a, c[3] += a;
                        p += 4;
                    }
                    std::memcpy(&mid[(size_t(j - top) * size_t(w) + size_t(i)) * 4], c, sizeof(c));
                }
            std::vector<uint32_t> out(size_t(w) * size_t(h));
            std::vector<float> line(size_t(w) * 4);
            for (int j = 0; j < h; j++)
            {
                std::fill(line.begin(), line.end(), 0.0f);
                const Taps& t = ty[size_t(j)];
                for (size_t s = 0; s < t.k.size(); s++)
                {
                    const float* p = &mid[size_t(t.first - top + int(s)) * size_t(w) * 4];
                    for (size_t i = 0; i < line.size(); i++)
                        line[i] += p[i] * t.k[s];
                }
                for (int i = 0; i < w; i++)
                {
                    const float* p = &line[size_t(i) * 4];
                    auto part = [](float v) { return uint32_t(std::clamp(v + 0.5f, 0.0f, 255.0f)); };
                    out[size_t(j) * size_t(w) + size_t(i)] = (part(p[3]) << 24) | (part(p[0] / 255) << 16) | (part(p[1] / 255) << 8) | part(p[2] / 255);
                }
            }
            return out;
        }

        // ---- Letters ----
        void Add(Bytes file)
        {
            auto f = std::make_unique<Face>();
            f->file = std::move(file);
            const int at = f->file.empty() ? -1 : stbtt_GetFontOffsetForIndex(f->file.data(), 0);
            if (at >= 0 && stbtt_InitFont(&f->info, f->file.data(), at))
            {
                int up = 0, down = 0, gap = 0;
                stbtt_GetFontVMetrics(&f->info, &up, &down, &gap);
                f->em = stbtt_ScaleForMappingEmToPixels(&f->info, 1);
                f->middle = float(up + down) * 0.5f * f->em;   // the baseline is this far under the middle
                f->ok = true;
            }
            faces_.push_back(std::move(f));
        }
        static uint32_t Next(const std::string& s, size_t& i)
        {
            const uint8_t c = uint8_t(s[i++]);
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            uint32_t v = more == 3 ? c & 7 : more == 2 ? c & 15 : more == 1 ? c & 31 : c;
            for (; more && i < s.size() && (uint8_t(s[i]) & 0xC0) == 0x80; more--)
                v = v << 6 | (uint8_t(s[i++]) & 63);
            return v;
        }
        // Measures a line (in units), and draws it when there is a place for it.
        float Run(menu::Font font, float size, const std::string& text, const Place* at)
        {
            if (faces_.empty())
                for (const char* n : { "font_body", "font_strong", "font_head" })
                    Add(load_(n));
            int main = int(font);
            if (!faces_[size_t(main)]->ok)
                main = 0;
            const float px = size * scale_;
            float x = 0;
            int before = 0, beforeFace = -1;
            for (size_t i = 0; i < text.size();)
            {
                const uint32_t c = Next(text, i);
                int face = main, g = faces_[size_t(main)]->ok ? stbtt_FindGlyphIndex(&faces_[size_t(main)]->info, int(c)) : 0;
                if (!g && c > 32)
                {
                    if (faces_.size() == 3)
                        for (auto& f : fallback_())
                            Add(std::move(f));
                    for (size_t k = 3; k < faces_.size() && !g; k++)
                        if (faces_[k]->ok && (g = stbtt_FindGlyphIndex(&faces_[k]->info, int(c))))
                            face = int(k);
                }
                const Face& f = *faces_[size_t(face)];
                if (!f.ok)
                    continue;
                if (beforeFace == face)
                    x += float(stbtt_GetGlyphKernAdvance(&f.info, before, g)) * f.em * px;
                if (at)
                    Put(face, g, px, at->x + x, at->y + faces_[size_t(main)]->middle * px, *at);
                int wide = 0, left = 0;
                stbtt_GetGlyphHMetrics(&f.info, g, &wide, &left);
                x += float(wide) * f.em * px;
                before = g, beforeFace = face;
            }
            return x / scale_;
        }
        void Put(int face, int g, float px, float x, float base, const Place& at)
        {
            const int size = int(std::lround(px * 8));
            const float whole = std::floor(x);
            const int part = int((x - whole) * 4), y0 = int(std::lround(base));
            auto it = glyphs_.find({ face, g, size, part });
            if (it == glyphs_.end())
            {
                const Face& f = *faces_[size_t(face)];
                const float s = f.em * float(size) / 8;
                Glyph n;
                int x1 = 0, y1 = 0;
                stbtt_GetGlyphBitmapBoxSubpixel(&f.info, g, s, s, float(part) / 4, 0, &n.x, &n.y, &x1, &y1);
                n.w = x1 - n.x, n.h = y1 - n.y;
                if (n.w > 0 && n.h > 0)
                {
                    n.a.resize(size_t(n.w) * size_t(n.h));
                    stbtt_MakeGlyphBitmapSubpixel(&f.info, n.a.data(), n.w, n.h, n.w, s, s, float(part) / 4, 0, g);
                }
                it = glyphs_.emplace(std::make_tuple(face, g, size, part), std::move(n)).first;
            }
            const Glyph& n = it->second;
            const uint32_t a = at.col >> 24, r = at.col >> 16 & 255, gr = at.col >> 8 & 255, b = at.col & 255;
            for (int j = 0; j < n.h; j++)
            {
                const int y = y0 + n.y + j;
                if (y < clip_.y0 || y >= clip_.y1)
                    continue;
                // Leaning letters: each line slides sideways, by part of a pixel too.
                const float slide = at.lean * (at.y - float(y) - 0.5f), step = std::floor(slide);
                const int left = int(whole) + n.x + int(step);
                const uint32_t frac = uint32_t((slide - step) * 255);
                const uint8_t* line = &n.a[size_t(j) * size_t(n.w)];
                for (int i = 0; i <= n.w; i++)
                {
                    const int to = left + i;
                    if (to < clip_.x0 || to >= clip_.x1)
                        continue;
                    const uint32_t here = i < n.w ? line[i] : 0, was = i ? line[i - 1] : 0;
                    const uint32_t k = Mul((here * (255 - frac) + was * frac) / 255, a);
                    if (k)
                        Over(px_[size_t(y) * size_t(w_) + size_t(to)], (k << 24) | (Mul(r, k) << 16) | (Mul(gr, k) << 8) | Mul(b, k));
                }
            }
        }
    };
}

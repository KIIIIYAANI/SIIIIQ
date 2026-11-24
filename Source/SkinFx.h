#pragma once
// Included from Skin.h only (after the colours, SkinState, drawBolt and drawHolo).
// Drawing for the Rainbro, Sewerpunk and Meltdown skins. Everything here is decoration: it is painted
// under the controls (plate backgrounds) or as thin/translucent overlays, and never takes mouse clicks.

namespace ui
{
inline float hash01 (int a, int b = 0)
{
    auto h = (juce::uint32) a * 374761393u + (juce::uint32) b * 668265263u + 0x9e3779b9u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float) (h & 0xffffff) / (float) 0xffffff;
}

inline float fract (float x) { return x - std::floor (x); }

// ---------------------------------------------------------------------------------------------
// Shared: goo / slime drips hanging from a top edge
inline void drawDrips (juce::Graphics& g, float x0, float width, float topY, float amount, juce::Colour goo,
                       float t, int seed, float maxLen, float speed, float spacing, bool band = true)
{
    if (amount < 0.01f || width < 4.f) return;
    const juce::Colour dark = goo.darker (0.7f);
    if (band)   // wavy ooze along the edge
    {
        juce::Path p;
        p.startNewSubPath (x0, topY);
        for (float x = x0; x <= x0 + width; x += 6.f)
            p.lineTo (x, topY + 1.5f + amount * 3.f * (1.f + std::sin (x * 0.07f + t * 0.9f + seed)));
        p.lineTo (x0 + width, topY);
        p.closeSubPath();
        g.setColour (goo.withMultipliedAlpha (0.85f));
        g.fillPath (p);
    }
    const int n = juce::jmax (1, (int) (width / spacing));
    for (int i = 0; i < n; ++i)
    {
        const float h1 = hash01 (seed * 97 + i, 1), h2 = hash01 (seed * 97 + i, 2), h3 = hash01 (seed * 97 + i, 3), h4 = hash01 (seed * 97 + i, 4);
        const float x = x0 + (i + 0.15f + 0.7f * h1) * (width / n);
        const float ph = fract (t * speed * (0.6f + 0.8f * h2) + h3);
        const float grow = ph < 0.8f ? std::pow (ph / 0.8f, 1.6f) : 1.f;
        const float len = amount * maxLen * (0.25f + 0.75f * h4) * grow;
        const float w = 2.5f + 4.f * h2 * (0.5f + 0.5f * amount);
        if (len < 1.f) continue;
        juce::Path d;
        d.startNewSubPath (x - w, topY);
        d.cubicTo (x - w * 0.4f, topY + len * 0.5f, x - w * 0.55f, topY + len - w, x, topY + len);
        d.cubicTo (x + w * 0.55f, topY + len - w, x + w * 0.4f, topY + len * 0.5f, x + w, topY);
        d.closeSubPath();
        g.setColour (goo);
        g.fillPath (d);
        g.fillEllipse (x - w * 0.62f, topY + len - w * 0.9f, w * 1.24f, w * 1.3f);
        g.setColour (dark.withAlpha (0.6f));
        g.strokePath (d, juce::PathStrokeType (0.8f));
        g.setColour (juce::Colours::white.withAlpha (0.45f));   // gloss
        g.fillEllipse (x - w * 0.35f, topY + len - w * 0.6f, w * 0.35f, w * 0.45f);
        if (ph > 0.8f)   // a droplet lets go and falls
        {
            const float fy = topY + len + (ph - 0.8f) * 5.f * maxLen;
            g.setColour (goo);
            g.fillEllipse (x - w * 0.45f, fy, w * 0.9f, w * 1.2f);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// RAINBRO: rainbow everything + stars
inline void drawStar (juce::Graphics& g, float x, float y, float size, juce::Colour c)
{
    juce::Path p;
    p.startNewSubPath (x, y - size);
    p.quadraticTo (x, y, x + size, y);
    p.quadraticTo (x, y, x, y + size);
    p.quadraticTo (x, y, x - size, y);
    p.quadraticTo (x, y, x, y - size);
    p.closeSubPath();
    g.setColour (c);
    g.fillPath (p);
    g.setColour (c.withMultipliedAlpha (0.35f));
    g.fillEllipse (x - size * 0.45f, y - size * 0.45f, size * 0.9f, size * 0.9f);
}

inline juce::Colour rainbowAt (float pos, const SkinState& s, float sat = 0.85f, float alpha = 1.f)
{
    return juce::Colour::fromHSV (fract (pos + (float) s.time * 0.08f + s.holoX * 0.3f), sat, 1.f, alpha);
}

inline void drawRainbroBackground (juce::Graphics& g, juce::Rectangle<float> r, const SkinState& s)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff120a26), r.getX(), r.getY(), juce::Colour (0xff04121e), r.getRight(), r.getBottom(), false));
    g.fillRect (r);
    const float t = (float) s.time;
    for (int i = 0; i < 260; ++i)
    {
        const float x = r.getX() + hash01 (i, 11) * r.getWidth(), y = r.getY() + hash01 (i, 12) * r.getHeight();
        const float tw = 0.35f + 0.65f * (0.5f + 0.5f * std::sin (t * (0.8f + 2.f * hash01 (i, 13)) + i));
        g.setColour (juce::Colour::fromHSV (hash01 (i, 14), 0.4f, 1.f, 0.55f * tw));
        const float sz = 0.8f + 1.4f * hash01 (i, 15);
        g.fillEllipse (x, y, sz, sz);
    }
}

// Over everything: a moving rainbow sheen + twinkling four-point stars
inline void drawRainbroOverlay (juce::Graphics& g, juce::Rectangle<float> r, const SkinState& s)
{
    const float t = (float) s.time;
    const float shift = std::sin (t * 0.21f) * r.getWidth() * 0.3f + (s.holoX - 0.5f) * r.getWidth() * 0.5f;
    juce::ColourGradient gr (juce::Colours::transparentBlack, r.getX() + shift - r.getWidth() * 0.3f, r.getY(),
                             juce::Colours::transparentBlack, r.getRight() + shift, r.getBottom(), false);
    gr.clearColours();
    for (int k = 0; k <= 12; ++k)
        gr.addColour (k / 12.0, rainbowAt (k / 12.f * 1.5f, s, 0.9f, 0.075f));
    g.setGradientFill (gr);
    g.fillRect (r);

    for (int i = 0; i < 54; ++i)
    {
        const float speed = 0.5f + 1.5f * hash01 (i, 21);
        const float ph = fract (t * speed * 0.25f + hash01 (i, 22));
        const int gen = (int) std::floor (t * speed * 0.25f + hash01 (i, 22));   // jumps somewhere new each cycle
        const float x = r.getX() + hash01 (i * 31 + gen, 23) * r.getWidth();
        const float y = r.getY() + hash01 (i * 31 + gen, 24) * r.getHeight();
        const float a = std::sin (ph * juce::MathConstants<float>::pi);
        if (a < 0.05f) continue;
        drawStar (g, x, y, 2.5f + 5.f * a * hash01 (i, 25), rainbowAt (hash01 (i, 26), s, 0.35f, 0.85f * a));
    }
}

// ---------------------------------------------------------------------------------------------
// SEWERPUNK: grime, rust, slime, pipes and wiring
const juce::Colour slime { 0xff8cff2e }, rust { 0xff8a4416 }, sewerDark { 0xff0b0c09 };

inline void slimeBlob (juce::Graphics& g, float x, float y, float w, float h)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffc4f23a), x, y - h * 0.5f, juce::Colour (0xff4f8a10), x, y + h * 0.6f, false));
    g.fillEllipse (x - w * 0.5f, y - h * 0.5f, w, h);
}

// Heavily rusted plate with a crust of lumpy slime along the top and stalactites hanging off it (static).
inline void renderSewerPlate (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, int seed)
{
    g.setColour (juce::Colours::black.withAlpha (0.9f));
    g.fillRoundedRectangle (r.translated (4.5f, 5.5f), 5.f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3526), r.getX(), r.getY(), juce::Colour (0xff17150e), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clip; clip.addRoundedRectangle (r, 5.f);
        g.reduceClipRegion (clip);
        // rust: layered orange-brown corrosion blooms
        for (int i = 0; i < 70; ++i)
        {
            const float w = 14.f + 90.f * hash01 (seed, i * 3) * hash01 (seed, i * 3 + 7);
            const float x = r.getX() + hash01 (seed, i * 3 + 1) * r.getWidth(), y = r.getY() + hash01 (seed, i * 3 + 2) * r.getHeight();
            const auto c = (i % 5 == 0 ? juce::Colour (0xffb0561c) : i % 5 == 1 ? juce::Colour (0xff6a3a14) : i % 5 == 2 ? juce::Colour (0xff4a5a22)
                                                                    : i % 5 == 3 ? juce::Colour (0xff2a2416) : juce::Colour (0xff8a6a3a));
            g.setGradientFill (juce::ColourGradient (c.withAlpha (0.42f), x, y, c.withAlpha (0.f), x + w * 0.5f, y, true));
            g.fillEllipse (x - w * 0.5f, y - w * 0.35f, w, w * 0.7f);
        }
        // scratches
        for (int i = 0; i < 40; ++i)
        {
            const float x = r.getX() + hash01 (seed, i + 500) * r.getWidth(), y = r.getY() + hash01 (seed, i + 600) * r.getHeight();
            const float l = 6.f + 30.f * hash01 (seed, i + 700), a = (hash01 (seed, i + 800) - 0.5f) * 1.2f;
            g.setColour (juce::Colour (0xffc9b48a).withAlpha (0.12f));
            g.drawLine (x, y, x + std::cos (a) * l, y + std::sin (a) * l, 0.7f);
        }
        // rivets with rust bleeding down
        for (float x = r.getX() + 30.f; x < r.getRight() - 24.f; x += 34.f)
            for (float y : { r.getY() + 7.f, r.getBottom() - 7.f })
            {
                const float streak = 8.f + 36.f * hash01 ((int) x, (int) y + seed);
                g.setGradientFill (juce::ColourGradient (rust.withAlpha (0.6f), x, y, rust.withAlpha (0.f), x, y + streak, false));
                g.fillRect (x - 1.4f, y, 2.8f, streak);
                g.setGradientFill (juce::ColourGradient (juce::Colour (0xff9a8e70), x - 2, y - 2, juce::Colour (0xff2a2418), x + 2, y + 2, false));
                g.fillEllipse (x - 2.4f, y - 2.4f, 4.8f, 4.8f);
            }
        // grime + green damp along the bottom
        for (float x = r.getX(); x < r.getRight(); x += 9.f)
        {
            const float h = 3.f + 12.f * hash01 (seed + (int) x, 77);
            g.setColour (juce::Colour (0xff4e7a1a).withAlpha (0.3f));
            g.fillEllipse (x - 4.f, r.getBottom() - h, 14.f, h * 1.6f);
        }
        juce::Random rnd (seed * 13 + 5);
        for (int i = 0; i < (int) (r.getWidth() * r.getHeight() / 160.f); ++i)
        {
            g.setColour ((rnd.nextBool() ? juce::Colours::black : juce::Colour (0xff8a7a50)).withAlpha (0.2f));
            g.fillRect (r.getX() + rnd.nextFloat() * r.getWidth(), r.getY() + rnd.nextFloat() * r.getHeight(), 1.3f, 1.3f);
        }
        // corroded hazard tab
        auto tab = juce::Rectangle<float> (r.getRight() - 96.f, r.getY() + 2.f, 58.f, 6.f);
        g.setColour (accent.withSaturation (0.4f).darker (0.4f));
        g.fillRect (tab);
    }
    g.setColour (juce::Colour (0xff050604));
    g.drawRoundedRectangle (r, 5.f, 3.f);

    // slime crust over the top edge: overlapping lumps, then static stalactites, then wet highlights
    for (float x = r.getX() - 6.f; x < r.getRight() + 6.f; x += 7.f)
    {
        const float th = 6.f + 12.f * hash01 ((int) x, seed + 21) * (0.5f + 0.5f * std::sin (x * 0.021f + seed));
        slimeBlob (g, x, r.getY() + th * 0.25f, 12.f + 10.f * hash01 ((int) x, seed + 22), th);
    }
    for (int i = 0; i < (int) (r.getWidth() / 38.f); ++i)
    {
        const float x = r.getX() + 10.f + hash01 (seed, i + 900) * (r.getWidth() - 20.f);
        const float len = 8.f + 34.f * hash01 (seed, i + 950) * hash01 (seed, i + 960);
        const float w = 3.f + 5.f * hash01 (seed, i + 970);
        juce::Path d;
        const float y0 = r.getY() + 5.f;
        d.startNewSubPath (x - w, y0);
        d.cubicTo (x - w * 0.3f, y0 + len * 0.5f, x - w * 0.5f, y0 + len - w, x, y0 + len);
        d.cubicTo (x + w * 0.5f, y0 + len - w, x + w * 0.3f, y0 + len * 0.5f, x + w, y0);
        d.closeSubPath();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffa8e02a), x - w, y0, juce::Colour (0xff4f8a10), x + w, y0 + len, false));
        g.fillPath (d);
        g.fillEllipse (x - w * 0.65f, y0 + len - w * 0.9f, w * 1.3f, w * 1.4f);
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.fillEllipse (x - w * 0.35f, y0 + len - w * 0.55f, w * 0.35f, w * 0.45f);
    }
    for (float x = r.getX(); x < r.getRight(); x += 11.f)
        if (hash01 ((int) x, seed + 30) < 0.5f)
        {
            g.setColour (juce::Colour (0xffeaffb0).withAlpha (0.55f));
            g.fillEllipse (x, r.getY() + 1.f + 3.f * hash01 ((int) x, seed + 31), 4.f, 1.8f);
        }
    // a few slime patches dribbled down the left edge
    for (float y = r.getY() + 10.f; y < r.getBottom() - 6.f; y += 12.f)
        if (hash01 ((int) y, seed + 40) < 0.45f) slimeBlob (g, r.getX() + 2.f, y, 8.f + 6.f * hash01 ((int) y, seed + 41), 9.f);
}

inline void drawSewerBackground (juce::Graphics& g, juce::Rectangle<float> r, int frameSeed)
{
    juce::ignoreUnused (frameSeed);
    g.setColour (juce::Colour (0xff070806));
    g.fillRect (r);
    const float bw = 46.f, bh = 19.f;
    int row = 0;
    for (float y = r.getY(); y < r.getBottom(); y += bh, ++row)
        for (float x = r.getX() - (row % 2) * bw * 0.5f; x < r.getRight(); x += bw)
        {
            const float v = hash01 ((int) x, (int) y);
            g.setColour (juce::Colour (0xff1c1a14).interpolatedWith (juce::Colour (0xff22281a), v).darker (v * 0.4f));
            g.fillRoundedRectangle (x + 1.5f, y + 1.5f, bw - 3.f, bh - 3.f, 2.f);
        }
    // damp streaks
    for (int i = 0; i < 18; ++i)
    {
        const float x = r.getX() + hash01 (i, 41) * r.getWidth();
        const float len = r.getHeight() * (0.2f + 0.7f * hash01 (i, 42));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2c4a14).withAlpha (0.3f), x, r.getY(), juce::Colours::transparentBlack, x, r.getY() + len, false));
        g.fillRect (x, r.getY(), 6.f + 18.f * hash01 (i, 43), len);
    }
}

inline void drawPipe (juce::Graphics& g, juce::Rectangle<float> p, bool vertical)
{
    const juce::Colour hi (0xff5d6a4a), lo (0xff12150e);
    juce::ColourGradient grad = vertical ? juce::ColourGradient (lo, p.getX(), 0, lo, p.getRight(), 0, false)
                                         : juce::ColourGradient (lo, 0, p.getY(), lo, 0, p.getBottom(), false);
    grad.addColour (0.35, hi);
    grad.addColour (0.55, juce::Colour (0xff3b4530));
    g.setGradientFill (grad);
    g.fillRect (p);
    g.setColour (rust.withAlpha (0.35f));
    for (int i = 0; i < 6; ++i)
    {
        const float f = hash01 ((int) p.getX() + i, (int) p.getY());
        if (vertical) g.fillEllipse (p.getX(), p.getY() + f * p.getHeight(), p.getWidth(), 8.f + 20.f * hash01 (i, 3));
        else          g.fillEllipse (p.getX() + f * p.getWidth(), p.getY(), 8.f + 20.f * hash01 (i, 3), p.getHeight());
    }
    g.setColour (sewerDark);
    g.drawRect (p, 1.f);
}

inline void drawCable (juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, float sag, juce::Colour core, int seed)
{
    juce::Path c;
    c.startNewSubPath (a);
    c.cubicTo (a.x + (b.x - a.x) * 0.3f, a.y + sag, a.x + (b.x - a.x) * 0.7f, b.y + sag, b.x, b.y);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.strokePath (c, juce::PathStrokeType (4.5f), juce::AffineTransform::translation (1.5f, 2.f));
    g.setColour (juce::Colour (0xff050505));
    g.strokePath (c, juce::PathStrokeType (4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (core);
    g.strokePath (c, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.strokePath (c, juce::PathStrokeType (0.7f), juce::AffineTransform::translation (0.f, -0.8f));
    // electrical tape wraps
    for (float f : { 0.33f, 0.5f + 0.2f * hash01 (seed, 1) })
    {
        const auto pt = c.getPointAlongPath (c.getLength() * f);
        g.setColour (juce::Colour (0xff1d1d1a));
        g.fillRect (pt.x - 3.5f, pt.y - 3.5f, 7.f, 7.f);
        g.setColour (juce::Colour (0xffd8c84a).withAlpha (0.55f));
        g.drawLine (pt.x - 3.5f, pt.y - 1.f, pt.x + 3.5f, pt.y + 1.f, 1.f);
    }
}

inline void drawBraidedCable (juce::Graphics& g, const std::vector<juce::Point<float>>& pts, juce::Colour a, juce::Colour b, float w)
{
    if (pts.size() < 2) return;
    juce::Path c;
    c.startNewSubPath (pts[0]);
    for (size_t i = 1; i < pts.size(); ++i) c.lineTo (pts[i]);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.strokePath (c, juce::PathStrokeType (w + 2.f), juce::AffineTransform::translation (1.5f, 2.5f));
    g.setColour (juce::Colour (0xff070707));
    g.strokePath (c, juce::PathStrokeType (w + 1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (a);
    g.strokePath (c, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path dashed;
    const float d[] { w * 0.9f, w * 0.9f };
    juce::PathStrokeType (w * 0.75f).createDashedStroke (dashed, c, d, 2);
    g.setColour (b);
    g.fillPath (dashed);
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.strokePath (c, juce::PathStrokeType (w * 0.25f), juce::AffineTransform::translation (0.f, -w * 0.3f));
}

// Over everything: edge pipes with flanges, steam vents along the seams between plates (they puff with the effects,
// ripple and spark when you move a control near them), flickering sickly light. Pipe joints only leak while
// Melt is melting something (meltAmt).
inline void drawSewerOverlay (juce::Graphics& g, juce::Rectangle<float> r, const std::vector<juce::Rectangle<float>>& plates, const SkinState& s, float meltAmt)
{
    const float t = (float) s.time;
    std::vector<float> seams;
    for (auto& a : plates)
        for (auto& b : plates)
            if (std::abs (b.getY() - a.getBottom()) < 14.f && b.getX() < a.getRight() && a.getX() < b.getRight() && b.getY() > a.getY())
                seams.push_back ((a.getBottom() + b.getY()) * 0.5f - 2.f);
    std::sort (seams.begin(), seams.end());
    seams.erase (std::unique (seams.begin(), seams.end(), [] (float x, float y) { return std::abs (x - y) < 3.f; }), seams.end());

    // Steam vents along the seams between plates: they puff when an effect hits (or you move a control) nearby,
    // bigger the harder it hits. Strong hits throw sparks off the pipe work.
    for (auto& pg : s.pings)
    {
        float sy = -1.f, best = 1.0e9f;
        for (float y : seams) if (std::abs (y - pg.pos.y) < best) { best = std::abs (y - pg.pos.y); sy = y; }
        if (sy < 0.f || best > 140.f) continue;
        const float life = juce::jlimit (0.f, 1.f, pg.age / 1.4f);
        const float a = pg.amt * (1.f - life);
        if (a < 0.02f) continue;
        for (int q = 0; q < 7; ++q)
        {
            const float ox = (hash01 (pg.seed + q, 71) - 0.5f) * 30.f * (0.5f + life);
            const float rise = (8.f + 46.f * hash01 (pg.seed + q, 72)) * life * (0.6f + pg.amt);
            const float rad = (5.f + 12.f * hash01 (pg.seed + q, 73)) * (0.4f + life) * (0.6f + 0.6f * pg.amt);
            const juce::Point<float> c (pg.pos.x + ox, sy - rise);
            juce::ColourGradient puff (juce::Colour (0xffd8e6c8).withAlpha (0.22f * a), c.x, c.y,
                                       juce::Colour (0xffd8e6c8).withAlpha (0.f), c.x + rad, c.y, true);
            g.setGradientFill (puff);
            g.fillEllipse (c.x - rad, c.y - rad, rad * 2.f, rad * 2.f);
        }
        if (pg.amt > 0.7f && pg.age < 0.35f)
            for (int sp = 0; sp < 8; ++sp)
            {
                const float an = hash01 (pg.seed + sp, (int) (t * 30.f)) * juce::MathConstants<float>::twoPi;
                const float l = (5.f + 16.f * hash01 (sp, pg.seed)) * (1.f - pg.age / 0.35f);
                const juce::Point<float> o (pg.pos.x, sy);
                g.setColour (juce::Colour (0xffffe08a).withAlpha (0.9f * (1.f - pg.age / 0.35f)));
                g.drawLine (o.x, o.y, o.x + std::cos (an) * l, o.y + std::sin (an) * l - 3.f, 1.3f);
            }
    }
    for (bool left : { true, false })
    {
        auto p = left ? r.withWidth (9.f) : r.withLeft (r.getRight() - 9.f);
        drawPipe (g, p, true);
        for (float y : seams)
        {
            auto f = juce::Rectangle<float> (p.getX() - 2.f, y - 5.f, p.getWidth() + 4.f, 10.f);
            g.setColour (juce::Colour (0xff2e3324)); g.fillRect (f);
            g.setColour (sewerDark); g.drawRect (f, 1.f);
            if (meltAmt > 0.01f)
                drawDrips (g, f.getX() + 1.f, f.getWidth() - 2.f, f.getBottom(), juce::jmin (1.f, meltAmt * 1.4f), slime.withAlpha (0.85f), t, (int) y, 26.f, 0.14f, 6.f, false);
        }
    }
    const int fr = (int) (t * 12.f);
    const bool flick = hash01 (fr, 61) < 0.06f + 0.3f * juce::jmin (1.f, s.energy());   // the light stutters with the effects
    g.setColour (juce::Colour (0xff5aff2a).withAlpha (flick ? 0.0f : 0.03f + 0.012f * std::sin (t * 7.f)));
    g.fillRect (r);
    juce::ColourGradient vig (juce::Colours::transparentBlack, r.getCentreX(), r.getCentreY(), juce::Colours::black.withAlpha (0.4f), r.getX(), r.getY(), true);
    g.setGradientFill (vig);
    g.fillRect (r);
    if (flick) { g.setColour (juce::Colours::black.withAlpha (0.12f)); g.fillRect (r); }
}

// ---------------------------------------------------------------------------------------------
// MELTDOWN: each deck's plate reacts to the effects on it
inline juce::Colour gooFor (juce::Colour accent) { return accent.interpolatedWith (juce::Colour (0xffff2e88), 0.35f).withMultipliedSaturation (1.2f); }

// Draws the cached plate image bent by what the audio engine is ACTUALLY doing to this deck right now
// (the FxLook is filled from live engine telemetry), then effect decorations clipped to the plate body.
// Rev on: the plate's clock runs backwards, goo rises from the bottom, waves and ghosts travel the other way.
inline void drawMeltPlate (juce::Graphics& g, const juce::Image& cache, juce::Rectangle<float> area, juce::Rectangle<float> r,
                           const FxLook& L, const SkinState& s, juce::Colour accent, int seed)
{
    const float* v = L.v;
    const float t = L.animTime;
    const float dirSign = L.reverse ? -1.f : 1.f;
    const float W = area.getWidth(), H = area.getHeight();
    const float sy = cache.getHeight() / juce::jmax (1.f, H);
    const float sxScale = cache.getWidth() / juce::jmax (1.f, W);
    const float warp = v[vTime];
    const bool fresh = L.eventAge < 0.45f;               // a glitch/chop jump happened just now
    const float flash = juce::jlimit (0.f, 1.f, 1.f - L.eventAge / 0.45f);
    const int ev = L.event;                               // Deck::OverKind: 1 repeat 2 chop 3 stutter 4 reverse 5 oct up 6 oct down 7 dropout 8 jump
    // pitch actually heard: up squashes the plate, down stretches it
    const float semis = juce::jlimit (-24.f, 24.f, L.semis + v[vPitch] * 6.f);
    const float stretch = std::pow (2.f, -semis / 12.f * 0.09f);
    const bool jumpBands = ev == 8 && fresh;

    // ---- the plate itself: sliced into bands for warp / stretch / jump displacement ----
    if (warp < 0.01f && std::abs (stretch - 1.f) < 0.004f && ! jumpBands)
        g.drawImage (cache, area);
    else
    {
        const int band = 3;
        const float cy = H * 0.5f;
        for (int y = 0; y < (int) H; y += band)
        {
            // waves travel with the real playback speed (backwards in reverse, frozen at a tape stop)
            float dx = warp * 8.f * std::sin (y * 0.045f + L.warpPhase);
            if (jumpBands)
            {
                const int block = y / 9;
                if (hash01 (block + seed * 131, L.eventCount) < 0.35f)
                    dx += (hash01 (block, L.eventCount + 7) * 2.f - 1.f) * 26.f * flash;
            }
            const float srcYf = cy + (y - cy) / stretch;
            if (srcYf < 0.f || srcYf >= H) continue;
            const int srcY = juce::roundToInt (srcYf * sy);
            const int srcH = juce::jmax (1, juce::roundToInt (band / stretch * sy));
            g.drawImage (cache, juce::roundToInt (area.getX() + dx), y, (int) W, band, 0, srcY, cache.getWidth(), srcH);
        }
    }

    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addRoundedRectangle (r, 8.f);
    g.reduceClipRegion (clip);
    const auto goo = s.skin == forest ? juce::Colour (0xffb8c43a).withAlpha (0.9f) : gooFor (accent);
    const float evX = r.getX() + L.eventPos * r.getWidth();

    // ---- glitch events: the plate does what the audio just did ----
    if (ev == 3)   // stutter: one thin slice of the plate repeated over and over
    {
        const float sw = juce::jlimit (6.f, 40.f, 6.f + 30.f * L.stutterLen);
        const float x0 = juce::jlimit (r.getX(), r.getRight() - sw, evX);
        const int reps = 2 + (int) (6.f * (0.4f + 0.6f * flash));
        for (int k = 1; k <= reps; ++k)
        {
            const float dx = x0 + dirSign * k * sw;
            g.setOpacity (0.9f - 0.08f * k);
            g.drawImage (cache, (int) dx, (int) r.getY(), (int) sw, (int) r.getHeight(),
                         (int) ((x0 - area.getX()) * sxScale), (int) ((r.getY() - area.getY()) * sy), (int) (sw * sxScale), (int) (r.getHeight() * sy));
        }
        g.setOpacity (1.f);
        g.setColour (accent.withAlpha (0.6f));
        g.drawVerticalLine ((int) x0, r.getY(), r.getBottom());
    }
    else if (ev == 4)   // reverse burst: a region of the plate flips mirror-image
    {
        const float rw = r.getWidth() * 0.28f;
        const float x0 = juce::jlimit (r.getX(), r.getRight() - rw, evX - rw * 0.5f);
        auto sub = cache.getClippedImage ({ (int) ((x0 - area.getX()) * sxScale), (int) ((r.getY() - area.getY()) * sy),
                                            (int) (rw * sxScale), (int) (r.getHeight() * sy) });
        g.drawImageTransformed (sub, juce::AffineTransform::scale (-1.f / sxScale, 1.f / sy).translated (x0 + rw, r.getY()));
        g.setColour (juce::Colour (0xff00f0ff).withAlpha (0.35f));
        g.drawRect (x0, r.getY(), rw, r.getHeight(), 1.5f);
    }
    else if (ev == 7)   // dropout: the signal is gone, so is the plate
    {
        g.setColour (juce::Colours::black.withAlpha (0.72f));
        g.fillRect (r);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        for (float y = r.getY(); y < r.getBottom(); y += 3.f) g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
    }
    if ((ev == 5 || ev == 6) && fresh)   // octave jump: a pulse of speed lines up or down
    {
        g.setColour (accent.withAlpha (0.35f * flash));
        for (int k = 0; k < 9; ++k)
        {
            const float x = r.getX() + hash01 (L.eventCount, k) * r.getWidth();
            const float len = 20.f + 50.f * hash01 (L.eventCount, k + 20);
            const float y0 = ev == 5 ? r.getBottom() - flash * r.getHeight() : r.getY() + (1.f - flash) * r.getHeight();
            g.drawLine (x, y0, x, y0 + (ev == 5 ? len : -len), 1.5f);
        }
    }

    if (ev == 9 || L.mash > 0.02f)   // data mash: blocks of the plate smeared and repeated like a corrupted video frame
    {
        const float m = juce::jmax (L.mash, ev == 9 ? 0.8f : 0.f);
        const int fr2 = (int) std::floor (t * 18.f);
        for (int i = 0; i < (int) (4 + 14 * m); ++i)
        {
            const float bw = 16.f + 48.f * hash01 (fr2 + i, seed), bh = 6.f + 22.f * hash01 (fr2 + i, seed + 1);
            const float sx = r.getX() + hash01 (fr2 + i, seed + 2) * (r.getWidth() - bw), sy2 = r.getY() + hash01 (fr2 + i, seed + 3) * (r.getHeight() - bh);
            const float dx = (hash01 (fr2 + i, seed + 4) - 0.5f) * 60.f * m, dy = (hash01 (fr2 + i, seed + 5) - 0.5f) * 14.f * m;
            g.drawImage (cache, (int) (sx + dx), (int) (sy2 + dy), (int) bw, (int) bh,
                         (int) ((sx - area.getX()) * sxScale), (int) ((sy2 - area.getY()) * sy), (int) (bw * sxScale), (int) (bh * sy));
            if (i % 3 == 0)
            {
                g.setColour (juce::Colour::fromHSV (hash01 (fr2, i), 0.9f, 1.f, 0.22f * m));
                g.fillRect (sx + dx, sy2 + dy, bw, bh);
            }
        }
    }

    // ---- chop: a knife cut where the slice was taken from, the plate shears along it ----
    if (ev == 2 || (v[vChop] > 0.01f && L.eventAge < 0.25f && L.eventKindChop))
    {
        const float a = juce::jmax (0.35f, flash) * juce::jmax (v[vChop], 0.6f);
        const float lean = (hash01 (L.eventCount, seed) - 0.5f) * 70.f * dirSign;
        juce::Path sl;
        sl.addQuadrilateral (evX - 2.5f, r.getY(), evX + 2.5f, r.getY(), evX + 2.5f + lean, r.getBottom(), evX - 2.5f + lean, r.getBottom());
        g.setColour (juce::Colours::black.withAlpha (0.8f * a));
        g.fillPath (sl);
        g.setColour (accent.withAlpha (0.9f * a));
        g.drawLine (evX + 2.5f, r.getY(), evX + 2.5f + lean, r.getBottom(), 1.2f);
    }

    // ---- master / insert FX: sized by how much each one is changing the audio this instant ----
    if (v[vReverb] > 0.01f)   // glow that lingers with the reverb tail
        for (int i = 0; i < 4; ++i)
        {
            g.setColour (accent.withAlpha (0.08f * v[vReverb]));
            g.drawRoundedRectangle (r.reduced (2.f + i * 4.f), 8.f, 6.f);
        }
    if (v[vLoop] > 0.01f)   // scan line at the real loop position (runs backwards in reverse)
    {
        const float x = r.getX() + L.loopPhase * r.getWidth();
        const float tw = 90.f * (L.speed < 0.f ? -1.f : 1.f);
        juce::ColourGradient trail (accent.withAlpha (0.f), x - tw, 0, accent.withAlpha (0.22f * v[vLoop]), x, 0, false);
        g.setGradientFill (trail);
        g.fillRect (juce::Rectangle<float> (juce::jmin (x, x - tw), r.getY(), std::abs (tw), r.getHeight()));
        g.setColour (accent.withAlpha (0.5f * v[vLoop]));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
    }
    if (v[vDistort] > 0.01f)   // crackle density follows the actual distortion
    {
        const int dfr = (int) std::floor (t * 20.f);
        const int n = 1 + (int) (v[vDistort] * 7.f);
        for (int i = 0; i < n; ++i)
        {
            juce::Path p;
            float x = r.getX() + hash01 (dfr * 7 + i, seed) * r.getWidth(), y = r.getY() + hash01 (dfr * 7 + i, seed + 9) * r.getHeight();
            p.startNewSubPath (x, y);
            for (int k = 0; k < 7; ++k)
            {
                x += (hash01 (dfr + i * 13, k) - 0.5f) * 40.f;
                y += (hash01 (dfr + i * 17, k + 50) - 0.5f) * 26.f;
                p.lineTo (x, y);
            }
            g.setColour (juce::Colour (0xffff8a1e).withAlpha (0.6f * v[vDistort]));
            g.strokePath (p, juce::PathStrokeType (2.2f));
            g.setColour (juce::Colours::white.withAlpha (0.65f * v[vDistort]));
            g.strokePath (p, juce::PathStrokeType (0.7f));
        }
        for (int i = 0; i < (int) (110 * v[vDistort]); ++i)
        {
            g.setColour ((i % 2 ? juce::Colours::white : juce::Colours::black).withAlpha (0.35f));
            g.fillRect (r.getX() + hash01 (dfr, i * 2) * r.getWidth(), r.getY() + hash01 (dfr, i * 2 + 1) * r.getHeight(), 2.f, 2.f);
        }
    }
    if (v[vFreeze] > 0.01f)   // frost grows with how much of the sound is frozen grains
    {
        const float fz = v[vFreeze];
        g.setColour (juce::Colour (0xff9fe8ff).withAlpha (0.13f * fz));
        g.fillRect (r);
        for (int i = 0; i < 16; ++i)
        {
            const bool topEdge = i % 2 == 0;
            const float x = r.getX() + hash01 (seed, i + 300) * r.getWidth();
            const float y = topEdge ? r.getY() + 2.f : r.getBottom() - 2.f;
            const float len = (10.f + 24.f * hash01 (seed, i + 400)) * fz;
            g.setColour (juce::Colours::white.withAlpha (0.6f * fz));
            for (int a = 0; a < 5; ++a)
            {
                const float ang = (topEdge ? 0.3f : -2.85f) + a * 0.62f;
                const float ex = x + std::cos (ang) * len, ey = y + std::sin (ang) * len;
                g.drawLine (x, y, ex, ey, 1.f);
                g.drawLine (x + (ex - x) * 0.55f, y + (ey - y) * 0.55f, x + (ex - x) * 0.55f + std::cos (ang + 0.7f) * len * 0.3f,
                            y + (ey - y) * 0.55f + std::sin (ang + 0.7f) * len * 0.3f, 0.8f);
            }
        }
    }
    if (v[vMelt] > 0.01f)   // goo: hangs from the top, or rises from the bottom when reversed
    {
        juce::Graphics::ScopedSaveState ms (g);
        if (L.reverse) g.addTransform (juce::AffineTransform::verticalFlip (r.getY() * 2.f + r.getHeight()));
        drawDrips (g, r.getX() + 6.f, r.getWidth() - 12.f, r.getY(), v[vMelt], goo, t, seed, r.getHeight() * 0.6f, 0.07f, 34.f);
    }
    if (v[vGate] > 0.01f)   // the gate's real envelope: dark exactly when the audio is cut
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f * v[vGate]));
        g.fillRect (r);
    }
    if (ev == 1 || v[vRepeat] > 0.01f)   // repeat: ghost outlines that travel once per repeat slice
    {
        const float a = juce::jmax (v[vRepeat], ev == 1 ? 0.8f : 0.f);
        const float ph = L.repeatPhase;
        for (int k = 1; k <= 3; ++k)
        {
            g.setColour (accent.withAlpha (0.38f * a / k * (1.f - ph * 0.6f)));
            g.drawRoundedRectangle (r.reduced (4.f).translated (dirSign * k * 8.f * ph, 0.f), 7.f, 1.5f);
        }
    }
    if (v[vPing] > 0.01f)   // ghosts bouncing left/right at the delay time
    {
        const float b = std::sin ((float) L.beat / juce::jmax (0.0625f, L.pingBeats) * juce::MathConstants<float>::pi) * dirSign;
        g.setColour (accent.withAlpha (0.45f * v[vPing]));
        g.drawRoundedRectangle (r.reduced (6.f).translated (b * 16.f * v[vPing], 0.f), 7.f, 1.5f);
        g.setColour (accent.contrasting().withAlpha (0.28f * v[vPing]));
        g.drawRoundedRectangle (r.reduced (8.f).translated (-b * 16.f * v[vPing], 0.f), 7.f, 1.f);
    }
}

// Under the plates: reverb halos bleed into the gaps
inline void drawMeltHalo (juce::Graphics& g, juce::Rectangle<float> r, const FxLook& L, juce::Colour accent)
{
    if (L.v[vReverb] < 0.01f) return;
    for (int i = 1; i <= 5; ++i)
    {
        g.setColour (accent.withAlpha (0.07f * L.v[vReverb]));
        g.fillRoundedRectangle (r.expanded (i * 2.5f), 10.f + i * 2.f);
    }
}

// Over the plates: goo hanging off the edge into the gap (top edge when reversed), glitch tears and RGB edge splits.
inline void drawMeltOverflow (juce::Graphics& g, juce::Rectangle<float> r, const FxLook& L, const SkinState& s, juce::Colour accent, int seed)
{
    const float* v = L.v;
    const float t = L.animTime;
    if (v[vMelt] > 0.01f)
    {
        juce::Graphics::ScopedSaveState ms (g);
        if (L.reverse) g.addTransform (juce::AffineTransform::verticalFlip (r.getY() * 2.f + r.getHeight()));
        drawDrips (g, r.getX() + 20.f, r.getWidth() - 40.f, r.getBottom() - 6.f, v[vMelt], s.skin == forest ? juce::Colour (0xffb8c43a) : gooFor (accent), t, seed + 500, 16.f, 0.05f, 70.f, false);
    }
    const bool glitchEvent = L.event >= 3 && L.eventAge < 0.45f;
    const float gl = juce::jmax (glitchEvent ? 0.9f : 0.f, v[vDistort] * 0.5f);
    if (gl > 0.01f)
    {
        const float off = (1.5f + 3.f * gl * hash01 (L.eventCount, seed)) * (L.reverse ? -1.f : 1.f);
        g.setColour (juce::Colour (0xffff0055).withAlpha (0.45f * gl));
        g.drawRoundedRectangle (r.translated (-off, 0.f), 8.f, 1.5f);
        g.setColour (juce::Colour (0xff00f0ff).withAlpha (0.45f * gl));
        g.drawRoundedRectangle (r.translated (off, 0.f), 8.f, 1.5f);
        if (glitchEvent)
            for (int i = 0; i < 3; ++i)
            {
                const float y = r.getY() + hash01 (L.eventCount * 3 + i, seed + 6) * r.getHeight();
                const float x = r.getX() + hash01 (L.eventCount * 3 + i, seed + 7) * r.getWidth() * 0.6f;
                g.setColour ((i % 2 ? juce::Colour (0xff00f0ff) : juce::Colours::white).withAlpha (0.5f));
                g.fillRect (x, y, r.getWidth() * (0.1f + 0.3f * hash01 (L.eventCount, i)), 1.2f);
            }
    }
}
} // namespace ui

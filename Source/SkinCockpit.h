#pragma once
// Cockpit: the Meltdeck UI. Late-80s anime cockpit drawn in code: slate-blue cel-shaded bezels with heavy ink
// outlines, hard shadows and screentone, soft glowing lamps, and black CRT "VIS" screens whose science-film
// vector graphics loop to what each deck's effects are really doing:
//   DNA helix = Loop / Repeat, posterised heat map + callout tiles = Distort / Melt, cyan wire lattice + red
//   hit squares = Glitch / Mash, neon route map = Time warp / Ping-pong, warm tunnel = Reverb / Freeze,
//   compass = Pitch, code table with a stepping red box = Chop / Gate.
// Included from Skin.h.

namespace ui
{
namespace ck
{
// manga slate (bezels), inks and emissive colours
const juce::Colour inkC { 0xff0a0c12 }, slate { 0xff3a4356 }, slateHi { 0xff6f7b93 }, slateLit { 0xff8a96ae }, slateLo { 0xff232a38 },
    slateShade { 0xff2c3343 }, bevelLo { 0xff1d2330 }, spec { 0xffeef4ff }, screen { 0xff030406 },
    cyan { 0xff5fe3f0 }, lime { 0xffc4ff4a }, phos { 0xff8dffb0 }, red { 0xffff2f24 }, orange { 0xffff8a2a },
    pink { 0xffff6fc0 }, purple { 0xff6b3d9a }, tan { 0xffd9b98a }, green { 0xff6fbf5a }, blue { 0xff1f63b8 },
    sky { 0xff4f93c0 }, navy { 0xff101a5a }, stencil { 0xff93a4c4 }, paper { 0xffe2e9f6 },
    key { 0xff465066 }, keyEdge { 0xff7a869e };

inline float frac (double x) { return (float) (x - std::floor (x)); }
inline float hash (int a, int b)
{
    juce::uint32 h = (juce::uint32) a * 374761393u + (juce::uint32) b * 668265263u + 0x9e3779b9u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffffff) / (float) 0xffffff;
}

inline juce::Font mono (float size, bool b = true)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size, b ? juce::Font::bold : juce::Font::plain));
}
inline juce::Font serif (float size)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultSerifFontName(), size, juce::Font::bold));
}

// outline with the top-left and bottom-right corners cut at 45 degrees
inline juce::Path shape (juce::Rectangle<float> r, float cut = 12.f)
{
    const float c = juce::jmin (cut, r.getHeight() * 0.3f, r.getWidth() * 0.15f);
    juce::Path p;
    p.startNewSubPath (r.getX() + c, r.getY());
    p.lineTo (r.getRight(), r.getY());
    p.lineTo (r.getRight(), r.getBottom() - c);
    p.lineTo (r.getRight() - c, r.getBottom());
    p.lineTo (r.getX(), r.getBottom());
    p.lineTo (r.getX(), r.getY() + c);
    p.closeSubPath();
    return p;
}

inline void brackets (juce::Graphics& g, juce::Rectangle<float> f, float len, float th)
{
    g.drawLine (f.getX(), f.getY(), f.getX() + len, f.getY(), th);       g.drawLine (f.getX(), f.getY(), f.getX(), f.getY() + len, th);
    g.drawLine (f.getRight(), f.getY(), f.getRight() - len, f.getY(), th); g.drawLine (f.getRight(), f.getY(), f.getRight(), f.getY() + len, th);
    g.drawLine (f.getX(), f.getBottom(), f.getX() + len, f.getBottom(), th); g.drawLine (f.getX(), f.getBottom(), f.getX(), f.getBottom() - len, th);
    g.drawLine (f.getRight(), f.getBottom(), f.getRight() - len, f.getBottom(), th); g.drawLine (f.getRight(), f.getBottom(), f.getRight(), f.getBottom() - len, th);
}

// ---- soft emission: wide faint strokes under a hot core (cheap bloom) ----
inline void glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float w, float amt = 1.f)
{
    g.setColour (c.withMultipliedAlpha (0.07f * amt)); g.strokePath (p, juce::PathStrokeType (w * 6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c.withMultipliedAlpha (0.16f * amt)); g.strokePath (p, juce::PathStrokeType (w * 3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c.withMultipliedAlpha (amt));         g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c.interpolatedWith (juce::Colours::white, 0.6f).withMultipliedAlpha (0.8f * amt));
    g.strokePath (p, juce::PathStrokeType (juce::jmax (0.5f, w * 0.35f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

inline void glowLine (juce::Graphics& g, float x0, float y0, float x1, float y1, juce::Colour c, float w, float amt = 1.f)
{
    juce::Path p; p.startNewSubPath (x0, y0); p.lineTo (x1, y1);
    glowStroke (g, p, c, w, amt);
}

inline void glowDot (juce::Graphics& g, juce::Point<float> c, float r, juce::Colour col, float amt = 1.f)
{
    if (amt <= 0.01f) return;
    const float R = r * 5.f;
    juce::ColourGradient halo (col.withAlpha (0.45f * amt), c.x, c.y, col.withAlpha (0.f), c.x + R, c.y, true);
    halo.addColour (0.25, col.withAlpha (0.18f * amt));
    g.setGradientFill (halo);
    g.fillEllipse (c.x - R, c.y - R, R * 2.f, R * 2.f);
    g.setColour (col.withMultipliedAlpha (amt));
    g.fillEllipse (c.x - r, c.y - r, r * 2.f, r * 2.f);
    g.setColour (juce::Colours::white.withAlpha (0.85f * amt));
    g.fillEllipse (c.x - r * 0.45f, c.y - r * 0.45f, r * 0.9f, r * 0.9f);
}

// soft rectangular halo around an emissive shape
inline void glowRect (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float amt = 1.f)
{
    for (int k = 4; k >= 1; --k)
    {
        g.setColour (c.withAlpha (0.06f * amt));
        g.fillRoundedRectangle (r.expanded (k * 2.2f), 2.f + k * 2.2f);
    }
}

inline void halftone (juce::Graphics& g, juce::Rectangle<float> area, float dot, float alpha, float step = 4.f)
{
    g.setColour (juce::Colours::black.withAlpha (alpha));
    for (float y = area.getY(); y < area.getBottom(); y += step)
        for (float x = area.getX() + (((int) ((y - area.getY()) / step)) % 2) * step * 0.5f; x < area.getRight(); x += step)
            g.fillEllipse (x - dot * 0.5f, y - dot * 0.5f, dot, dot);
}

inline void screw (juce::Graphics& g, juce::Point<float> c, float r, float ang)
{
    g.setColour (inkC); g.fillEllipse (c.x - r - 1.f, c.y - r - 1.f, (r + 1.f) * 2.f, (r + 1.f) * 2.f);
    g.setColour (slateHi); g.fillEllipse (c.x - r, c.y - r, r * 2.f, r * 2.f);
    juce::Path sh; sh.addPieSegment (c.x - r, c.y - r, r * 2.f, r * 2.f, 0.6f, 3.7f, 0.f);
    g.setColour (slateLo); g.fillPath (sh);
    g.setColour (inkC);
    g.drawLine (c.x - std::cos (ang) * r * 0.75f, c.y - std::sin (ang) * r * 0.75f, c.x + std::cos (ang) * r * 0.75f, c.y + std::sin (ang) * r * 0.75f, 1.3f);
    g.setColour (spec.withAlpha (0.9f)); g.fillEllipse (c.x - r * 0.55f, c.y - r * 0.65f, r * 0.5f, r * 0.4f);
}

inline juce::String code (int seed)
{
    static const char* tags[] { "AUTO DRIVE", "SYNC LINE", "FLOW CTRL", "DRIVE UNIT", "LOOP GATE", "VECT ARRAY", "NAV GRID", "SIG PATH" };
    return juce::String (tags[(seed * 5 + 3) % 8]) + "  " + juce::String (100 + (seed * 37) % 900) + " EF";
}
} // namespace ck

// A recessed screen frame (light bevel, ink edges) around a black display, as in a cockpit dash
inline void drawScreenBezel (juce::Graphics& g, juce::Rectangle<float> scr, float bevel = 5.f)
{
    using namespace ck;
    auto o = scr.expanded (bevel);
    g.setColour (inkC); g.fillRect (o.expanded (1.5f));
    g.setColour (bevelLo); g.fillRect (o);
    juce::Path lit;   // picture-frame bevel: lit facets top / left
    lit.startNewSubPath (o.getX(), o.getBottom());
    lit.lineTo (o.getX(), o.getY()); lit.lineTo (o.getRight(), o.getY());
    lit.lineTo (scr.getRight(), scr.getY()); lit.lineTo (scr.getX(), scr.getY()); lit.lineTo (scr.getX(), scr.getBottom());
    lit.closeSubPath();
    g.setColour (slateHi); g.fillPath (lit);
    g.setColour (spec.withAlpha (0.7f));
    g.drawLine (o.getX() + 3.f, o.getY() + 1.5f, o.getX() + o.getWidth() * 0.45f, o.getY() + 1.5f, 1.2f);
    g.setColour (inkC); g.drawRect (scr.expanded (0.5f), 1.4f);
    g.setColour (screen); g.fillRect (scr);
}

// Static part of a plate (cached): bezel facets, cel shading, screentone, seam, screws, stencil code.
inline void renderCockpitPlate (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, int seed)
{
    using namespace ck;
    auto outer = shape (r);
    const float bw = 6.f;
    auto inR = r.reduced (bw);
    auto inner = shape (inR, 8.f);
    g.setColour (inkC);
    g.strokePath (outer, juce::PathStrokeType (3.f));
    g.setColour (slateLo); g.fillPath (outer);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (outer);
        juce::Path lit;
        lit.startNewSubPath (r.getX(), r.getBottom() + 50.f);
        lit.lineTo (r.getX(), r.getY()); lit.lineTo (r.getRight() + 50.f, r.getY());
        lit.lineTo (inR.getRight(), inR.getY()); lit.lineTo (inR.getX(), inR.getY()); lit.lineTo (inR.getX(), inR.getBottom());
        lit.closeSubPath();
        g.setColour (slateLit); g.fillPath (lit);
        juce::Path tab;   // accent stripe on the top bevel
        tab.addQuadrilateral (r.getX() + 22.f, r.getY() + 1.f, r.getX() + 96.f, r.getY() + 1.f, r.getX() + 92.f, r.getY() + 5.f, r.getX() + 18.f, r.getY() + 5.f);
        g.setColour (accent); g.fillPath (tab);
        g.setColour (inkC); g.strokePath (tab, juce::PathStrokeType (0.8f));
    }
    g.setColour (slate); g.fillPath (inner);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (inner);
        // hard cast shadow from the bezel along the top and left (cel band with a 45 degree end)
        const float sw = juce::jmin (14.f, inR.getHeight() * 0.12f);
        juce::Path cast;
        cast.startNewSubPath (inR.getX(), inR.getY());
        cast.lineTo (inR.getRight(), inR.getY());
        cast.lineTo (inR.getRight() - sw, inR.getY() + sw);
        cast.lineTo (inR.getX() + sw, inR.getY() + sw);
        cast.lineTo (inR.getX() + sw, inR.getBottom() - sw);
        cast.lineTo (inR.getX(), inR.getBottom());
        cast.closeSubPath();
        g.setColour (slateShade); g.fillPath (cast);
        juce::Path sheen;   // one lighter diagonal slab
        const float sx = inR.getX() + inR.getWidth() * (0.55f + 0.2f * hash (seed, 1));
        sheen.addQuadrilateral (sx, inR.getY(), sx + inR.getWidth() * 0.16f, inR.getY(), sx + inR.getWidth() * 0.08f, inR.getBottom(), sx - inR.getWidth() * 0.08f, inR.getBottom());
        g.setColour (juce::Colours::white.withAlpha (0.035f)); g.fillPath (sheen);
        {   // screentone in the shaded bottom-right corner
            juce::Graphics::ScopedSaveState s2 (g);
            juce::Path tri;
            const float tw = juce::jmin (inR.getWidth() * 0.5f, inR.getHeight() * 1.4f);
            tri.addTriangle (inR.getRight(), inR.getBottom() - tw * 0.65f, inR.getRight(), inR.getBottom(), inR.getRight() - tw, inR.getBottom());
            g.reduceClipRegion (tri);
            halftone (g, inR.withTrimmedLeft (inR.getWidth() - tw), 1.3f, 0.22f, 4.f);
        }
        const float seamX = inR.getX() + inR.getWidth() * (0.3f + 0.4f * hash (seed, 2));
        g.setColour (inkC.withAlpha (0.55f)); g.drawVerticalLine ((int) seamX, inR.getY() + sw, inR.getBottom());
        g.setColour (slateHi.withAlpha (0.35f)); g.drawVerticalLine ((int) seamX + 1, inR.getY() + sw, inR.getBottom());
    }
    g.setColour (inkC); g.strokePath (inner, juce::PathStrokeType (1.6f));
    g.setColour (inkC); g.strokePath (outer, juce::PathStrokeType (2.4f));
    g.setColour (spec.withAlpha (0.85f));   // specular glints on the lit bevel
    g.drawLine (r.getX() + 104.f, r.getY() + 2.f, r.getX() + juce::jmax (140.f, r.getWidth() * 0.32f), r.getY() + 2.f, 1.3f);
    g.drawLine (r.getX() + 2.f, r.getY() + 22.f, r.getX() + 2.f, r.getY() + juce::jmin (r.getHeight() * 0.4f, 70.f), 1.1f);
    screw (g, { r.getRight() - 4.f, r.getY() + 4.f }, 2.4f, 0.4f + seed);
    screw (g, { r.getX() + 4.f, r.getBottom() - 4.f }, 2.4f, 1.3f + seed);
    g.setColour (stencil.withAlpha (0.75f));
    g.setFont (ck::mono (7.f));
    g.drawText (code (seed), juce::Rectangle<float> (r.getX() + 14.f, r.getBottom() - 6.5f, 160.f, 7.f), juce::Justification::centredLeft);
}

// Live lamps on the bottom bezel: a red beat LED cluster and lime level dashes, with bloom
inline void drawCockpitLamps (juce::Graphics& g, juce::Rectangle<float> r, const FxLook* look, const SkinState& s)
{
    using namespace ck;
    FxLook none;
    const FxLook& L = look != nullptr ? *look : none;
    const double beat = look != nullptr ? L.beat : s.time * 2.0;
    const float lit = std::exp (-frac (beat) * 7.f);
    const float y = r.getBottom() - 3.2f, x0 = r.getRight() - 86.f;
    for (int i = 0; i < 3; ++i)
        glowDot (g, { x0 + i * 7.f, y }, 1.7f, red, i == (int) (frac (beat / 4.0) * 3.f) ? 0.35f + 0.65f * lit : 0.25f);
    const int n = (int) std::ceil (juce::jlimit (0.f, 1.f, L.level * 1.4f + L.energy() * 0.4f) * 4.f);
    for (int i = 0; i < 4; ++i)
    {
        const auto c = i == 3 ? orange : lime;
        juce::Rectangle<float> d (x0 + 26.f + i * 12.f, y - 1.2f, 8.f, 2.4f);
        if (i < n) { glowRect (g, d, c, 0.8f); g.setColour (c); g.fillRect (d); g.setColour (juce::Colours::white.withAlpha (0.7f)); g.fillRect (d.reduced (1.5f, 0.8f)); }
        else { g.setColour (c.withAlpha (0.18f)); g.fillRect (d); }
    }
}

//==============================================================================
// CRT display: the deck's effects as looping science-film graphics.
class VisScreen : public juce::Component
{
public:
    VisScreen (const SkinState& s, juce::Colour accent, int seed) : skin (s), accent (accent), seed (seed)
    { setInterceptsMouseClicks (false, false); }
    void setLook (const FxLook* l) { look = l; }
    void setLabel (const juce::String& s) { label = s; }
    bool compact = false;

    void paint (juce::Graphics& g) override
    {
        using namespace ck;
        auto r = getLocalBounds().toFloat();
        const float bz = compact ? 3.f : 4.f;
        drawScreenBezel (g, r.reduced (bz + 1.5f), bz);
        auto f = r.reduced (bz + 1.5f);
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (f.toNearestInt());
        FxLook none;
        const FxLook& L = look != nullptr ? *look : none;
        const double beat = look != nullptr ? L.beat : skin.time * 2.0;

        struct Layer { int kind; float amt; };
        Layer ls[] { { 0, juce::jmax (L.v[vLoop], L.v[vRepeat]) }, { 1, juce::jmax (L.v[vDistort], L.v[vMelt]) },
                     { 2, juce::jmax (L.v[vGlitch], L.mash) }, { 3, juce::jmax (L.v[vTime], L.v[vPing]) },
                     { 4, juce::jmax (L.v[vReverb], L.v[vFreeze]) }, { 5, L.v[vPitch] }, { 6, juce::jmax (L.v[vChop], L.v[vGate]) } };
        std::stable_sort (std::begin (ls), std::end (ls), [] (const Layer& a, const Layer& b) { return a.amt > b.amt; });

        // quadrant rules, as on the lab monitors
        const float qx = f.getX() + f.getWidth() * (compact ? 0.5f : 0.6f), qy = f.getY() + f.getHeight() * (compact ? 0.5f : 0.16f);
        g.setColour (cyan.withAlpha (0.5f));
        g.drawHorizontalLine ((int) qy, f.getX(), f.getRight());
        g.drawVerticalLine ((int) qx, f.getY(), f.getBottom());

        int shown = 0;
        const int maxLayers = compact ? 1 : 3;
        for (auto& l : ls)
        {
            if (l.amt < 0.03f || shown >= maxLayers) continue;
            const float a = juce::jlimit (0.f, 1.f, 0.45f + l.amt) * (shown == 0 ? 1.f : 0.8f);
            auto area = shown == 0 ? (compact ? f : f.withRight (qx).withTop (qy))
                                   : (shown == 1 ? f.withLeft (qx).withTop (qy).withBottom (f.getCentreY() + f.getHeight() * 0.18f)
                                                 : f.withLeft (qx).withTop (f.getCentreY() + f.getHeight() * 0.18f));
            if (! compact) area = area.withTrimmedBottom (shown == 2 ? 20.f : (shown == 0 ? 20.f : 0.f));
            drawLayer (g, l.kind, area.reduced (compact ? 2.f : 6.f), L, beat, a);
            ++shown;
        }
        if (shown == 0) drawStandby (g, f, L, beat);
        if (! compact) drawSequence (g, f, beat);

        // callout tag on each chop / glitch hit: a leader line to a zoom tile
        if (! compact && L.eventAge < 0.8f && L.eventCount > 0)
        {
            const float life = 1.f - L.eventAge / 0.8f;
            const float px = f.getX() + 10.f + juce::jlimit (0.f, 1.f, L.eventPos) * (qx - f.getX() - 20.f), py = f.getY() + f.getHeight() * 0.5f;
            const juce::Rectangle<float> box (qx + 10.f + (L.eventCount % 2) * 40.f, qy + 8.f + (L.eventCount % 3) * 22.f, 44.f, 32.f);
            g.setColour (spec.withAlpha (life));
            g.drawLine (px, py, box.getX(), box.getCentreY(), 1.f);
            g.fillRect (px - 2.f, py - 2.f, 4.f, 4.f);
            g.setColour (juce::Colours::black.withAlpha (life)); g.fillRect (box);
            drawHeat (g, box.reduced (2.f), (float) L.eventCount * 0.37f, seed + L.eventCount, life, 0.5f);
            g.setColour (spec.withAlpha (life)); g.drawRect (box, 1.f);
        }
        if (label.isNotEmpty())
        {
            g.setFont (mono (compact ? 7.f : 9.f));
            g.setColour (cyan.withAlpha (0.85f));
            g.drawText (label, f.reduced (5.f, 2.f).removeFromTop (compact ? 9.f : 11.f), juce::Justification::centredLeft);
        }
        // CRT: scanlines, vignette, glass glint
        g.setColour (juce::Colours::black.withAlpha (0.18f));
        for (float y = f.getY(); y < f.getBottom(); y += 3.f) g.fillRect (f.getX(), y, f.getWidth(), 1.f);
        juce::ColourGradient vg (juce::Colours::transparentBlack, f.getCentreX(), f.getCentreY(), juce::Colours::black.withAlpha (0.5f),
                                 f.getX(), f.getY(), true);
        g.setGradientFill (vg); g.fillRect (f);
        g.setColour (juce::Colours::white.withAlpha (0.045f));
        g.fillEllipse (f.getX() - f.getWidth() * 0.2f, f.getY() - f.getHeight() * 0.9f, f.getWidth() * 0.9f, f.getHeight() * 1.2f);
    }

private:
    const SkinState& skin;
    juce::Colour accent;
    int seed;
    const FxLook* look = nullptr;
    juce::String label;
    juce::Path lattice;
    int latticeGen = -1;
    juce::Rectangle<float> latticeArea;

    static float vnoise (float x, float y, int s)
    {
        const int xi = (int) std::floor (x), yi = (int) std::floor (y);
        const float fx = x - xi, fy = y - yi;
        auto sm = [] (float t) { return t * t * (3.f - 2.f * t); };
        auto h = [s] (int a, int b) { return ck::hash (a * 73 + s, b * 151 + s * 7); };
        const float a = h (xi, yi), b = h (xi + 1, yi), c = h (xi, yi + 1), d = h (xi + 1, yi + 1);
        const float u = sm (fx), v = sm (fy);
        return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
    }

    // posterised heat map: pink ground, purple / green / tan / red bands, blue specks
    void drawHeat (juce::Graphics& g, juce::Rectangle<float> r, float t, int s, float a, float scale = 1.f)
    {
        using namespace ck;
        if (r.getWidth() < 4.f || r.getHeight() < 4.f) return;
        const int w = juce::jmax (8, (int) (r.getWidth() / 2.f)), h = juce::jmax (8, (int) (r.getHeight() / 2.f));
        juce::Image img (juce::Image::ARGB, w, h, false);
        {
            juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const float nx = x * 0.07f / scale, ny = y * 0.07f / scale;
                    const float n = 0.6f * vnoise (nx + t * 0.6f, ny - t * 0.3f, s) + 0.3f * vnoise (nx * 2.3f - t, ny * 2.3f, s + 3)
                                  + 0.1f * vnoise (nx * 6.f, ny * 6.f + t, s + 9);
                    const float spk = vnoise (nx * 3.f + 7.f, ny * 3.f + t * 0.2f, s + 21);
                    juce::Colour c = n < 0.4f ? pink : n < 0.48f ? purple : n < 0.55f ? green : n < 0.6f ? tan : red;
                    if (spk > 0.76f && n < 0.47f) c = blue;
                    bd.setPixelColour (x, y, c);
                }
        }
        g.setOpacity (a);
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        g.drawImage (img, r);
        g.setOpacity (1.f);
    }

    void drawLayer (juce::Graphics& g, int kind, juce::Rectangle<float> r, const FxLook& L, double beat, float a)
    {
        using namespace ck;
        const float pi = juce::MathConstants<float>::pi, pi2 = juce::MathConstants<float>::twoPi;
        switch (kind)
        {
            case 0:   // DNA helix, turning once per loop / repeat
            {
                const float ph = (L.v[vRepeat] > L.v[vLoop] ? L.repeatPhase : L.loopPhase) * pi2;
                const bool vertical = r.getHeight() > r.getWidth() * 0.9f;
                const float len = vertical ? r.getHeight() : r.getWidth();
                const float amp = (vertical ? r.getWidth() : r.getHeight()) * 0.32f;
                const float k = pi2 / juce::jmax (40.f, len * 0.5f);
                auto at = [&] (float t, float off) -> juce::Point<float>
                {
                    const float d = amp * std::sin (t * k + ph + off);
                    return vertical ? juce::Point<float> (r.getCentreX() + d, r.getY() + t) : juce::Point<float> (r.getX() + t, r.getCentreY() + d);
                };
                juce::Path s1, s2;
                for (float t = 0.f; t <= len; t += 3.f)
                {
                    auto p1 = at (t, 0.f), p2 = at (t, pi);
                    if (t == 0.f) { s1.startNewSubPath (p1); s2.startNewSubPath (p2); } else { s1.lineTo (p1); s2.lineTo (p2); }
                }
                static const char* base = "ATGC";
                g.setFont (mono (8.f));
                for (float t = 6.f; t < len; t += 10.f)
                {
                    auto p1 = at (t, 0.f), p2 = at (t, pi);
                    g.setColour (phos.withAlpha (0.5f * a));
                    g.drawLine (juce::Line<float> (p1, p2), 1.f);
                    if (p1.getDistanceFrom (p2) > 22.f)
                    {
                        g.setColour (spec.withAlpha (0.85f * a));
                        g.drawText (juce::String::charToString (base[(int) (hash ((int) t, seed) * 4.f) & 3]),
                                    juce::Rectangle<float> (8.f, 9.f).withCentre (p1 + (p2 - p1) * 0.3f), juce::Justification::centred);
                    }
                }
                glowStroke (g, s1, phos, 1.7f, a);
                glowStroke (g, s2, spec, 1.3f, a * 0.85f);
                break;
            }
            case 1:   // posterised heat map in a white frame with crosshairs
            {
                const float pulse = std::exp (-frac (beat) * 5.f);
                drawHeat (g, r, L.animTime * 0.35f + pulse * 0.08f, seed, a);
                g.setColour (spec.withAlpha (a)); g.drawRect (r, 1.2f);
                const float cx = r.getX() + r.getWidth() * (0.5f + 0.3f * std::sin (L.animTime * 0.3f)), cy = r.getY() + r.getHeight() * frac (beat / 4.0);
                g.drawVerticalLine ((int) cx, r.getY(), r.getBottom());
                g.setColour (red.withAlpha (0.9f * a));
                g.drawHorizontalLine ((int) cy, r.getX(), r.getRight());
                g.setColour (spec.withAlpha (a));
                for (int i = 0; i < 3; ++i) g.fillRect (r.getX() + r.getWidth() * hash (i, seed + 4) - 2.f, r.getY() + r.getHeight() * hash (i, seed + 5) - 2.f, 4.f, 4.f);
                break;
            }
            case 2:   // cyan wire lattice, re-grown on every glitch; red squares where hits land
            {
                const int gen = L.eventCount + (int) std::floor (beat);
                if (gen != latticeGen || r != latticeArea) buildLattice (r, gen);
                g.setColour (cyan.withAlpha (0.14f * a)); g.strokePath (lattice, juce::PathStrokeType (3.f));
                g.setColour (cyan.withAlpha (0.95f * a)); g.strokePath (lattice, juce::PathStrokeType (1.f));
                const int st = (int) std::floor (beat * 4.0);
                const float sz = juce::jlimit (5.f, 14.f, r.getHeight() * 0.08f);
                for (int i = 0; i < 4; ++i)
                {
                    juce::Rectangle<float> q (r.getX() + hash (st - i, seed + 8) * (r.getWidth() - sz), r.getY() + hash (st - i, seed + 9) * (r.getHeight() - sz), sz, sz);
                    glowRect (g, q, red, a / (1.f + i));
                    g.setColour (red.withAlpha (a / (1.f + i))); g.fillRect (q);
                }
                break;
            }
            case 3:   // neon route map: thick outlined lines with lights flowing at the warp speed, red stencil tags
            {
                const juce::Colour lc[] { pink, orange, lime.interpolatedWith (tan, 0.4f), spec, pink.brighter (0.2f) };
                g.setColour (sky.withAlpha (0.4f * a));
                for (int i = 0; i < 3; ++i)
                {
                    juce::Path blk;
                    const float bx = r.getX() + r.getWidth() * hash (i, seed + 30), by = r.getY() + r.getHeight() * hash (i, seed + 31);
                    blk.addQuadrilateral (bx, by, bx + 40.f, by - 10.f, bx + 55.f, by + 30.f, bx + 10.f, by + 40.f);
                    g.fillPath (blk);
                }
                for (int i = 0; i < 5; ++i)
                {
                    juce::Path p;
                    const float y0 = r.getY() + r.getHeight() * hash (i, seed + 40), y1 = r.getY() + r.getHeight() * hash (i, seed + 41);
                    const float xm = r.getX() + r.getWidth() * (0.2f + 0.6f * hash (i, seed + 42));
                    p.startNewSubPath (r.getX() - 10.f, y0);
                    p.lineTo (xm, y0);
                    p.quadraticTo (xm + 20.f, y0, xm + 30.f, (y0 + y1) * 0.5f);
                    p.lineTo (r.getRight() + 10.f, y1);
                    g.setColour (inkC.withAlpha (a)); g.strokePath (p, juce::PathStrokeType (6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    g.setColour (lc[i].withAlpha (a)); g.strokePath (p, juce::PathStrokeType (3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    const float tpos = frac (L.warpPhase * 0.2f + i * 0.23f + (L.v[vTime] < 0.03f ? beat * 0.25 : 0.0));
                    glowDot (g, p.getPointAlongPath (tpos * p.getLength()), 2.2f, lc[i], a);
                }
                const char* tags[] { "LOC", "A.D", "P.R", "DK-7" };
                g.setFont (serif (11.f));
                for (int i = 0; i < 2; ++i)
                {
                    juce::Rectangle<float> t (r.getX() + 6.f + r.getWidth() * 0.5f * i, r.getY() + 4.f + r.getHeight() * 0.55f * hash (i, seed + 50), 38.f, 14.f);
                    g.setColour (juce::Colours::black.withAlpha (a)); g.fillRect (t);
                    g.setColour (red.withAlpha (a)); g.drawText (tags[(i + seed) % 4], t, juce::Justification::centred);
                }
                if (L.v[vPing] > 0.03f)   // ping-pong: a marker bouncing wall to wall at the echo time
                {
                    const float ph = frac (beat / juce::jmax (0.0625f, L.pingBeats) * 0.5);
                    const float x = r.getX() + 6.f + (ph < 0.5f ? ph * 2.f : 2.f - ph * 2.f) * (r.getWidth() - 12.f);
                    glowDot (g, { x, r.getBottom() - 8.f }, 3.f, lime, a);
                }
                break;
            }
            case 4:   // warm tunnel with lamps flying past; freeze stops the flight
            {
                const auto c = r.getCentre();
                auto ex = juce::Rectangle<float> (r.getWidth() * 0.16f, r.getHeight() * 0.2f).withCentre (c);
                auto quad = [&] (juce::Point<float> a1, juce::Point<float> a2, juce::Point<float> b2, juce::Point<float> b1, juce::Colour col)
                { juce::Path p; p.addQuadrilateral (a1.x, a1.y, a2.x, a2.y, b2.x, b2.y, b1.x, b1.y); g.setColour (col.withMultipliedAlpha (a)); g.fillPath (p); };
                quad (r.getTopLeft(), r.getTopRight(), ex.getTopRight(), ex.getTopLeft(), juce::Colour (0xff6a2410));
                quad (r.getBottomLeft(), r.getBottomRight(), ex.getBottomRight(), ex.getBottomLeft(), juce::Colour (0xffb8501c));
                quad (r.getTopLeft(), r.getBottomLeft(), ex.getBottomLeft(), ex.getTopLeft(), juce::Colour (0xffd8662a));
                quad (r.getTopRight(), r.getBottomRight(), ex.getBottomRight(), ex.getTopRight(), juce::Colour (0xffc85a22));
                g.setColour (inkC.withAlpha (0.6f * a));
                for (auto p : { r.getTopLeft(), r.getTopRight(), r.getBottomLeft(), r.getBottomRight() })
                    g.drawLine (juce::Line<float> (p, p + (c - p) * 0.84f), 1.f);
                const float speed = L.v[vFreeze] > L.v[vReverb] ? 0.f : 0.25f;
                for (int i = 0; i < 6; ++i)
                {
                    const float z = frac (L.animTime * speed + i / 6.f);
                    const float sc = 0.16f + 0.84f * z * z;
                    auto rr = juce::Rectangle<float> (r.getWidth() * sc, r.getHeight() * sc).withCentre (c);
                    g.setColour (inkC.withAlpha (0.35f * a * z)); g.drawRect (rr, 1.f);
                    glowDot (g, { rr.getX() + rr.getWidth() * 0.06f, rr.getCentreY() - rr.getHeight() * 0.12f }, 1.2f + 2.f * z, spec, a * z);
                    glowDot (g, { rr.getRight() - rr.getWidth() * 0.06f, rr.getCentreY() - rr.getHeight() * 0.12f }, 1.2f + 2.f * z, spec, a * z);
                }
                juce::Path stripe;
                stripe.addQuadrilateral (c.x - 3.f, ex.getBottom(), c.x + 3.f, ex.getBottom(), c.x + r.getWidth() * 0.12f, r.getBottom(), c.x - r.getWidth() * 0.12f, r.getBottom());
                g.setColour (juce::Colour (0xfff0d8c0).withAlpha (a)); g.fillPath (stripe);
                glowRect (g, ex, juce::Colour (0xfffff4e0), a * 1.5f);
                g.setColour (juce::Colour (0xfffffaf0).withAlpha (a)); g.fillRect (ex);
                break;
            }
            case 5:   // navy compass panel: needle = semitones heard
            {
                g.setColour (navy.withAlpha (0.9f * a)); g.fillRect (r);
                const auto c = r.getCentre();
                const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.4f;
                g.setColour (green.withAlpha (0.85f * a));
                g.fillRect (juce::Rectangle<float> (R * 1.1f, R * 0.8f).withCentre (c.translated (R * 0.15f, -R * 0.1f)));
                const float ang = juce::jlimit (-1.f, 1.f, L.semis / 12.f) * pi * 0.5f;
                auto ln = [&] (float an, float len) { glowLine (g, c.x - std::sin (an) * len, c.y + std::cos (an) * len, c.x + std::sin (an) * len, c.y - std::cos (an) * len, cyan, 1.2f, a); };
                ln (ang, R * 1.1f);
                ln (ang + 1.2f, R * 1.3f);
                g.setFont (mono (10.f));
                g.setColour (cyan.withAlpha (a));
                const char* nesw = "NESW";
                for (int i = 0; i < 4; ++i)
                {
                    const float an = ang + i * juce::MathConstants<float>::halfPi;
                    g.drawText (juce::String::charToString (nesw[i]), juce::Rectangle<float> (12.f, 12.f).withCentre ({ c.x + std::sin (an) * R * 1.2f, c.y - std::cos (an) * R * 1.2f }), juce::Justification::centred);
                }
                g.drawText ((L.semis >= 0 ? "+" : "") + juce::String (L.semis, 1) + " ST", r.reduced (4.f).removeFromBottom (12.f), juce::Justification::centredRight);
                break;
            }
            case 6:   // code table: a red box steps through the cells on 16ths
            {
                const int cols = r.getWidth() > 160.f ? 4 : 2, rows = 4;
                const float cw = r.getWidth() / cols, rh = r.getHeight() / rows;
                g.setColour (spec.withAlpha (0.8f * a));
                g.drawRect (r, 1.f);
                for (int i = 1; i < cols; ++i) g.drawVerticalLine ((int) (r.getX() + i * cw), r.getY(), r.getBottom());
                for (int j = 1; j < rows; ++j) g.drawHorizontalLine ((int) (r.getY() + j * rh), r.getX(), r.getRight());
                static const char* nt = "UCAG";
                g.setFont (mono (juce::jlimit (7.f, 10.f, rh * 0.36f)));
                for (int i = 0; i < cols; ++i)
                    for (int j = 0; j < rows; ++j)
                    {
                        juce::String s3;
                        for (int k = 0; k < 3; ++k) s3 << nt[(int) (hash (i * 9 + j * 3 + k, seed) * 4.f) & 3];
                        g.drawText (s3, juce::Rectangle<float> (r.getX() + i * cw, r.getY() + j * rh, cw, rh), juce::Justification::centred);
                    }
                const int st = (int) std::floor (beat * 4.0);
                const int cell = (int) (hash (st, seed + 60) * cols * rows) % (cols * rows);
                auto q = juce::Rectangle<float> (r.getX() + (cell % cols) * cw, r.getY() + (cell / cols) * rh, cw, rh).reduced (3.f);
                glowRect (g, q, red, a);
                g.setColour (red.withAlpha (a)); g.drawRect (q, 1.8f);
                break;
            }
            default: break;
        }
    }

    void buildLattice (juce::Rectangle<float> r, int gen)
    {
        latticeGen = gen; latticeArea = r;
        lattice.clear();
        const float cell = juce::jmax (7.f, r.getWidth() / 30.f);
        const int nx = (int) (r.getWidth() / cell) + 1, ny = (int) (r.getHeight() / cell) + 1;
        auto pt = [&] (int i, int j)
        {
            return juce::Point<float> (r.getX() + (i + 0.5f * (ck::hash (i * 31 + gen, j) - 0.5f) + 0.5f) * cell,
                                       r.getY() + (j + 0.5f * (ck::hash (i, j * 17 + gen) - 0.5f) + 0.5f) * cell);
        };
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j < ny; ++j)
            {
                if (vnoise (i * 0.2f, j * 0.2f + gen * 0.15f, seed + 77) < 0.4f) continue;   // the net clumps into colonies
                const auto p = pt (i, j);
                if (ck::hash (i + gen, j * 3) < 0.75f) { lattice.startNewSubPath (p); lattice.lineTo (pt (i + 1, j)); }
                if (ck::hash (i * 5, j + gen) < 0.7f) { lattice.startNewSubPath (p); lattice.lineTo (pt (i, j + 1)); }
                if (ck::hash (i + 3, j + gen * 2) < 0.2f) { lattice.startNewSubPath (p); lattice.lineTo (p.translated (cell * 0.4f, -cell * 0.5f)); }
            }
    }

    void drawStandby (juce::Graphics& g, juce::Rectangle<float> f, const FxLook& L, double beat)
    {
        using namespace ck;
        if (compact)
        {
            // idle blip: a dot sweeping the rules once per bar
            const float x = f.getX() + 4.f + frac (beat / 4.0) * (f.getWidth() - 8.f);
            glowDot (g, { x, f.getCentreY() }, 1.6f, lime, 0.4f + 0.6f * std::exp (-frac (beat) * 6.f));
            const float lv = juce::jlimit (0.f, 1.f, L.level * 1.3f);
            if (lv > 0.01f) glowLine (g, f.getX() + 4.f, f.getBottom() - 5.f, f.getX() + 4.f + (f.getWidth() - 8.f) * lv, f.getBottom() - 5.f, lime, 1.2f, 0.8f);
            return;
        }
        {
            juce::Graphics::ScopedSaveState ss (g);   // slanted stencil readout, like an idle dash
            g.addTransform (juce::AffineTransform::rotation (-0.1f, f.getCentreX(), f.getCentreY()));
            g.setColour (stencil.withAlpha (0.6f));
            g.setFont (juce::Font (juce::FontOptions (compact ? 11.f : 24.f, juce::Font::bold)).withExtraKerningFactor (0.1f));
            g.drawText ("STAND BY", f.reduced (compact ? 6.f : 14.f).withTrimmedBottom (f.getHeight() * 0.4f), juce::Justification::centredLeft);
            if (! compact)
            {
                g.setFont (mono (17.f));
                g.drawText (juce::String::formatted ("%03d", ((int) std::floor (beat / 4.0) % 1000 + 1000) % 1000) + "  EF",
                            f.reduced (14.f).withTrimmedTop (f.getHeight() * 0.36f).withTrimmedBottom (f.getHeight() * 0.22f), juce::Justification::centredLeft);
            }
        }
        const float lv = juce::jlimit (0.f, 1.f, L.level * 1.3f);
        if (lv > 0.01f) glowLine (g, f.getX() + 8.f, f.getBottom() - (compact ? 6.f : 24.f), f.getX() + 8.f + (f.getWidth() - 16.f) * lv, f.getBottom() - (compact ? 6.f : 24.f), lime, 1.5f, 0.8f);
    }

    // sequence string along the bottom, underlined, the current step boxed
    void drawSequence (juce::Graphics& g, juce::Rectangle<float> f, double beat)
    {
        using namespace ck;
        const int st = (int) std::floor (beat * 4.0);
        const float cw = 7.f;
        const int n = (int) ((f.getWidth() - 16.f) / cw);
        const float y = f.getBottom() - 15.f;
        g.setFont (mono (9.f));
        static const char* glyph = "ACGT";
        for (int i = 0; i < n; ++i)
        {
            const int s2 = st - n + 1 + i;
            g.setColour (spec.withAlpha (0.35f + 0.5f * (float) i / (float) n));
            g.drawText (juce::String::charToString (glyph[(int) (hash (s2, seed) * 4.f) & 3]), juce::Rectangle<float> (f.getX() + 8.f + i * cw, y, cw, 10.f), juce::Justification::centred);
        }
        g.setColour (spec.withAlpha (0.5f));
        g.drawHorizontalLine ((int) (y + 11.f), f.getX() + 8.f, f.getX() + 8.f + n * cw);
        g.setColour (red);
        g.drawRect (f.getX() + 8.f + (n - 1) * cw - 1.f, y - 1.f, cw + 2.f, 12.f, 1.f);
    }
};

// Board background: the dark cabin behind the panels, with lab-monitor rules and red dash LEDs
inline void drawCockpitBackground (juce::Graphics& g, juce::Rectangle<float> r, const SkinState& s)
{
    using namespace ck;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff141a28), r.getCentreX(), r.getY(), juce::Colour (0xff05070c), r.getCentreX(), r.getBottom(), false));
    g.fillRect (r);
    g.setColour (cyan.withAlpha (0.06f));
    for (float x = r.getX(); x < r.getRight(); x += 48.f) g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
    for (float y = r.getY(); y < r.getBottom(); y += 48.f) g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
    for (int i = 0; i < 6; ++i)
        glowDot (g, { r.getX() + r.getWidth() * hash (i, 3), r.getY() + r.getHeight() * hash (i, 4) }, 1.6f, red, 0.5f + 0.5f * std::sin ((float) s.time * 1.3f + i));
}

// Over everything: soft haze from above, vignette, and a glowing target reticle on whatever you just moved
inline void drawCockpitOverlay (juce::Graphics& g, juce::Rectangle<float> r, const SkinState& s)
{
    using namespace ck;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffbfe8ff).withAlpha (0.06f), r.getCentreX(), r.getY(), juce::Colours::transparentWhite, r.getCentreX(), r.getY() + r.getHeight() * 0.45f, false));
    g.fillRect (r);
    juce::ColourGradient vg (juce::Colours::transparentBlack, r.getCentreX(), r.getCentreY(), juce::Colours::black.withAlpha (0.3f), r.getX(), r.getY(), true);
    g.setGradientFill (vg); g.fillRect (r);
    for (auto& pg : s.pings)
    {
        const float life = 1.f - pg.age / 0.9f;
        if (life <= 0.f) continue;
        const float d = pg.radius + 6.f + pg.age * 30.f;
        const auto q = juce::Rectangle<float> (d * 2.f, d * 2.f).withCentre (pg.pos);
        g.setColour (lime.withAlpha (0.18f * life)); brackets (g, q, 6.f, 4.f);
        g.setColour (lime.withAlpha (0.9f * life)); brackets (g, q, 6.f, 1.3f);
    }
}

// Manga knob: inked cylinder, two-tone cel shading with a hard terminator, specular glint, recessed LCD cap
// showing the value, and a glowing value arc.
inline void drawCockpitKnob (juce::Graphics& g, juce::Point<float> c, float ar, float a0, float a1, float ang, juce::Colour accent, const juce::String& val)
{
    using namespace ck;
    juce::Path track, v;
    track.addCentredArc (c.x, c.y, ar, ar, 0, a0, a1, true);
    v.addCentredArc (c.x, c.y, ar, ar, 0, a0, ang, true);
    g.setColour (inkC); g.strokePath (track, juce::PathStrokeType (4.f));
    if (ang > a0 + 0.01f) glowStroke (g, v, accent, 2.4f, 1.f);
    const float fr = ar - 4.f;
    g.setColour (inkC.withAlpha (0.7f)); g.fillEllipse (c.x - fr + 1.5f, c.y - fr + 2.5f, fr * 2.f, fr * 2.f);
    g.setColour (inkC); g.fillEllipse (c.x - fr - 1.2f, c.y - fr - 1.2f, fr * 2.f + 2.4f, fr * 2.f + 2.4f);
    g.setColour (slateLo); g.fillEllipse (c.x - fr, c.y - fr, fr * 2.f, fr * 2.f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path disc; disc.addEllipse (c.x - fr, c.y - fr, fr * 2.f, fr * 2.f);
        g.reduceClipRegion (disc);
        juce::Path lit;   // lit half: hard diagonal terminator
        lit.addTriangle (c.x - fr * 2.f, c.y - fr * 2.f, c.x + fr * 1.4f, c.y - fr * 2.f, c.x - fr * 2.f, c.y + fr * 1.4f);
        g.setColour (slateHi); g.fillPath (lit);
        juce::Path mid; mid.addTriangle (c.x + fr * 1.4f, c.y - fr * 2.f, c.x - fr * 2.f, c.y + fr * 1.4f, c.x + fr * 0.5f, c.y + fr * 0.5f);
        g.setColour (slate); g.fillPath (mid);
    }
    const float cr = fr * 0.58f;
    const juce::Point<float> p0 (c.x + std::sin (ang) * cr, c.y - std::cos (ang) * cr), p1 (c.x + std::sin (ang) * (fr - 1.5f), c.y - std::cos (ang) * (fr - 1.5f));
    g.setColour (inkC); g.drawLine (juce::Line<float> (p0, p1), 3.6f);
    g.setColour (accent.brighter (0.3f)); g.drawLine (juce::Line<float> (p0, p1), 1.8f);
    g.setColour (inkC); g.fillEllipse (c.x - cr - 1.f, c.y - cr - 1.f, cr * 2.f + 2.f, cr * 2.f + 2.f);
    g.setColour (screen); g.fillEllipse (c.x - cr, c.y - cr, cr * 2.f, cr * 2.f);
    g.setColour (slateLit.withAlpha (0.6f));
    juce::Path lip; lip.addCentredArc (c.x, c.y, cr + 0.5f, cr + 0.5f, 0, juce::MathConstants<float>::pi * 0.25f, juce::MathConstants<float>::pi * 1.25f, true);
    g.strokePath (lip, juce::PathStrokeType (1.f));
    g.setColour (spec.withAlpha (0.95f));
    g.fillEllipse (c.x - fr * 0.78f, c.y - fr * 0.78f, fr * 0.26f, fr * 0.2f);
    if (cr < 6.f) return;
    g.setColour (phos);
    g.setFont (mono (juce::jlimit (7.f, 11.f, cr * 0.62f)));
    g.drawFittedText (val, juce::Rectangle<float> (c.x - cr, c.y - 5.f, cr * 2.f, 11.f).toNearestInt(), juce::Justification::centred, 1, 0.4f);
}

// Manga key: inked slate cap with a lit top lip and dark lower lip; when on it glows like a dash lamp
inline void drawCockpitKey (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool on, bool over, bool down)
{
    using namespace ck;
    if (down) r.translate (0.f, 1.f);
    auto p = shape (r, 4.f);
    g.setColour (inkC);
    if (! down) g.fillPath (shape (r.translated (1.f, 2.f), 4.f));
    if (on) glowRect (g, r, c, 1.2f);
    g.setColour (inkC); g.strokePath (p, juce::PathStrokeType (2.2f));
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (p);
        if (on)
        {
            g.setColour (c.darker (0.25f)); g.fillRect (r);
            // emissive core: bright band through the middle, like a lit lamp lens
            g.setGradientFill (juce::ColourGradient (c.brighter (0.5f), r.getCentreX(), r.getCentreY(), c.withAlpha (0.f), r.getCentreX(), r.getY() - 2.f, false));
            g.fillRect (r.withTrimmedBottom (r.getHeight() * 0.5f));
            g.setGradientFill (juce::ColourGradient (c.brighter (0.5f), r.getCentreX(), r.getCentreY(), c.withAlpha (0.f), r.getCentreX(), r.getBottom() + 2.f, false));
            g.fillRect (r.withTrimmedTop (r.getHeight() * 0.5f));
            g.setColour (juce::Colours::white.withAlpha (0.5f));
            g.fillRect (r.reduced (r.getWidth() * 0.15f, 0.f).withHeight (1.2f).withCentre (r.getCentre()));
        }
        else
        {
            g.setColour (over ? key.brighter (0.12f) : key); g.fillRect (r);
            g.setColour (down ? slateLo : keyEdge); g.fillRect (r.withHeight (3.f));
            g.setColour (down ? keyEdge : slateLo); g.fillRect (r.withTop (r.getBottom() - 4.f));
            g.setColour (spec.withAlpha (0.8f)); g.drawLine (r.getX() + 5.f, r.getY() + 1.f, r.getX() + juce::jmin (r.getWidth() * 0.35f, 20.f), r.getY() + 1.f, 1.f);
        }
    }
    g.setColour (inkC); g.strokePath (p, juce::PathStrokeType (1.4f));
}

// Sequencer step: dark well when empty, glowing lamp when set
inline void drawCockpitStep (juce::Graphics& g, juce::Rectangle<float> cell, bool on, juce::Colour col, bool beatStart, bool playing)
{
    using namespace ck;
    if (on)
    {
        glowRect (g, cell, col, 0.9f);
        g.setColour (col); g.fillRect (cell);
        g.setColour (juce::Colours::white.withAlpha (0.4f)); g.fillRect (cell.reduced (cell.getWidth() * 0.2f, cell.getHeight() * 0.38f));
        g.setColour (inkC); g.drawRect (cell, 1.f);
    }
    else
    {
        g.setColour (inkC); g.fillRect (cell);
        g.setColour (beatStart ? slateHi : slateShade); g.drawRect (cell.reduced (1.f), 1.f);
    }
    if (playing)
    {
        g.setColour (on ? spec : col);
        brackets (g, cell.expanded (1.5f), juce::jmin (4.f, cell.getWidth() * 0.35f), 1.4f);
    }
}
} // namespace ui

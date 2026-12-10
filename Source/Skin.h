#pragma once
#include <unordered_map>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <map>
#include <tuple>

// Skins: Gonzo (acid blotter paper + pill knobs), Rainbro (rainbow steel + stars), Sewerpunx (rust, slime, cables),
// Soppy Forest (bark, moss, mushrooms, reacts to the audio), Ink (plain). Everything is drawn in code (no image assets).
namespace ui
{
const juce::Colour bg { 0xff0d0e12 }, plate1 { 0xff2c3039 }, plate2 { 0xff16181e }, panel2 { 0xff2a2e37 },
    text { 0xffeef0f6 }, dim { 0xff9096a4 }, ink { 0xff000000 };
inline juce::Colour deckCol[4] { juce::Colour (0xffff3b30), juce::Colour (0xff3d8bff), juce::Colour (0xff3fd16b), juce::Colour (0xffffcc29) };   // red, blue, green, yellow
const juce::Colour learn { 0xffffd84a }, rec { 0xffff3b3b }, fxCol { 0xffff9a3c };
// Stem colours follow the frequency scale: bass red -> drums amber -> vocals GREEN -> music blue
const juce::Colour stemCol[] { juce::Colour (0xff39ff7a), juce::Colour (0xffffcc29), juce::Colour (0xffff3d4d), juce::Colour (0xff4a8dff) };

// Values are saved in the session, so new skins are appended (inkPlain keeps its old number).
// Cockpit is the UI; the other skins are archived (kept in code, not selectable) for later.
enum Skin { gonzo = 0, rainbro = 1, inkPlain = 2, sewerpunx = 3, forest = 4, cockpit = 5 };

// Meltdown: how hard each kind of effect is hitting a deck (0..1, already scaled by the deck's level)
enum Vis { vMelt, vGlitch, vChop, vTime, vDistort, vRepeat, vFreeze, vReverb, vPing, vGate, vPitch, vLoop, numVis };
struct FxLook
{
    float v[numVis] {};          // intensity of each look, from what the engine is really doing
    float level = 0.f;
    double beat = 0.0;
    bool reverse = false;        // deck's Rev toggle: the visuals run backwards
    float animTime = 0.f;        // this plate's own clock (backwards when reversed, slowed by freeze)
    float speed = 1.f;           // signed playback speed vs. normal
    float semis = 0.f;           // pitch heard right now
    float warpPhase = 0.f;       // integral of speed: waves travel with the playhead
    float loopPhase = 0.f, repeatPhase = 0.f;
    float pingBeats = 0.75f;
    float stutterLen = 0.25f;    // glitch size, 0..1
    int event = 0;               // Deck::OverKind currently heard
    int eventCount = 0;
    float eventAge = 10.f, eventPos = 0.f;
    bool eventKindChop = false;
    float activity = 0.f;        // how much this plate's controls are being moved right now (decays)
    float mash = 0.f;            // data-mash corruption heard right now
    float drive = 0.f;           // how hard the effects on this plate are working right now (0..1.5)
    float energy() const { return activity + drive; }   // what animations scale with: your moves + the effects
};

// "A control just moved": where (board coordinates), how much, how long ago. Drives tracers, ripples,
// dancing mushrooms, twitching cables and star bursts.
struct Ping
{
    juce::Point<float> pos;
    float amt = 0.f, age = 0.f, radius = 20.f;
    int seed = 0;
};

struct SkinState
{
    int skin = gonzo;
    bool tremor = true;
    double time = 0.0;
    float shake = 0.f;     // current tremor amount 0..1
    float sfx = 0.f;       // manga "RA-MA!" flash 0..1
    float holoX = 0.5f;    // mouse-driven tilt of the hologram
    FxLook deck[4], unit[7], top;   // per-deck / per-FX-unit / top plate: effect intensities + control activity
    std::vector<Ping> pings;
    float activity = 0.f;           // all control movement, decaying
    float drive = 0.f;              // strongest effect intensity anywhere (decks + FX units)
    float energy() const { return activity + drive; }
    bool shimmer() const { return skin != inkPlain; }
    bool holo() const { return skin == rainbro; }
    bool lightUi() const { return skin == gonzo; }   // dark text on light paper
};

// TEXT SIZE: every app font is this much bigger. On a small screen the board is shrunk to fit, so the text is
// made bigger to make up for part of it (MENU > Text size; Auto by default). Message thread.
inline float textBoost = 1.f;
inline int textBoostGen = 0;   // goes up each time textBoost changes (cached pictures with text are made again)

// the boost for one font size: full for small text, none for big readouts (20 px and up are easy to read already)
inline float boostFor (float size) { return 1.f + (textBoost - 1.f) * juce::jlimit (0.f, 1.f, (20.f - size) / 8.f); }

// drawText that squeezes a long text to fit (down to 60% wide) instead of cutting it to "TEX...", while TEXT SIZE
// is up; at normal size it is the plain drawText (cheaper)
// The squeeze is cached: each (font, text) width is measured once, and each (font, squeeze) font is made once
// (drawFittedText made a new native font for every squeezed label on every frame: a large part of the UI's CPU).
namespace fitcache
{
    inline juce::String fontKey (const juce::Font& f)
    {
        return f.getTypefaceName() + "|" + f.getTypefaceStyle() + "|" + juce::String (juce::roundToInt (f.getHeight() * 16.f))
             + "|" + juce::String (juce::roundToInt (f.getHorizontalScale() * 100.f)) + "|" + juce::String (f.getStyleFlags());
    }
    inline float width (const juce::Font& f, const juce::String& fk, const juce::String& t)
    {
        static std::unordered_map<juce::String, float> cache;
        const auto key = fk + "#" + t;
        if (auto it = cache.find (key); it != cache.end()) return it->second;
        if (cache.size() > 6000) cache.clear();   // bounded (changing labels, like times, make new keys)
        const float w = juce::GlyphArrangement::getStringWidth (f, t);
        cache.emplace (key, w);
        return w;
    }
    inline const juce::Font& squeezed (const juce::Font& f, const juce::String& fk, int pct)
    {
        static std::unordered_map<juce::String, juce::Font> cache;
        const auto key = fk + "@" + juce::String (pct);
        if (auto it = cache.find (key); it != cache.end()) return it->second;
        if (cache.size() > 1000) cache.clear();
        return cache.emplace (key, f.withHorizontalScale (f.getHorizontalScale() * (float) pct / 100.f)).first->second;
    }
}

template <typename R>
inline void fitText (juce::Graphics& g, const juce::String& t, R r, juce::Justification j, bool ellipsis = true)
{
    if (textBoost <= 1.001f || t.isEmpty()) { g.drawText (t, r, j, ellipsis); return; }
    const auto f = g.getCurrentFont();
    const auto fk = fitcache::fontKey (f);
    const float avail = (float) r.getWidth(), w = fitcache::width (f, fk, t);
    if (w <= avail) { g.drawText (t, r, j, ellipsis); return; }
    // squeeze in 5% steps (so only a few fonts are ever made), not under 60%; past that, cut it as drawText does
    const int pct = juce::jmax (60, (int) std::floor (avail / juce::jmax (1.f, w) * 20.f) * 5);
    juce::Graphics::ScopedSaveState ss (g);
    g.setFont (fitcache::squeezed (f, fk, pct));
    g.drawText (t, r, j, ellipsis);
}

inline juce::Font boldRaw (float size)   // not boosted: for menus and windows outside the board
{
    // never destroyed: a font freed after JUCE shuts down (at app exit) crashes the quit. The OS frees it.
    static auto& cache = *new std::map<int, juce::Font>();
    const int key = juce::roundToInt (size * 8.f);
    auto it = cache.find (key);
    if (it != cache.end()) return it->second;
    juce::Font f (juce::FontOptions (size, juce::Font::bold));
    f.getTypefacePtr();
    return cache.emplace (key, f).first->second;
}

inline juce::Font bold (float size)
{
    // cached: see ck::cachedFont (a new Font per call means a typeface lookup per call)
    // never destroyed: a font freed after JUCE shuts down (at app exit) crashes the quit. The OS frees it.
    static auto& cache = *new std::map<int, juce::Font>();
    size *= boostFor (size);
    const int key = juce::roundToInt (size * 8.f);
    auto it = cache.find (key);
    if (it != cache.end()) return it->second;
    juce::Font f (juce::FontOptions (size, juce::Font::bold));
    f.getTypefacePtr();
    return cache.emplace (key, f).first->second;
}

inline void drawBolt (juce::Graphics& g, juce::Point<float> c, float r, float angle, bool hexNut, bool rusty = false)
{
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (c.x - r + 1.2f, c.y - r + 1.8f, r * 2.f, r * 2.f);
    juce::Path p;
    if (hexNut)
    {
        for (int k = 0; k < 6; ++k)
        {
            const float a = angle + k * juce::MathConstants<float>::pi / 3.f;
            const juce::Point<float> pt (c.x + std::cos (a) * r, c.y + std::sin (a) * r);
            if (k == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        p.closeSubPath();
    }
    else p.addEllipse (c.x - r, c.y - r, r * 2.f, r * 2.f);

    if (rusty) g.setGradientFill (juce::ColourGradient (juce::Colour (0xffa07a4a), c.x - r, c.y - r, juce::Colour (0xff3a2210), c.x + r, c.y + r, false));
    else       g.setGradientFill (juce::ColourGradient (juce::Colour (0xffeef2f8), c.x - r, c.y - r, juce::Colour (0xff3f4450), c.x + r, c.y + r, false));
    g.fillPath (p);
    if (rusty)
    {
        g.setColour (juce::Colour (0xff8a4416).withAlpha (0.6f));
        g.fillEllipse (c.x - r * 0.2f, c.y - r * 0.1f, r * 0.9f, r * 0.7f);
    }
    g.setColour (ink);
    g.strokePath (p, juce::PathStrokeType (1.4f));
    if (hexNut)
    {
        const float ir = r * 0.48f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2d34), c.x - ir, c.y - ir, juce::Colour (0xffb8bec9), c.x + ir, c.y + ir, false));
        g.fillEllipse (c.x - ir, c.y - ir, ir * 2.f, ir * 2.f);
        g.setColour (ink);
        g.drawEllipse (c.x - ir, c.y - ir, ir * 2.f, ir * 2.f, 1.f);
    }
    else
    {
        g.setColour (ink);
        const float s = r * 0.62f;
        for (float a : { angle, angle + juce::MathConstants<float>::halfPi })
            g.drawLine (c.x - std::cos (a) * s, c.y - std::sin (a) * s, c.x + std::cos (a) * s, c.y + std::sin (a) * s, 1.6f);
    }
}

// Iridescent trading-card foil + moving glint + twinkles
inline void drawHolo (juce::Graphics& g, juce::Rectangle<float> r, float corner, const SkinState& s, float strength, int seed)
{
    if (! s.holo() || r.isEmpty()) return;
    const float t = (float) s.time;
    const float shift = std::sin (t * 0.35f + seed) * r.getWidth() * 0.25f + (s.holoX - 0.5f) * r.getWidth() * 0.4f;
    juce::ColourGradient gr (juce::Colours::transparentBlack, r.getX() - r.getWidth() * 0.2f + shift, r.getY(),
                             juce::Colours::transparentBlack, r.getRight() + shift, r.getBottom() + r.getWidth() * 0.15f, false);
    gr.clearColours();
    for (int k = 0; k <= 8; ++k)
    {
        const float hue = std::fmod (k / 8.f + t * 0.03f + seed * 0.13f + s.holoX * 0.25f, 1.f);
        gr.addColour (k / 8.0, juce::Colour::fromHSV (hue, s.skin == rainbro ? 0.9f : 0.6f, 1.f, 0.075f * strength));
    }
    g.setGradientFill (gr);
    g.fillRoundedRectangle (r, corner);

    // sweeping glint
    const float span = r.getWidth() + r.getHeight();
    const float bx = r.getX() - r.getHeight() + std::fmod (t * 160.f + seed * 397.f, span * 2.2f) - span * 0.3f;
    juce::ColourGradient glint (juce::Colours::white.withAlpha (0.f), bx, r.getY(), juce::Colours::white.withAlpha (0.f), bx + 70.f, r.getY() + 35.f, false);
    glint.addColour (0.5, juce::Colours::white.withAlpha (0.11f * strength));
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip;
    clip.addRoundedRectangle (r, corner);
    g.reduceClipRegion (clip);
    g.setGradientFill (glint);
    g.fillRect (r);

    // twinkles
    juce::Random rnd (seed * 7919 + 13);
    for (int i = 0; i < 5; ++i)
    {
        const float x = r.getX() + rnd.nextFloat() * r.getWidth(), y = r.getY() + rnd.nextFloat() * r.getHeight();
        const float a = juce::jmax (0.f, std::sin (t * (1.3f + i * 0.4f) + i * 2.1f + seed)) * 0.55f * strength;
        if (a < 0.02f) continue;
        const float l = 3.f + 3.f * a;
        g.setColour (juce::Colour::fromHSV (std::fmod (t * 0.1f + i * 0.2f, 1.f), 0.3f, 1.f, a));
        g.drawLine (x - l, y, x + l, y, 1.f);
        g.drawLine (x, y - l, x, y + l, 1.f);
    }
}

} // namespace ui
#include "SkinFx.h"
#include "SkinThemes.h"
#include "SkinCockpit.h"
namespace ui
{
// A manga-inked steel plate: hard offset shadow, brushed metal, screentone, hazard tab, bolts.
// Draw a picture made at the screen's pixel scale `sc` so that each of its pixels lands on one screen pixel: `at` moves by
// less than half a pixel onto the pixel grid. CoreGraphics then copies it straight instead of resampling it every frame.
inline void drawPixelAligned (juce::Graphics& g, const juce::Component& c, const juce::Image& img, float sc, juce::Point<float> at)
{
    juce::Point<float> off;
    if (auto* top = c.getTopLevelComponent())
    {
        float ds = 1.f;
        if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (top->getScreenBounds())) ds = (float) d->scale;
        const auto p = top->getLocalPoint (&c, at) * ds;
        off = { (std::round (p.x) - p.x) / sc, (std::round (p.y) - p.y) / sc };
    }
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.setOpacity (1.f);   // (an image is drawn with the last colour's alpha: after a faint line it nearly vanished)
    g.drawImageTransformed (img, juce::AffineTransform::scale (1.f / sc).translated (at.x + off.x, at.y + off.y));
    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
}

class Plate : public juce::Component
{
public:
    Plate (const SkinState& s, juce::Colour accent, int seed) : skin (s), accent (accent), seed (seed) {}

    void paint (juce::Graphics& g) override
    {
        // the plate picture is made at the screen's real pixel scale, so drawing it is a straight copy (no smoothing)
        const float scale = skin.skin == cockpit
                          ? juce::jlimit (1.f, 4.f, g.getInternalContext().getPhysicalPixelScaleFactor()) : 2.f;
        if (cache.getWidth() != (int) std::ceil (getWidth() * scale) || cache.getHeight() != (int) std::ceil (getHeight() * scale)
            || cachedSkin != skin.skin + (ck::daylight ? 100 : 0) || std::abs (cacheScale - scale) > 1.0e-4f || cachedGen != textBoostGen)
            renderCache (scale);
        if (skin.skin == cockpit)
        {
            drawPixelAligned (g, *this, cache, scale, {});
            ck::drawLongShadows (g, *this);
            drawCockpitLamps (g, body(), look, skin);
            return;
        }
        if (skin.skin == forest && look != nullptr)
            drawMeltPlate (g, cache, getLocalBounds().toFloat(), body(), *look, skin, accent, seed);
        else
            g.drawImage (cache, getLocalBounds().toFloat());
        if (skin.skin == sewerpunx && look != nullptr && look->v[vMelt] > 0.01f)
        {
            // the slime only runs when Melt is actually melting this plate's audio
            juce::Graphics::ScopedSaveState ss (g);
            juce::Path clip; clip.addRoundedRectangle (body(), 5.f);
            g.reduceClipRegion (clip);
            drawDrips (g, body().getX() + 8.f, body().getWidth() - 16.f, body().getY() + 6.f, juce::jmin (1.f, look->v[vMelt] * 1.3f), slime.withAlpha (0.92f),
                       look->animTime, seed, juce::jmin (60.f, body().getHeight() * 0.55f), 0.09f, 40.f, false);
        }
        if (skin.skin == forest)
            drawMossSway (g, body(), (float) skin.time, (look != nullptr ? look->energy() + look->level * 0.6f : 0.f) + skin.shake, seed);
        drawHolo (g, body(), 8.f, skin, skin.skin == rainbro ? 2.6f : 1.f, seed);
        drawBolts (g);
    }

    void setLook (const FxLook* l) { look = l; }
    const FxLook* getLook() const { return look; }
    juce::Colour getAccent() const { return accent; }
    void setAccent (juce::Colour c) { if (c != accent) { accent = c; cache = {}; repaint(); } }
    int getSeed() const { return seed; }

    // the parts of the plate that move on their own (cockpit: the beat / level lamps at the bottom right)
    // (repaints only when what drawCockpitLamps would show has changed)
    void repaintLamps()
    {
        FxLook none;
        const FxLook& L = look != nullptr ? *look : none;
        const double beat = look != nullptr ? L.beat : skin.time * 2.0;
        const double fr = beat - std::floor (beat), q = beat / 4.0 - std::floor (beat / 4.0);
        const int sig = (int) (std::exp (-fr * 7.0) * 10.0) + 16 * (int) (q * 3.0)
                      + 64 * (int) std::ceil (juce::jlimit (0.f, 1.f, L.level * 1.4f + L.energy() * 0.4f) * 4.f);
        if (sig == lampSig) return;
        lampSig = sig;
        auto r = body();
        repaint (juce::Rectangle<float> (r.getRight() - 92.f, r.getBottom() - 9.f, 92.f, 9.f).getSmallestIntegerContainer());
    }
    juce::Rectangle<float> body() const { return getLocalBounds().toFloat().withTrimmedRight (5.f).withTrimmedBottom (5.f).reduced (1.5f); }

protected:
    const SkinState& skin;
    juce::Colour accent;
    int seed;
    const FxLook* look = nullptr;
    int lampSig = -1;

private:
    void drawBolts (juce::Graphics& g)
    {
        auto b = body().reduced (9.f);
        const juce::Point<float> pts[] { b.getTopLeft(), b.getTopRight(), b.getBottomLeft(), b.getBottomRight() };
        juce::Random rnd (seed);
        for (int i = 0; i < 4; ++i)
        {
            float a = rnd.nextFloat() * 3.f;
            juce::Point<float> c = pts[i];
            if (skin.shake > 0.01f)  // bolts rattle on sub hits
            {
                a += std::sin ((float) skin.time * 60.f + i * 1.7f) * 0.35f * skin.shake;
                c += juce::Point<float> (std::sin ((float) skin.time * 83.f + i) , std::cos ((float) skin.time * 71.f + i)) * 0.8f * skin.shake;
            }
            if (skin.skin == gonzo)   // little silver screws on the paper
            {
                g.setColour (juce::Colour (0xffb8b2a8)); g.fillEllipse (c.x - 3.f, c.y - 3.f, 6.f, 6.f);
                g.setColour (juce::Colour (0xff6d665c)); g.drawEllipse (c.x - 3.f, c.y - 3.f, 6.f, 6.f, 0.8f);
                g.drawLine (c.x - 2.f, c.y, c.x + 2.f, c.y, 0.8f);
                continue;
            }
            if (skin.skin == forest) continue;   // bolts are under the moss
            drawBolt (g, c, 4.6f, a, (i + seed) % 3 != 0, skin.skin == sewerpunx);
        }
    }

    void renderCache (float scale)
    {
        cachedSkin = skin.skin + (ck::daylight ? 100 : 0);
        cacheScale = scale;
        cachedGen = textBoostGen;
        cache = juce::Image (juce::Image::ARGB, juce::jmax (1, (int) std::ceil (getWidth() * scale)), juce::jmax (1, (int) std::ceil (getHeight() * scale)), true);
        juce::Graphics g (cache);
        g.addTransform (juce::AffineTransform::scale (scale));
        auto r = body();
        {   // soft contact shadow: the plate sits on the case instead of floating on a flat ink offset
            juce::Path sp; sp.addRoundedRectangle (r.translated (1.5f * ck::sx(), 3.f), 8.f);
            juce::DropShadow (ck::daylight ? juce::Colour (0xff5a4026).withAlpha (0.35f) : juce::Colours::black.withAlpha (skin.skin == gonzo ? 0.28f : 0.7f), 7, {}).drawForPath (g, sp);
        }
        if (skin.skin == cockpit)     { renderCockpitPlate (g, r, accent, seed); return; }
        if (skin.skin == sewerpunx)   renderSewerPlate (g, r, accent, seed);
        else if (skin.skin == gonzo)  renderGonzoPlate (g, r, accent, seed);
        else if (skin.skin == forest) renderForestPlate (g, r, accent, seed);
        else                          renderSteelPlate (g, r);
        addSurface (g, r);
    }

    // photographic surface: fine film grain, a top-light falloff and a lit top edge / shaded bottom edge
    void addSurface (juce::Graphics& g, juce::Rectangle<float> r)
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clip; clip.addRoundedRectangle (r, 8.f);
        g.reduceClipRegion (clip);
        juce::Random rnd (seed * 7919 + 13);
        const int n = (int) (r.getWidth() * r.getHeight() / 9.f);
        for (int i = 0; i < n; ++i)
        {
            const bool lightGrain = rnd.nextBool();
            g.setColour ((lightGrain ? juce::Colours::white : juce::Colours::black).withAlpha (0.025f + rnd.nextFloat() * 0.035f));
            g.fillRect (r.getX() + rnd.nextFloat() * r.getWidth(), r.getY() + rnd.nextFloat() * r.getHeight(), 1.f, 1.f);
        }
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.07f), r.getCentreX(), r.getY(),
                                                 juce::Colours::black.withAlpha (0.16f), r.getCentreX(), r.getBottom(), false));
        g.fillRect (r);
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 8.f, r.getRight() - 8.f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawHorizontalLine ((int) r.getBottom() - 1, r.getX() + 8.f, r.getRight() - 8.f);
    }

    void renderSteelPlate (juce::Graphics& g, juce::Rectangle<float> r)
    {
        // brushed steel body (tinted per skin)
        const auto top = skin.skin == rainbro ? juce::Colour (0xff2e2a42) : plate1;
        const auto bot = skin.skin == rainbro ? juce::Colour (0xff141221) : plate2;
        g.setGradientFill (juce::ColourGradient (top, r.getX(), r.getY(), bot, r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, 8.f);
        {
            juce::Graphics::ScopedSaveState ss (g);
            juce::Path clip; clip.addRoundedRectangle (r, 8.f);
            g.reduceClipRegion (clip);
            // brushed grain: streaks of slightly different brightness, like real satin-finished steel
            juce::Random br (seed + 101);
            for (float y = r.getY(); y < r.getBottom(); y += 1.f)
            {
                g.setColour ((br.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.012f + br.nextFloat() * 0.03f));
                const float x0 = r.getX() + br.nextFloat() * r.getWidth() * 0.3f;
                g.drawHorizontalLine ((int) y, x0, x0 + r.getWidth() * (0.4f + br.nextFloat() * 0.6f));
            }
            // screentone halftone, growing toward the corner
            const float step = 6.f;
            const float zoneW = juce::jmin (260.f, r.getWidth() * 0.4f);
            for (float y = r.getY() + 2; y < r.getBottom(); y += step)
                for (float x = r.getRight() - zoneW; x < r.getRight(); x += step)
                {
                    const float fx = (x - (r.getRight() - zoneW)) / zoneW, fy = (y - r.getY()) / r.getHeight();
                    const float rad = 1.9f * fx * (0.4f + 0.6f * fy);
                    if (rad < 0.25f) continue;
                    const float ox = ((int) ((y - r.getY()) / step) % 2) * step * 0.5f;
                    g.setColour (accent.withAlpha (0.13f));
                    g.fillEllipse (x + ox - rad, y - rad, rad * 2.f, rad * 2.f);
                }
            // hazard tab
            auto tab = juce::Rectangle<float> (r.getRight() - 96.f, r.getY(), 58.f, 6.f);
            g.setColour (accent.withAlpha (0.9f));
            g.fillRect (tab);
            g.setColour (ink);
            for (float x = tab.getX() - 6; x < tab.getRight(); x += 9.f)
            {
                juce::Path s; s.addQuadrilateral (x, tab.getBottom(), x + 4.f, tab.getBottom(), x + 10.f, tab.getY(), x + 6.f, tab.getY());
                g.fillPath (s);
            }
        }
        // dark machined edge + bevel highlight
        g.setColour (ink.withAlpha (0.85f));
        g.drawRoundedRectangle (r, 8.f, 1.6f);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawRoundedRectangle (r.reduced (2.5f), 6.5f, 1.f);
    }

    juce::Image cache; float cacheScale = 0.f; int cachedGen = -1;
    int cachedSkin = -1;
};

// A photographed-looking control knob: layered soft shadow, knurled skirt that turns with the value,
// a cap with anisotropic (brushed / spun) highlights fixed to the light source, a bevelled rim and an
// engraved, colour-filled pointer. Materials follow the skin.
inline void drawMachinedKnob (juce::Graphics& g, juce::Point<float> c, float fr, float ang, juce::Colour accent, int sk)
{
    const float pi = juce::MathConstants<float>::pi;
    // shadow on the panel (light from top-left)
    for (int k = 4; k >= 1; --k)
    {
        g.setColour (juce::Colours::black.withAlpha (0.12f));
        const float e = fr + k * 0.9f;
        g.fillEllipse (c.x - e + k * 0.35f, c.y - e + k * 0.8f, e * 2.f, e * 2.f);
    }
    juce::Colour skirtHi (0xff3c3f46), skirtLo (0xff0b0c0e), capHi (0xff5a5f6a), capLo (0xff1d1f24), spec = juce::Colours::white;
    if (sk == forest)        { skirtHi = juce::Colour (0xffc08a48); skirtLo = juce::Colour (0xff3a2410); capHi = juce::Colour (0xff6a4a2c); capLo = juce::Colour (0xff22160c); spec = juce::Colour (0xfffff0c8); }
    else if (sk == sewerpunx){ skirtHi = juce::Colour (0xff4f4a38); skirtLo = juce::Colour (0xff100f0a); capHi = juce::Colour (0xff4a4636); capLo = juce::Colour (0xff17150e); spec = juce::Colour (0xffe8f0c0); }
    else if (sk == rainbro)  { skirtHi = juce::Colour (0xff3a3550); skirtLo = juce::Colour (0xff0d0b16); capHi = juce::Colour (0xff57527a); capLo = juce::Colour (0xff1c1930); }

    // skirt
    g.setGradientFill (juce::ColourGradient (skirtHi, c.x - fr * 0.6f, c.y - fr, skirtLo, c.x + fr * 0.4f, c.y + fr, false));
    g.fillEllipse (c.x - fr, c.y - fr, fr * 2.f, fr * 2.f);
    // knurling: fine ridges around the skirt, rotating with the knob, lit on the upper side
    const int ridges = juce::jlimit (18, 48, (int) (fr * 2.2f));
    for (int i = 0; i < ridges; ++i)
    {
        const float a = ang + i * 2.f * pi / ridges;
        const float lit = 0.5f + 0.5f * std::cos (a + pi * 0.25f);   // brighter toward the top-left light
        g.setColour (juce::Colours::white.withAlpha (0.05f + 0.16f * lit));
        g.drawLine (c.x + std::sin (a) * fr * 0.80f, c.y - std::cos (a) * fr * 0.80f, c.x + std::sin (a) * (fr - 0.6f), c.y - std::cos (a) * (fr - 0.6f), 0.9f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        const float b2 = a + pi / ridges;
        g.drawLine (c.x + std::sin (b2) * fr * 0.80f, c.y - std::cos (b2) * fr * 0.80f, c.x + std::sin (b2) * (fr - 0.6f), c.y - std::cos (b2) * (fr - 0.6f), 0.7f);
    }
    // cap
    const float cr = fr * 0.76f;
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (c.x - cr - 0.5f, c.y - cr + 0.8f, cr * 2.f + 1.f, cr * 2.f + 1.f);
    g.setGradientFill (juce::ColourGradient (capHi, c.x, c.y - cr, capLo, c.x, c.y + cr, false));
    g.fillEllipse (c.x - cr, c.y - cr, cr * 2.f, cr * 2.f);
    // spun-metal highlights: two opposite soft wedges facing the light
    for (int w = 0; w < 2; ++w)
    {
        const float mid = -pi * 0.25f + w * pi;
        for (int k = 0; k < 4; ++k)
        {
            juce::Path wedge;
            const float half = 0.10f + k * 0.09f;
            wedge.addPieSegment (c.x - cr, c.y - cr, cr * 2.f, cr * 2.f, mid - half, mid + half, 0.f);
            g.setColour (spec.withAlpha ((w == 0 ? 0.07f : 0.035f)));
            g.fillPath (wedge);
        }
    }
    // fine concentric machining rings
    for (float rr = cr * 0.25f; rr < cr; rr += 2.2f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.025f));
        g.drawEllipse (c.x - rr, c.y - rr, rr * 2.f, rr * 2.f, 0.5f);
    }
    // bevelled rim: lit top-left, shaded bottom-right
    juce::Path rimHi, rimLo;
    rimHi.addCentredArc (c.x, c.y, cr - 0.5f, cr - 0.5f, 0, -pi * 0.95f, pi * 0.35f, true);
    rimLo.addCentredArc (c.x, c.y, cr - 0.5f, cr - 0.5f, 0, pi * 0.35f, pi * 1.05f, true);
    g.setColour (spec.withAlpha (0.38f)); g.strokePath (rimHi, juce::PathStrokeType (1.f));
    g.setColour (juce::Colours::black.withAlpha (0.5f)); g.strokePath (rimLo, juce::PathStrokeType (1.f));
    // engraved pointer, filled with the deck colour, from the cap edge to the skirt
    const juce::Point<float> p0 (c.x + std::sin (ang) * cr * 0.62f, c.y - std::cos (ang) * cr * 0.62f);
    const juce::Point<float> p1 (c.x + std::sin (ang) * (fr - 1.5f), c.y - std::cos (ang) * (fr - 1.5f));
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawLine (p0.x + 0.5f, p0.y + 0.8f, p1.x + 0.5f, p1.y + 0.8f, 2.6f);
    g.setColour (accent.brighter (0.2f));
    g.drawLine (p0.x, p0.y, p1.x, p1.y, 2.f);
    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.drawLine (p0.x - 0.3f, p0.y - 0.3f, p1.x - 0.3f, p1.y - 0.3f, 0.6f);
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TextButton::buttonColourId, panel2);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, ink);
        setColour (juce::ComboBox::backgroundColourId, panel2);
        setColour (juce::ComboBox::outlineColourId, ink);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, learn);
        setColour (juce::PopupMenu::backgroundColourId, plate2);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, learn);
        setColour (juce::PopupMenu::highlightedTextColourId, ink);
        setColour (juce::TextEditor::backgroundColourId, ink);
        setColour (juce::TextEditor::textColourId, learn);
        setColour (juce::TextEditor::highlightColourId, learn.withAlpha (0.4f));
        setColour (juce::TextEditor::outlineColourId, learn);
        setColour (juce::TextEditor::focusedOutlineColourId, learn);
        setColour (juce::CaretComponent::caretColourId, learn);
    }

    // The cockpit knob (glow arc, shaded cap, pointer, value) drawn once into an image at the screen's pixel scale and
    // reused while nothing about it changes. Drawing the knob live was most of the app's paint time (100+ knobs).
    static void drawCockpitKnobCached (juce::Graphics& g, juce::Point<float> c, float ar, float a0, float a1, float ang,
                                       juce::Colour accent, const juce::String& val)
    {
        const float sc = juce::jlimit (1.f, 3.f, std::round (g.getInternalContext().getPhysicalPixelScaleFactor() * 4.f) / 4.f);
        const float half = ar + 9.f;
        const float qa = std::round (ang * 300.f) / 300.f;   // ~0.2 degree steps
        juce::String key;
        key << juce::roundToInt (ar * 4.f) << '|' << juce::roundToInt (qa * 300.f) << '|' << juce::roundToInt (a0 * 100.f) << '|'
            << juce::roundToInt (a1 * 100.f) << '|' << (juce::int64) accent.getARGB() << '|' << val << '|' << (ck::daylight ? 1 : 0)
            << '|' << juce::roundToInt (sc * 4.f);
        static juce::HashMap<juce::String, juce::Image> cache;
        juce::Image im = cache[key];
        if (! im.isValid())
        {
            if (cache.size() > 4000) cache.clear();
            const int side = juce::roundToInt (half * 2.f * sc);
            im = juce::Image (juce::Image::ARGB, side, side, true);
            {
                juce::Graphics ig (im);
                ig.addTransform (juce::AffineTransform::scale (sc));
                drawCockpitKnob (ig, { half, half }, ar, a0, a1, qa, accent, val);
            }
            cache.set (key, im);
        }
        juce::Graphics::ScopedSaveState ss (g);
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.setOpacity (1.f);   // (not the alpha of the last detent tick)
        g.drawImageTransformed (im, juce::AffineTransform::scale (1.f / sc).translated (c.x - half, c.y - half));
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.f);
        const float rad = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        auto c = r.getCentre();
        const float ang = a0 + pos * (a1 - a0);
        const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);

        // detent ticks: bright when the magnet is on, greyed when off (still showing where the knob sits)
        if (detentProvider)
        {
            std::vector<std::pair<double, bool>> ticks;
            bool magnetActive = false;
            detentProvider (s, ticks, magnetActive);
            const double cur = s.getValue();
            for (auto& [prop, major] : ticks)
            {
                const float a = a0 + (float) prop * (a1 - a0);
                const bool here = std::abs (s.valueToProportionOfLength (cur) - prop) < 0.004;
                const float inner = rad - (major ? 3.5f : 2.2f);
                juce::Colour tc = magnetActive ? (major ? accent : text.withAlpha (0.55f)) : dim.withAlpha (major ? 0.35f : 0.2f);
                if (here) tc = magnetActive ? juce::Colours::white : dim.withAlpha (0.7f);
                g.setColour (tc);
                g.drawLine (c.x + std::sin (a) * (rad - 0.5f), c.y - std::cos (a) * (rad - 0.5f), c.x + std::sin (a) * inner, c.y - std::cos (a) * inner, major ? 1.6f : 1.f);
            }
        }
        const float ar = rad - 5.f;
        if (skinPtr != nullptr && skinPtr->skin == cockpit)
        {
            drawCockpitKnobCached (g, c, ar, a0, a1, ang, accent, s.getTextFromValue (s.getValue()));
            return;
        }
        if (skinPtr != nullptr && skinPtr->skin == gonzo)
        {
            // pastel pill: a thin dotted value track, then the pill with its icon and the value
            juce::Path tr2, v2;
            tr2.addCentredArc (c.x, c.y, ar, ar, 0, a0, a1, true);
            v2.addCentredArc (c.x, c.y, ar, ar, 0, a0, ang, true);
            g.setColour (juce::Colour (0xffd8cfc2));
            g.strokePath (tr2, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (accent.darker (0.15f));
            g.strokePath (v2, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto pid = s.getProperties()["pid"].toString();
            drawPillKnob (g, c, ar - 2.5f, ang, accent, iconFor (pid), s.getTextFromValue (s.getValue()), true);
            return;
        }
        juce::Path track, val;
        track.addCentredArc (c.x, c.y, ar, ar, 0, a0, a1, true);
        val.addCentredArc (c.x, c.y, ar, ar, 0, a0, ang, true);
        g.setColour (ink);
        g.strokePath (track, juce::PathStrokeType (4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (accent.withAlpha (0.25f));
        g.strokePath (val, juce::PathStrokeType (6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (skinPtr != nullptr && skinPtr->skin == rainbro && ang > a0 + 0.01f)
        {
            // rainbow value arc
            const float segs = juce::jmax (2.f, (ang - a0) / 0.14f);
            for (int k = 0; k < (int) segs; ++k)
            {
                const float s0 = a0 + (ang - a0) * k / segs, s1 = a0 + (ang - a0) * (k + 1) / segs;
                juce::Path seg;
                seg.addCentredArc (c.x, c.y, ar, ar, 0, s0, s1 + 0.02f, true);
                g.setColour (rainbowAt (s0 / juce::MathConstants<float>::twoPi * 0.9f, *skinPtr, 0.8f));
                g.strokePath (seg, juce::PathStrokeType (3.f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
            }
        }
        else
        {
            g.setColour (skinPtr != nullptr && skinPtr->skin == sewerpunx ? accent.interpolatedWith (slime, 0.35f) : accent);
            g.strokePath (val, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // face: a real machined knob (soft shadow, knurled skirt, brushed cap, engraved pointer)
        const float fr = ar - 3.f;
        const int sk = skinPtr != nullptr ? skinPtr->skin : 0;
        drawMachinedKnob (g, c, fr, ang, accent, sk);
        // value inside the knob (with a faint engraved shadow)
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.setFont (bold (juce::jlimit (9.f, 14.f, fr * 0.78f)));
        g.drawFittedText (s.getTextFromValue (s.getValue()), juce::Rectangle<float> (c.x - fr - 1.f, c.y - 6.f, fr * 2.f + 2.f, 14.f).toNearestInt(),
                          juce::Justification::centred, 1, 0.55f);
        g.setColour (text);
        g.setFont (bold (juce::jlimit (9.f, 14.f, fr * 0.78f)));
        g.drawFittedText (s.getTextFromValue (s.getValue()), juce::Rectangle<float> (c.x - fr - 1.f, c.y - 7.f, fr * 2.f + 2.f, 14.f).toNearestInt(),
                          juce::Justification::centred, 1, 0.55f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.f).withTrimmedRight (2.f).withTrimmedBottom (2.f);
        const bool on = b.getToggleState();
        auto c = on ? b.findColour (juce::TextButton::buttonOnColourId) : base;
        if (b.getProperties().contains ("glass"))
        {
            // liquid-glass key (stem keys): a plain dark cap when off; on, a lit glass bead in its own colour
            const auto gc = juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["glass"]);
            auto k = b.getLocalBounds().toFloat().reduced (3.f, 3.f);
            const float rr = k.getHeight() * 0.5f;   // a full pill
            // stem keys light while the stem plays (the button's toggle is MUTE, so it is lit when the toggle is off)
            const bool lit = b.getProperties().contains ("glassInv") ? ! on : on;
            if (! lit)
            {
                g.setColour (ck::daylight ? juce::Colour (0xffe9dfcc) : juce::Colour (0xff1a1e26)); g.fillRoundedRectangle (k, rr);
                g.setColour ((ck::daylight ? ck::inkC : juce::Colours::black).withAlpha (0.45f)); g.drawRoundedRectangle (k, rr, 1.f);
                g.setColour (gc.withAlpha (over ? 0.55f : 0.3f)); g.drawRoundedRectangle (k.reduced (1.5f), rr - 1.f, 1.f);
                return;
            }
            // a tinted plate behind the bead, then the light spills out
            g.setColour (gc.darker (0.8f).withAlpha (0.45f)); g.fillRoundedRectangle (k.expanded (2.5f, 2.5f), 2.f);
            for (int i = 3; i >= 1; --i) { g.setColour (gc.withAlpha (over ? 0.12f : 0.08f)); g.fillRoundedRectangle (k.expanded (i * 1.2f), rr + i * 1.2f); }
            juce::ColourGradient body (gc.brighter (0.5f).withAlpha (0.95f), k.getX(), k.getY(), gc.darker (0.35f).withAlpha (0.95f), k.getX(), k.getBottom(), false);
            body.addColour (0.55, gc.withAlpha (0.85f));
            g.setGradientFill (body); g.fillRoundedRectangle (k, rr);
            // the glass: a bright meniscus on top, a caustic glow at the bottom, a thin rim
            auto top = k.reduced (3.f, 1.5f).withHeight (k.getHeight() * 0.42f);
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.75f), top.getX(), top.getY(), juce::Colours::white.withAlpha (0.05f), top.getX(), top.getBottom(), false));
            g.fillRoundedRectangle (top, rr * 0.8f);
            auto low = k.reduced (k.getWidth() * 0.2f, 0.f).withTrimmedTop (k.getHeight() * 0.62f);
            g.setGradientFill (juce::ColourGradient (gc.brighter (0.9f).withAlpha (0.f), low.getCentreX(), low.getY(), gc.brighter (0.9f).withAlpha (0.6f), low.getCentreX(), low.getBottom(), false));
            g.fillEllipse (low);
            g.setColour (juce::Colours::white.withAlpha (0.55f)); g.drawRoundedRectangle (k.reduced (0.5f), rr, 0.8f);
            g.setColour (gc.darker (0.7f).withAlpha (0.8f)); g.drawRoundedRectangle (k.expanded (0.5f), rr, 1.f);
            return;
        }
        if (skinPtr != nullptr && skinPtr->skin == cockpit)
        {
            drawCockpitKey (g, b.getLocalBounds().toFloat().reduced (1.f).withTrimmedRight (2.f).withTrimmedBottom (2.f),
                            on ? b.findColour (juce::TextButton::buttonOnColourId) : base, on, over, down);
            return;
        }
        if (over) c = c.brighter (0.12f);
        const float cr = 4.f;
        // soft shadow under the keycap; shorter when pressed
        for (int k = 3; k >= 1; --k)
        {
            g.setColour (juce::Colours::black.withAlpha (0.13f));
            g.fillRoundedRectangle (r.translated (0.5f, down ? 0.6f * k : 1.f * k).expanded (k * 0.4f), cr + k * 0.4f);
        }
        if (down) r.translate (0.f, 1.f);
        if (on)   // lit cap: light bleeds out around it
        {
            const auto glow = c.withSaturation (juce::jmin (1.f, c.getSaturation() * 1.2f));
            for (int k = 3; k >= 1; --k)
            {
                g.setColour (glow.withAlpha (0.09f));
                g.fillRoundedRectangle (r.expanded (k * 1.6f), cr + k * 1.6f);
            }
        }
        if (on && skinPtr != nullptr && skinPtr->skin == rainbro)
        {
            juce::ColourGradient rg (juce::Colours::white, r.getX(), r.getY(), juce::Colours::white, r.getRight(), r.getBottom(), false);
            rg.clearColours();
            const float off = (b.getScreenX() + b.getScreenY()) * 0.0015f;
            for (int k = 0; k <= 4; ++k) rg.addColour (k / 4.0, rainbowAt (k * 0.12f + off, *skinPtr, 0.55f));
            g.setGradientFill (rg);
        }
        else if (skinPtr != nullptr && skinPtr->skin == sewerpunx)
            g.setGradientFill (juce::ColourGradient (c.withMultipliedSaturation (0.75f).brighter (0.1f), r.getX(), r.getY(), c.darker (0.6f), r.getX(), r.getBottom(), false));
        else
            g.setGradientFill (juce::ColourGradient (c.brighter (0.18f), r.getX(), r.getY(), c.darker (0.35f), r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, cr);
        // concave top surface: a dish highlight, then the rounded lip catching the light
        auto dish = r.reduced (2.f, 1.5f).withHeight (r.getHeight() * 0.48f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (on ? 0.32f : 0.16f), dish.getX(), dish.getY(),
                                                 juce::Colours::white.withAlpha (0.f), dish.getX(), dish.getBottom(), false));
        g.fillRoundedRectangle (dish, cr - 1.f);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.4f : 0.18f));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + cr, r.getRight() - cr);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawHorizontalLine ((int) r.getBottom() - 1, r.getX() + cr, r.getRight() - cr);
        g.setColour (c.darker (0.8f).withAlpha (0.9f));
        g.drawRoundedRectangle (r, cr, 1.f);
    }

    // the pop-up while a knob turns: an ink tag with a phosphor readout (cream with ink text in daylight)
    void drawBubble (juce::Graphics& g, juce::BubbleComponent&, const juce::Point<float>&, const juce::Rectangle<float>& body) override
    {
        auto r = body.reduced (1.f);
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r.translated (2.f * ck::sx(), 2.f), 4.f);
        g.setColour (ck::daylight ? juce::Colour (0xfffbf5e8) : juce::Colour (0xf00a0d12)); g.fillRoundedRectangle (r, 4.f);
        g.setColour (ck::daylight ? ck::inkC : ck::lime.withAlpha (0.8f)); g.drawRoundedRectangle (r, 4.f, 1.2f);
    }
    juce::Font getSliderPopupFont (juce::Slider&) override { return ck::mono (12.f); }
    int getSliderPopupPlacement (juce::Slider&) override { return juce::BubbleComponent::above; }

    const SkinState* skinPtr = nullptr;   // set by the editor so knobs/buttons can follow the skin

    // Base colours for buttons, menus and labels per skin (Gonzo is dark ink on light paper)
    void applySkin (int sk)
    {
        juce::Colour btn = panel2, btnText = text, lbl = text, menuBg = plate2;
        if (sk == gonzo)          { btn = juce::Colour (0xfffbf7ef); btnText = gonzoInk; lbl = gonzoInk; menuBg = juce::Colour (0xfffbf7ef); }
        else if (sk == forest)    { btn = juce::Colour (0xff3a2a1a); btnText = juce::Colour (0xfff0e2c4); lbl = juce::Colour (0xfff0e2c4); menuBg = juce::Colour (0xff22180e); }
        else if (sk == cockpit)   { btn = ck::key; btnText = ck::paper; lbl = ck::paper; menuBg = ck::daylight ? juce::Colour (0xfffaf3e6) : juce::Colour (0xff0a0d12); }
        else if (sk == sewerpunx) { btn = juce::Colour (0xff2f2d22); btnText = juce::Colour (0xffe4e2cf); lbl = juce::Colour (0xffe4e2cf); menuBg = juce::Colour (0xff1a1a12); }
        setColour (juce::TextButton::buttonColourId, btn);
        setColour (juce::TextButton::textColourOffId, btnText);
        setColour (juce::ComboBox::backgroundColourId, btn);
        setColour (juce::ComboBox::textColourId, btnText);
        setColour (juce::ComboBox::arrowColourId, sk == gonzo ? gonzoInk : (sk == cockpit ? (ck::daylight ? ck::inkC : ck::lime) : learn));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, sk == cockpit ? ck::lime : learn);
        setColour (juce::Label::textColourId, lbl);
        setColour (juce::PopupMenu::backgroundColourId, menuBg);
        setColour (juce::PopupMenu::textColourId, sk == gonzo ? gonzoInk : (sk == cockpit ? ck::paper : text));
    }

    // set by the editor: returns (proportion, isMajor) ticks for a knob, and whether magnets are on
    std::function<void (juce::Slider&, std::vector<std::pair<double, bool>>&, bool&)> detentProvider;

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return bold (juce::jmin (12.f, h * 0.55f)); }

    // squeeze long labels (QUANT, REPEAT, GLITCH...) to fit narrow buttons instead of cutting them to "QUA..."
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                        .withMultipliedAlpha (b.isEnabled() ? 1.f : 0.5f));
        auto r = b.getLocalBounds().withTrimmedRight (2).withTrimmedBottom (2).reduced (2, 0);
        if (down) r.translate (1, 1);
        g.drawFittedText (b.getButtonText(), r, juce::Justification::centred, 1, 0.5f);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (1.f).withTrimmedRight (2.f).withTrimmedBottom (2.f);
        const auto bc = box.findColour (juce::ComboBox::backgroundColourId);
        if (skinPtr != nullptr && skinPtr->skin == cockpit)
        {
            auto p = ck::shape (r, 5.f);
            g.setColour (ck::shadowCol()); g.fillPath (p, juce::AffineTransform::translation (1.5f * ck::sx(), 1.5f));
            if (ck::daylight)
            {
                g.setColour (ck::key); g.fillPath (p);
                g.setColour (ck::inkC.withAlpha (box.isMouseOver (true) ? 1.f : 0.7f)); g.strokePath (p, juce::PathStrokeType (1.2f));
            }
            else
            {
                g.setColour (ck::screen); g.fillPath (p);
                g.setColour (ck::cyan.withAlpha (box.isMouseOver (true) ? 0.8f : 0.45f)); g.strokePath (p, juce::PathStrokeType (1.f));
            }
            juce::Path tri;
            const float ax = r.getRight() - 10.f, ay = r.getCentreY();
            tri.addTriangle (ax - 4.f, ay - 2.f, ax + 4.f, ay - 2.f, ax, ay + 3.f);
            g.setColour (box.findColour (juce::ComboBox::arrowColourId));
            g.fillPath (tri);
            return;
        }
        for (int k = 3; k >= 1; --k)
        {
            g.setColour (juce::Colours::black.withAlpha (0.13f));
            g.fillRoundedRectangle (r.translated (0.5f, (float) k).expanded (k * 0.4f), 4.f + k * 0.4f);
        }
        g.setGradientFill (juce::ColourGradient (bc.brighter (0.15f), 0, r.getY(), bc.darker (0.3f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 4.f);
        g.setColour (juce::Colours::white.withAlpha (0.15f));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 4.f, r.getRight() - 4.f);
        g.setColour (bc.darker (0.8f));
        g.drawRoundedRectangle (r, 4.f, 1.f);
        juce::Path tri;
        const float ax = r.getRight() - 10.f, ay = r.getCentreY();
        tri.addTriangle (ax - 4.f, ay - 2.f, ax + 4.f, ay - 2.f, ax, ay + 3.f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId));
        g.fillPath (tri);
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return bold (11.f); }
    void positionComboBoxText (juce::ComboBox& box, juce::Label& l) override
    {
        l.setBounds (4, 0, box.getWidth() - 20, box.getHeight() - 2);
        l.setFont (getComboBoxFont (box));
        l.setMinimumHorizontalScale (0.55f);
    }
    juce::Font getPopupMenuFont() override { return boldRaw (13.f); }
};

// CRT LOOK: the FX RACK (and the deck MACROS, its portal) look "digital", as if seen on an old TV screen: soft glowing
// knobs (a phosphor ring, no metal cap), soft sliders and pill toggles, green-white phosphor text. The scanlines and the
// glass are painted by the screen itself (crtGlass)
namespace crt
{
inline const juce::Colour glass { 0xff050d0b }, phos { 0xff9dffcf }, phosDim { 0xff2f6b55 };
// the glass over a screen: scanlines, a soft vignette and a slow bright band rolling down (t = seconds)
inline void glassOver (juce::Graphics& g, juce::Rectangle<float> r, float t, float corner = 10.f)
{
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addRoundedRectangle (r, corner);
    g.reduceClipRegion (clip);
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    for (float y = r.getY(); y < r.getBottom(); y += 3.f) g.fillRect (r.getX(), y, r.getWidth(), 1.f);
    const float band = r.getY() + std::fmod (t * 60.f, r.getHeight() + 120.f) - 60.f;
    {
        juce::ColourGradient cg (phos.withAlpha (0.f), 0.f, band - 60.f, phos.withAlpha (0.f), 0.f, band + 60.f, false);
        cg.addColour (0.5, phos.withAlpha (0.035f));
        g.setGradientFill (cg);
        g.fillRect (r.getX(), band - 60.f, r.getWidth(), 120.f);
    }
    juce::ColourGradient v (juce::Colours::transparentBlack, r.getCentreX(), r.getCentreY(), juce::Colours::black.withAlpha (0.3f), r.getX(), r.getY(), true);
    v.addColour (0.8, juce::Colours::transparentBlack);   // (light: the keys in the corners stay easy to read)
    g.setGradientFill (v);
    g.fillRect (r);
}
// a soft glow line (several wide, faint strokes, then a thin bright one)
inline void glowPath (juce::Graphics& g, const juce::Path& p, juce::Colour c, float w, float amt = 1.f)
{
    for (int k = 3; k >= 1; --k)
    {
        g.setColour (c.withAlpha (0.10f * amt));
        g.strokePath (p, juce::PathStrokeType (w + k * 3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (c.withAlpha (0.9f * amt));
    g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
}

class CrtLook : public LookAndFeel
{
public:
    CrtLook()
    {
        setColour (juce::Label::textColourId, crt::phos.withAlpha (0.8f));
        setColour (juce::TextButton::buttonColourId, crt::glass);
        setColour (juce::TextButton::textColourOffId, crt::phos.withAlpha (0.7f));
        setColour (juce::TextButton::textColourOnId, crt::glass);
        setColour (juce::ComboBox::backgroundColourId, crt::glass);
        setColour (juce::ComboBox::textColourId, crt::phos);
        setColour (juce::ComboBox::outlineColourId, crt::phosDim);
    }
    static juce::Colour accentOf (juce::Component& c, int id)
    {
        auto a = c.findColour (id);
        return a.isTransparent() ? crt::phos : a.interpolatedWith (crt::phos, 0.35f);
    }
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.f);
        const float rad = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;
        const auto c = r.getCentre();
        const auto acc = accentOf (s, juce::Slider::rotarySliderFillColourId);
        const float ang = a0 + pos * (a1 - a0);
        // a soft disc: a faint glow in the glass, no edge
        {
            juce::ColourGradient cg (acc.withAlpha (0.16f + 0.10f * pos), c.x, c.y, acc.withAlpha (0.f), c.x + rad, c.y, true);
            g.setGradientFill (cg);
            g.fillEllipse (juce::Rectangle<float> (rad * 2.f, rad * 2.f).withCentre (c));
        }
        const float ar = rad * 0.82f;
        juce::Path track; track.addCentredArc (c.x, c.y, ar, ar, 0.f, a0, a1, true);
        g.setColour (acc.withAlpha (0.16f));
        g.strokePath (track, juce::PathStrokeType (rad * 0.16f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (pos > 0.002f)
        {
            juce::Path val; val.addCentredArc (c.x, c.y, ar, ar, 0.f, a0, ang, true);
            crt::glowPath (g, val, acc, juce::jmax (2.f, rad * 0.12f), s.isEnabled() ? 1.f : 0.4f);
        }
        // the dot: where the knob points
        const juce::Point<float> d (c.x + std::sin (ang) * ar * 0.55f, c.y - std::cos (ang) * ar * 0.55f);
        g.setColour (acc.withAlpha (0.25f)); g.fillEllipse (juce::Rectangle<float> (rad * 0.42f, rad * 0.42f).withCentre (d));
        g.setColour (acc); g.fillEllipse (juce::Rectangle<float> (rad * 0.18f, rad * 0.18f).withCentre (d));
    }
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle st, juce::Slider& s) override
    {
        if (st != juce::Slider::LinearVertical && st != juce::Slider::LinearHorizontal) { LookAndFeel::drawLinearSlider (g, x, y, w, h, pos, 0, 0, st, s); return; }
        const auto acc = accentOf (s, juce::Slider::rotarySliderFillColourId);
        const bool vert = st == juce::Slider::LinearVertical;
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        auto groove = vert ? r.withSizeKeepingCentre (juce::jmin (12.f, r.getWidth() * 0.4f), r.getHeight()) : r.withSizeKeepingCentre (r.getWidth(), juce::jmin (12.f, r.getHeight() * 0.4f));
        g.setColour (acc.withAlpha (0.10f)); g.fillRoundedRectangle (groove, 6.f);
        g.setColour (acc.withAlpha (0.25f)); g.drawRoundedRectangle (groove, 6.f, 1.f);
        auto fill = vert ? groove.withTop (pos) : groove.withRight (pos);
        g.setColour (acc.withAlpha (0.30f)); g.fillRoundedRectangle (fill.expanded (2.f), 7.f);
        g.setColour (acc.withAlpha (0.75f)); g.fillRoundedRectangle (fill, 6.f);
        auto th = vert ? juce::Rectangle<float> (groove.getWidth() + 10.f, 8.f).withCentre ({ groove.getCentreX(), pos })
                       : juce::Rectangle<float> (8.f, groove.getHeight() + 10.f).withCentre ({ pos, groove.getCentreY() });
        g.setColour (acc.withAlpha (0.25f)); g.fillRoundedRectangle (th.expanded (3.f), 6.f);
        g.setColour (crt::phos); g.fillRoundedRectangle (th, 4.f);
    }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.5f);
        const float rr = juce::jmin (r.getHeight() * 0.5f, 9.f);
        const auto acc = accentOf (b, juce::TextButton::buttonOnColourId);
        const bool on = b.getToggleState();
        if (on)
        {
            g.setColour (acc.withAlpha (0.25f)); g.fillRoundedRectangle (r.expanded (2.f), rr + 2.f);
            g.setColour (acc.withAlpha (down ? 0.7f : 0.88f)); g.fillRoundedRectangle (r, rr);
        }
        else
        {
            g.setColour (acc.withAlpha (over ? 0.14f : 0.06f)); g.fillRoundedRectangle (r, rr);
            g.setColour (acc.withAlpha (over ? 0.7f : 0.4f)); g.drawRoundedRectangle (r, rr, 1.f);
        }
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        g.setFont (ck::mono (juce::jmin (11.f, b.getHeight() * 0.5f)));
        const auto acc = accentOf (b, juce::TextButton::buttonOnColourId);
        g.setColour ((b.getToggleState() ? crt::glass : acc).withMultipliedAlpha (b.isEnabled() ? 1.f : 0.45f));
        auto r = b.getLocalBounds().reduced (3, 0);
        if (down) r.translate (0, 1);
        g.drawFittedText (b.getButtonText(), r, juce::Justification::centred, 1, 0.6f);
    }
};
} // namespace ui

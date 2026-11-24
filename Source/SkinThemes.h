#pragma once
// Included from Skin.h only (after SkinFx.h). Drawing for the Gonzo, Soppy Forest and Sewerpunx skins.
// Everything here is decoration painted under the controls or as overlays in the gaps; it never takes clicks.
// Animations are driven by SkinState::pings (a control just moved: where, how much) and FxLook::activity.

namespace ui
{
// ---------------------------------------------------------------------------------------------
// Shared: how much "a control moved near here" energy reaches a point
inline float pingEnergy (const SkinState& s, juce::Point<float> p, float radius)
{
    float e = 0.f;
    for (auto& pg : s.pings)
    {
        const float d = pg.pos.getDistanceFrom (p);
        if (d > radius * 2.5f) continue;
        e += pg.amt * std::exp (-pg.age * 2.2f) * std::exp (-(d * d) / (radius * radius));
    }
    return juce::jmin (2.f, e);
}

// =============================================================================================
// GONZO: acid-blotter checkerboard, cream perforated paper plates, pastel pill knobs, mushroom pads,
// tracers + ripples + tremors when you move things.
const juce::Colour gonzoPink { 0xffee6fa9 }, gonzoWhite { 0xfff8eef1 }, gonzoPaper { 0xfff3eee3 }, gonzoInk { 0xff1c1714 };

inline juce::Colour pastel (juce::Colour c) { return c.interpolatedWith (juce::Colours::white, 0.38f).withMultipliedSaturation (0.95f); }

inline void drawGonzoBackground (juce::Graphics& g, juce::Rectangle<float> r, const SkinState& s)
{
    g.setColour (gonzoWhite);
    g.fillRect (r);
    const float t = (float) s.time;
    const float amp = 7.f + 16.f * juce::jmin (1.f, s.energy());   // waves swell with the effects and your moves
    const float cell = 58.f;
    auto warp = [&] (float x, float y)
    {
        return juce::Point<float> (x + amp * std::sin (y * 0.018f + t * 0.9f) + 6.f * std::sin (y * 0.05f - t * 1.7f),
                                   y + amp * 0.8f * std::sin (x * 0.014f + t * 0.7f));
    };
    for (int yi = -1; yi * cell < r.getHeight() + cell; ++yi)
        for (int xi = -1; xi * cell < r.getWidth() + cell; ++xi)
        {
            if ((xi + yi) % 2 == 0) continue;
            const float x = r.getX() + xi * cell, y = r.getY() + yi * cell;
            juce::Path q;
            const int n = 4;   // curved edges: sample each side
            q.startNewSubPath (warp (x, y));
            for (int k = 1; k <= n; ++k) q.lineTo (warp (x + cell * k / n, y));
            for (int k = 1; k <= n; ++k) q.lineTo (warp (x + cell, y + cell * k / n));
            for (int k = 1; k <= n; ++k) q.lineTo (warp (x + cell - cell * k / n, y + cell));
            for (int k = 1; k <= n; ++k) q.lineTo (warp (x, y + cell - cell * k / n));
            q.closeSubPath();
            g.setColour (gonzoPink.withMultipliedBrightness (0.94f + 0.08f * hash01 (xi, yi)));
            g.fillPath (q);
        }
    // paper fibre
    for (int i = 0; i < 500; ++i)
    {
        g.setColour (juce::Colours::black.withAlpha (0.04f));
        g.fillRect (r.getX() + hash01 (i, 1) * r.getWidth(), r.getY() + hash01 (i, 2) * r.getHeight(), 1.5f, 1.5f);
    }
}

inline void renderGonzoPlate (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, int seed)
{
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.fillRoundedRectangle (r.translated (3.f, 4.f), 7.f);
    g.setColour (gonzoPaper);
    g.fillRoundedRectangle (r, 7.f);
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addRoundedRectangle (r, 7.f);
    g.reduceClipRegion (clip);
    // faint pink bleed of the blotter through the paper
    for (int i = 0; i < 14; ++i)
    {
        const float w = 60.f + 160.f * hash01 (seed, i);
        g.setColour (gonzoPink.withAlpha (0.06f));
        g.fillEllipse (r.getX() + hash01 (seed, i + 30) * r.getWidth() - w * 0.5f, r.getY() + hash01 (seed, i + 60) * r.getHeight() - w * 0.3f, w, w * 0.6f);
    }
    // blotter perforation grid
    const float tile = 44.f;
    g.setColour (juce::Colour (0xffb9b0a3).withAlpha (0.55f));
    const float dash[] { 2.5f, 2.5f };
    for (float x = r.getX() + tile; x < r.getRight(); x += tile)
    {
        juce::Path ln; ln.startNewSubPath (x, r.getY()); ln.lineTo (x, r.getBottom());
        juce::Path d; juce::PathStrokeType (0.8f).createDashedStroke (d, ln, dash, 2);
        g.fillPath (d);
    }
    for (float y = r.getY() + tile; y < r.getBottom(); y += tile)
    {
        juce::Path ln; ln.startNewSubPath (r.getX(), y); ln.lineTo (r.getRight(), y);
        juce::Path d; juce::PathStrokeType (0.8f).createDashedStroke (d, ln, dash, 2);
        g.fillPath (d);
    }
    // paper grain
    juce::Random rnd (seed * 3 + 1);
    for (int i = 0; i < (int) (r.getWidth() * r.getHeight() / 160.f); ++i)
    {
        g.setColour ((rnd.nextBool() ? juce::Colours::black : juce::Colours::white).withAlpha (0.05f));
        g.fillRect (r.getX() + rnd.nextFloat() * r.getWidth(), r.getY() + rnd.nextFloat() * r.getHeight(), 1.2f, 1.2f);
    }
    // striped tab
    auto tab = juce::Rectangle<float> (r.getRight() - 112.f, r.getY() + 3.f, 70.f, 8.f);
    g.setColour (pastel (accent));
    g.fillRect (tab);
    g.setColour (gonzoInk);
    for (float x = tab.getX() - 6; x < tab.getRight(); x += 8.f)
    {
        juce::Path s; s.addQuadrilateral (x, tab.getBottom(), x + 3.5f, tab.getBottom(), x + 9.5f, tab.getY(), x + 6.f, tab.getY());
        g.fillPath (s);
    }
    g.restoreState(); g.saveState();
    // stitched border
    g.setColour (juce::Colour (0xff8f8578));
    juce::Path border; border.addRoundedRectangle (r.reduced (5.f), 5.f);
    juce::Path db; const float bd[] { 4.f, 3.f };
    juce::PathStrokeType (1.f).createDashedStroke (db, border, bd, 2);
    g.fillPath (db);
    g.setColour (juce::Colour (0xffbdb3a6));
    g.drawRoundedRectangle (r, 7.f, 1.5f);
}

// Icons embossed on the pill knobs
enum Icon { icStar, icBars, icArrows, icNote, icHourglass, icTriUp, icTriDown, icFrog, icInfinity, icBolt, icDiamond, icHeart,
            icSkull, icLips, icDice, icBerry, icSmiley, icSnow, icSpiral, icWave, icSquare, icCircles, icSun };

inline Icon iconFor (const juce::String& id)
{
    auto e = [&] (const char* s) { return id.endsWith (s); };
    if (e ("svVox") || e ("pd_jit")) return icLips;
    if (e ("svDrm")) return icDice;
    if (e ("svBas")) return icBerry;
    if (e ("svMus") || e ("_mix")) return icSmiley;
    if (e ("_gain") || id == "mgain" || id == "inMon") return icBars;
    if (e ("_pan")) return icArrows;
    if (e ("_pitch")) return icNote;
    if (e ("_rate") || e ("glitchGrid")) return icHourglass;
    if (e ("_hp")) return icTriUp;
    if (e ("_lp")) return icTriDown;
    if (e ("jumpQ")) return icFrog;
    if (e ("loopLen")) return icInfinity;
    if (e ("repLen") || id == "pp_time") return icCircles;
    if (e ("chopRate") || id == "ds_drive") return icBolt;
    if (e ("chopLen") || e ("glitchSize")) return icDiamond;
    if (e ("chopPos") || id == "pp_fb") return icHeart;
    if (e ("glitchAmt") || e ("tdDepth")) return icSkull;
    if (id.startsWith ("fz_")) return icSnow;
    if (id == "rv_size") return icSpiral;
    if (id == "rv_damp") return icSun;
    if (id == "gt_rate") return icSquare;
    if (id == "pd_semi" || id == "ds_crush" || id.startsWith ("ml_") || id == "gt_depth") return icWave;
    return icStar;
}

inline void drawIcon (juce::Graphics& g, Icon ic, juce::Rectangle<float> b, juce::Colour c, float stroke)
{
    const float x = b.getX(), y = b.getY(), w = b.getWidth(), h = b.getHeight(), cx = b.getCentreX(), cy = b.getCentreY();
    juce::Path p;
    juce::PathStrokeType st (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (c);
    switch (ic)
    {
        case icBars: for (int i = 0; i < 4; ++i) { const float bh = h * (0.3f + 0.2f * i); g.fillRoundedRectangle (x + w * (0.1f + i * 0.22f), y + h - bh, w * 0.14f, bh, 1.f); } return;
        case icArrows: p.startNewSubPath (x, cy); p.lineTo (x + w, cy); p.startNewSubPath (x + w * 0.25f, cy - h * 0.25f); p.lineTo (x, cy); p.lineTo (x + w * 0.25f, cy + h * 0.25f);
                       p.startNewSubPath (x + w * 0.75f, cy - h * 0.25f); p.lineTo (x + w, cy); p.lineTo (x + w * 0.75f, cy + h * 0.25f); g.strokePath (p, st); return;
        case icNote: g.fillEllipse (x + w * 0.1f, y + h * 0.62f, w * 0.42f, h * 0.32f); p.startNewSubPath (x + w * 0.5f, y + h * 0.78f); p.lineTo (x + w * 0.5f, y + h * 0.05f);
                     p.quadraticTo (x + w * 0.75f, y + h * 0.2f, x + w * 0.9f, y + h * 0.42f); g.strokePath (p, st); return;
        case icHourglass: p.addTriangle (x + w * 0.15f, y, x + w * 0.85f, y, cx, cy); p.addTriangle (x + w * 0.15f, y + h, x + w * 0.85f, y + h, cx, cy); g.strokePath (p, st); return;
        case icTriUp: p.addTriangle (x, y + h * 0.9f, x + w, y + h * 0.9f, cx, y + h * 0.05f); g.strokePath (p, st); return;
        case icTriDown: p.addTriangle (x, y + h * 0.1f, x + w, y + h * 0.1f, cx, y + h * 0.95f); g.strokePath (p, st); return;
        case icFrog: p.addEllipse (x + w * 0.05f, y + h * 0.3f, w * 0.9f, h * 0.65f); p.addEllipse (x + w * 0.1f, y + h * 0.05f, w * 0.3f, h * 0.35f);
                     p.addEllipse (x + w * 0.6f, y + h * 0.05f, w * 0.3f, h * 0.35f); g.strokePath (p, st);
                     { juce::Path m; m.startNewSubPath (x + w * 0.3f, y + h * 0.7f); m.quadraticTo (cx, y + h * 0.85f, x + w * 0.7f, y + h * 0.7f); g.strokePath (m, st); } return;
        case icInfinity: p.startNewSubPath (cx, cy); p.cubicTo (x + w * 0.7f, y, x + w * 1.05f, y + h * 0.5f, x + w * 0.75f, y + h * 0.8f);
                         p.cubicTo (x + w * 0.6f, y + h * 0.95f, cx + w * 0.05f, cy + h * 0.1f, cx, cy);
                         p.cubicTo (x + w * 0.3f, y, x - w * 0.05f, y + h * 0.5f, x + w * 0.25f, y + h * 0.8f);
                         p.cubicTo (x + w * 0.4f, y + h * 0.95f, cx - w * 0.05f, cy + h * 0.1f, cx, cy); g.strokePath (p, st); return;
        case icBolt: p.startNewSubPath (x + w * 0.62f, y); p.lineTo (x + w * 0.2f, y + h * 0.56f); p.lineTo (x + w * 0.5f, y + h * 0.56f);
                     p.lineTo (x + w * 0.38f, y + h); p.lineTo (x + w * 0.82f, y + h * 0.42f); p.lineTo (x + w * 0.52f, y + h * 0.42f); p.closeSubPath(); g.strokePath (p, st); return;
        case icDiamond: p.addQuadrilateral (cx, y, x + w, cy, cx, y + h, x, cy); g.strokePath (p, st); return;
        case icHeart: p.startNewSubPath (cx, y + h * 0.95f); p.cubicTo (x - w * 0.1f, y + h * 0.5f, x + w * 0.15f, y - h * 0.1f, cx, y + h * 0.28f);
                      p.cubicTo (x + w * 0.85f, y - h * 0.1f, x + w * 1.1f, y + h * 0.5f, cx, y + h * 0.95f); g.strokePath (p, st); return;
        case icSkull: p.addEllipse (x + w * 0.1f, y, w * 0.8f, h * 0.72f); p.addRectangle (x + w * 0.3f, y + h * 0.68f, w * 0.4f, h * 0.28f); g.strokePath (p, st);
                      g.fillEllipse (x + w * 0.24f, y + h * 0.28f, w * 0.18f, h * 0.18f); g.fillEllipse (x + w * 0.58f, y + h * 0.28f, w * 0.18f, h * 0.18f); return;
        case icLips: p.startNewSubPath (x, cy); p.quadraticTo (x + w * 0.3f, y, cx, y + h * 0.3f); p.quadraticTo (x + w * 0.7f, y, x + w, cy);
                     p.quadraticTo (cx, y + h * 1.05f, x, cy); p.closeSubPath(); g.strokePath (p, st);
                     { juce::Path m; m.startNewSubPath (x + w * 0.1f, cy); m.quadraticTo (cx, cy + h * 0.12f, x + w * 0.9f, cy); g.strokePath (m, st); } return;
        case icDice: p.addRoundedRectangle (x + w * 0.05f, y + h * 0.05f, w * 0.9f, h * 0.9f, w * 0.15f); g.strokePath (p, st);
                     for (auto pt : { juce::Point<float> (0.3f, 0.3f), { 0.7f, 0.3f }, { 0.5f, 0.5f }, { 0.3f, 0.7f }, { 0.7f, 0.7f } })
                         g.fillEllipse (x + w * pt.x - w * 0.07f, y + h * pt.y - h * 0.07f, w * 0.14f, h * 0.14f); return;
        case icBerry: p.startNewSubPath (cx, y + h); p.cubicTo (x - w * 0.05f, y + h * 0.6f, x, y + h * 0.15f, cx, y + h * 0.22f);
                      p.cubicTo (x + w, y + h * 0.15f, x + w * 1.05f, y + h * 0.6f, cx, y + h); g.strokePath (p, st);
                      for (int i = 0; i < 5; ++i) g.fillEllipse (x + w * (0.3f + 0.2f * (i % 3)), y + h * (0.4f + 0.18f * (i / 3)), 1.6f, 1.6f); return;
        case icSmiley: p.addEllipse (b); g.strokePath (p, st); g.fillEllipse (x + w * 0.28f, y + h * 0.3f, w * 0.12f, h * 0.14f); g.fillEllipse (x + w * 0.6f, y + h * 0.3f, w * 0.12f, h * 0.14f);
                       { juce::Path m; m.startNewSubPath (x + w * 0.25f, y + h * 0.6f); m.quadraticTo (cx, y + h * 0.85f, x + w * 0.75f, y + h * 0.6f); g.strokePath (m, st); } return;
        case icSnow: for (int k = 0; k < 3; ++k) { const float a = k * juce::MathConstants<float>::pi / 3.f; p.startNewSubPath (cx - std::cos (a) * w * 0.5f, cy - std::sin (a) * h * 0.5f);
                                                   p.lineTo (cx + std::cos (a) * w * 0.5f, cy + std::sin (a) * h * 0.5f); } g.strokePath (p, st); return;
        case icSpiral: p.startNewSubPath (cx, cy); for (int k = 1; k < 40; ++k) { const float a = k * 0.42f, rr = k / 40.f * w * 0.5f; p.lineTo (cx + std::cos (a) * rr, cy + std::sin (a) * rr); } g.strokePath (p, st); return;
        case icWave: p.startNewSubPath (x, cy); for (int k = 1; k <= 20; ++k) p.lineTo (x + w * k / 20.f, cy + std::sin (k / 20.f * 6.3f * 1.5f) * h * 0.32f); g.strokePath (p, st); return;
        case icSquare: p.addRectangle (x + w * 0.15f, y + h * 0.15f, w * 0.7f, h * 0.7f); g.strokePath (p, st); return;
        case icCircles: p.addEllipse (x, y + h * 0.25f, w * 0.5f, h * 0.5f); p.addEllipse (x + w * 0.5f, y + h * 0.25f, w * 0.5f, h * 0.5f); g.strokePath (p, st); return;
        case icSun: p.addEllipse (x + w * 0.3f, y + h * 0.3f, w * 0.4f, h * 0.4f);
                    for (int k = 0; k < 8; ++k) { const float a = k * juce::MathConstants<float>::pi / 4.f; p.startNewSubPath (cx + std::cos (a) * w * 0.3f, cy + std::sin (a) * h * 0.3f);
                                                  p.lineTo (cx + std::cos (a) * w * 0.5f, cy + std::sin (a) * h * 0.5f); } g.strokePath (p, st); return;
        case icStar: default:
            for (int k = 0; k < 10; ++k)
            {
                const float a = -juce::MathConstants<float>::halfPi + k * juce::MathConstants<float>::pi / 5.f, rr = (k % 2 ? 0.22f : 0.5f);
                const juce::Point<float> pt (cx + std::cos (a) * w * rr, cy + std::sin (a) * h * rr);
                if (k == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            p.closeSubPath(); g.strokePath (p, st); return;
    }
}

// A pastel pressed-pill knob: embossed icon, score line pointing at the value, value text on top.
inline void drawPillKnob (juce::Graphics& g, juce::Point<float> c, float fr, float ang, juce::Colour accent, Icon ic, const juce::String& value, bool showIcon)
{
    const auto base = pastel (accent);
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillEllipse (c.x - fr + 1.5f, c.y - fr * 0.92f + 3.f, fr * 2.f, fr * 1.84f);
    g.setGradientFill (juce::ColourGradient (base.brighter (0.25f), c.x - fr * 0.4f, c.y - fr, base.darker (0.2f), c.x + fr * 0.5f, c.y + fr, true));
    g.fillEllipse (c.x - fr, c.y - fr * 0.92f, fr * 2.f, fr * 1.84f);
    g.setColour (base.darker (0.35f));
    g.drawEllipse (c.x - fr, c.y - fr * 0.92f, fr * 2.f, fr * 1.84f, 1.2f);
    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.fillEllipse (c.x - fr * 0.55f, c.y - fr * 0.78f, fr * 0.7f, fr * 0.32f);
    // chalky speckle
    for (int k = 0; k < 10; ++k)
    {
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillEllipse (c.x + (hash01 (k, (int) fr) - 0.5f) * fr * 1.4f, c.y + (hash01 (k + 9, (int) fr) - 0.5f) * fr * 1.3f, 1.2f, 1.2f);
    }
    if (showIcon)
    {
        auto ib = juce::Rectangle<float> (c.x - fr * 0.55f, c.y - fr * 0.5f, fr * 1.1f, fr * 1.0f);
        drawIcon (g, ic, ib.translated (0.f, 1.f), juce::Colours::white.withAlpha (0.6f), 1.6f);
        drawIcon (g, ic, ib, base.darker (0.45f).withAlpha (0.8f), 1.6f);
    }
    // score line = the pointer
    g.setColour (base.darker (0.6f));
    g.drawLine (c.x + std::sin (ang) * fr * 0.62f, c.y - std::cos (ang) * fr * 0.62f, c.x + std::sin (ang) * fr * 0.95f, c.y - std::cos (ang) * fr * 0.95f, 2.2f);
    g.setColour (gonzoInk);
    g.setFont (bold (juce::jlimit (9.f, 14.f, fr * 0.72f)));
    g.drawFittedText (value, juce::Rectangle<float> (c.x - fr, c.y - 7.f, fr * 2.f, 14.f).toNearestInt(), juce::Justification::centred, 1, 0.55f);
}

// Hot-cue pad as a mushroom lying on its side: pale stem, cap in the deck colour when the cue is set.
inline void drawMushroomPad (juce::Graphics& g, juce::Rectangle<float> r, bool set, bool down, juce::Colour accent, int number, float wiggle)
{
    if (down) r.translate (1.f, 1.f);
    const float capW = juce::jmin (r.getWidth() * 0.32f, r.getHeight() * 0.9f);
    auto stem = r.withTrimmedRight (capW * 0.6f).reduced (2.f, r.getHeight() * 0.28f);
    stem = stem.withY (stem.getY() + wiggle);
    g.setColour (juce::Colours::black.withAlpha (0.2f));
    g.fillRoundedRectangle (stem.translated (1.5f, 2.f), stem.getHeight() * 0.5f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffff8ea), 0, stem.getY(), juce::Colour (0xffd9c8a8), 0, stem.getBottom(), false));
    g.fillRoundedRectangle (stem, stem.getHeight() * 0.5f);
    g.setColour (juce::Colour (0xff8c7a60));
    g.drawRoundedRectangle (stem, stem.getHeight() * 0.5f, 1.f);
    auto cap = juce::Rectangle<float> (r.getRight() - capW, r.getY() + 1.f - wiggle * 0.5f, capW, r.getHeight() - 2.f);
    juce::Path cp;
    cp.addPieSegment (cap.withX (cap.getX() - capW * 0.5f), -juce::MathConstants<float>::pi, 0.f, 0.f);   // a half-dome facing right
    cp.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, cap.getX(), cap.getCentreY()).translated (-cap.getHeight() * 0.0f, 0.f));
    auto capCol = set ? pastel (accent) : juce::Colour (0xffc9925a);
    juce::Path dome; dome.addEllipse (cap.getX() - capW * 0.35f, cap.getY(), capW * 1.25f, cap.getHeight());
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (juce::Rectangle<float> (cap.getX() - 1.f, cap.getY() - 2.f, capW + 4.f, cap.getHeight() + 4.f).toNearestInt());
        g.setGradientFill (juce::ColourGradient (capCol.brighter (0.3f), cap.getX(), cap.getY(), capCol.darker (0.35f), cap.getRight(), cap.getBottom(), false));
        g.fillPath (dome);
        g.setColour (capCol.darker (0.6f));
        g.strokePath (dome, juce::PathStrokeType (1.2f));
        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.fillEllipse (cap.getX() + capW * 0.2f, cap.getY() + cap.getHeight() * 0.15f, capW * 0.3f, cap.getHeight() * 0.18f);
    }
    g.setColour (gonzoInk);
    g.setFont (bold (12.f));
    g.drawText (juce::String (number), stem, juce::Justification::centred);
}

// Over everything in Gonzo: tracer afterimages and ripples from whatever you just moved.
inline void drawGonzoOverlay (juce::Graphics& g, juce::Rectangle<float> r, const SkinState& s)
{
    juce::ignoreUnused (r);
    for (auto& p : s.pings)
    {
        const float life = 1.f - p.age / 1.4f;
        if (life <= 0.f) continue;
        const float a = juce::jmin (1.f, p.amt) * life;
        for (int j = 0; j < 6; ++j)   // tracers: afterimages trailing off down-right, hue-shifting
        {
            const float off = (j + 1) * (4.f + 10.f * p.age);
            g.setColour (juce::Colour::fromHSV (fract (j * 0.13f + (float) s.time * 0.3f + p.seed * 0.1f), 0.55f, 1.f, 0.42f * a * (1.f - j / 6.f)));
            g.drawEllipse (p.pos.x - p.radius + off, p.pos.y - p.radius + off * 0.6f, p.radius * 2.f, p.radius * 2.f, 2.5f);
        }
        const float rr = p.radius + p.age * 140.f;   // ripple
        g.setColour (gonzoPink.withAlpha (0.5f * a));
        g.drawEllipse (p.pos.x - rr, p.pos.y - rr, rr * 2.f, rr * 2.f, 3.f * life);
    }
}

// =============================================================================================
// SOPPY FOREST: bark plates furred with moss, mushrooms that sway and dance, opal gem pads, bokeh light.
const juce::Colour moss1 { 0xff5d8a22 }, moss2 { 0xff3e6418 }, moss3 { 0xff8fb83a }, bark { 0xff3a2818 };

inline void drawForestBackground (juce::Graphics& g, juce::Rectangle<float> r, const SkinState& s)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1c2a12), r.getCentreX(), r.getY(), juce::Colour (0xff070a05), r.getCentreX(), r.getBottom(), false));
    g.fillRect (r);
    const float t = (float) s.time;
    for (int i = 0; i < 46; ++i)   // bokeh: drifting out-of-focus forest light
    {
        const float rad = 10.f + 45.f * hash01 (i, 31);
        const float x = r.getX() + fract (hash01 (i, 32) + t * 0.004f * (0.5f + hash01 (i, 33))) * r.getWidth();
        const float y = r.getY() + hash01 (i, 34) * r.getHeight() + std::sin (t * 0.3f + i) * 6.f;
        const auto c = (i % 3 == 0 ? juce::Colour (0xffffd27a) : juce::Colour (0xffb8e06a)).withAlpha (0.12f + 0.08f * std::sin (t * 0.7f + i));
        g.setGradientFill (juce::ColourGradient (c, x, y, c.withAlpha (0.f), x + rad, y, true));
        g.fillEllipse (x - rad, y - rad, rad * 2.f, rad * 2.f);
    }
}

inline void mossClump (juce::Graphics& g, float x, float y, float size, int seed)
{
    for (int k = 0; k < 9; ++k)
    {
        const float dx = (hash01 (seed, k) - 0.5f) * size, dy = (hash01 (seed, k + 40) - 0.5f) * size * 0.6f;
        const float rr = size * (0.18f + 0.22f * hash01 (seed, k + 80));
        const juce::Colour c = k % 3 == 0 ? moss3 : (k % 3 == 1 ? moss1 : moss2);
        g.setColour (c.withMultipliedBrightness (0.8f + 0.4f * hash01 (seed, k + 120)));
        g.fillEllipse (x + dx - rr, y + dy - rr, rr * 2.f, rr * 2.f);
    }
}

inline void renderForestPlate (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, int seed)
{
    juce::ignoreUnused (accent);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (r.translated (3.f, 4.f), 9.f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3d2b1b), r.getX(), r.getY(), juce::Colour (0xff1b130b), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 9.f);
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addRoundedRectangle (r, 9.f);
    g.reduceClipRegion (clip);
    // wood grain
    for (int i = 0; i < (int) (r.getHeight() / 3.f); ++i)
    {
        const float y0 = r.getY() + i * 3.f + hash01 (seed, i) * 2.f;
        juce::Path gr; gr.startNewSubPath (r.getX(), y0);
        for (float x = r.getX(); x <= r.getRight(); x += 30.f)
            gr.lineTo (x, y0 + 2.f * std::sin (x * 0.01f + i * 0.7f + seed));
        g.setColour ((i % 2 ? juce::Colour (0xff4e3a25) : juce::Colours::black).withAlpha (0.14f));
        g.strokePath (gr, juce::PathStrokeType (1.f));
    }
    // damp dark patches + lichen
    for (int i = 0; i < 20; ++i)
    {
        const float w = 30.f + 100.f * hash01 (seed, i + 200);
        g.setColour ((i % 4 == 0 ? juce::Colour (0xff6d7a3a) : juce::Colours::black).withAlpha (i % 4 == 0 ? 0.12f : 0.18f));
        g.fillEllipse (r.getX() + hash01 (seed, i + 210) * r.getWidth() - w * 0.5f, r.getY() + hash01 (seed, i + 220) * r.getHeight() - w * 0.25f, w, w * 0.5f);
    }
    // thick moss fur on the top edge, patches down the left edge and along the bottom
    for (float x = r.getX() - 4.f; x < r.getRight() + 4.f; x += 5.f)
    {
        const float th = 5.f + 9.f * hash01 ((int) x, seed) + 4.f * std::sin (x * 0.03f + seed);
        mossClump (g, x, r.getY() + th * 0.35f, th, (int) x * 7 + seed);
    }
    for (float y = r.getY(); y < r.getBottom(); y += 6.f)
        if (hash01 ((int) y, seed + 3) < 0.7f) mossClump (g, r.getX() + 3.f, y, 6.f + 6.f * hash01 ((int) y, seed + 4), (int) y * 13 + seed);
    for (float x = r.getX(); x < r.getRight(); x += 7.f)
        if (hash01 ((int) x, seed + 5) < 0.35f) mossClump (g, x, r.getBottom() - 2.f, 5.f + 6.f * hash01 ((int) x, seed + 6), (int) x * 3 + seed);
    g.restoreState(); g.saveState();
    g.setColour (juce::Colour (0xff0d0905));
    g.drawRoundedRectangle (r, 9.f, 2.5f);
    g.setColour (juce::Colour (0xffc9a46a).withAlpha (0.08f));
    g.drawRoundedRectangle (r.reduced (2.f), 7.f, 1.f);
}

// Live moss: strands along the top edge that sway, harder when the plate's controls are moved; dew that glints.
inline void drawMossSway (juce::Graphics& g, juce::Rectangle<float> r, float t, float sway, int seed)
{
    const float amp = 1.2f + 6.f * juce::jmin (1.5f, sway);
    for (float x = r.getX() + 3.f; x < r.getRight() - 3.f; x += 7.f)
    {
        const float h = 5.f + 9.f * hash01 ((int) x, seed + 11);
        const float ph = t * (1.1f + 0.6f * hash01 ((int) x, seed + 12)) + x * 0.04f;
        const float tipX = x + std::sin (ph) * amp, tipY = r.getY() - h * 0.4f + 2.f;
        juce::Path s;
        s.startNewSubPath (x, r.getY() + 4.f);
        s.quadraticTo (x + std::sin (ph) * amp * 0.4f, r.getY() + 1.f, tipX, tipY);
        g.setColour ((hash01 ((int) x, seed + 13) < 0.5f ? moss3 : moss1).withAlpha (0.9f));
        g.strokePath (s, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (hash01 ((int) x, seed + 14) < 0.12f)   // dew drop
        {
            const float gl = 0.4f + 0.6f * std::max (0.f, std::sin (t * 1.7f + x));
            g.setColour (juce::Colour (0xffd9f6ff).withAlpha (0.55f * gl));
            g.fillEllipse (tipX - 1.6f, tipY - 1.6f, 3.2f, 3.4f);
            g.setColour (juce::Colours::white.withAlpha (0.9f * gl));
            g.fillEllipse (tipX - 0.7f, tipY - 1.0f, 1.f, 1.f);
        }
    }
}

inline void drawMushroom (juce::Graphics& g, juce::Point<float> base, float size, float rot, float squash, int seed)
{
    juce::Graphics::ScopedSaveState ss (g);
    g.addTransform (juce::AffineTransform::scale (1.f + (1.f - squash) * 0.5f, squash).rotated (rot).translated (base.x, base.y));
    const float sw = size * 0.26f, sh = size * 0.62f, cw = size * 0.58f, ch = size * 0.62f;
    juce::Path stem;
    stem.startNewSubPath (-sw * 0.6f, 0.f);
    stem.quadraticTo (-sw * 0.4f, -sh * 0.5f, -sw * 0.5f, -sh);
    stem.lineTo (sw * 0.5f, -sh);
    stem.quadraticTo (sw * 0.45f, -sh * 0.5f, sw * 0.6f, 0.f);
    stem.closeSubPath();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff1e6cf), -sw, 0, juce::Colour (0xffb8a581), sw, 0, false));
    g.fillPath (stem);
    juce::Path cap;
    cap.startNewSubPath (-cw, -sh + ch * 0.2f);
    cap.cubicTo (-cw * 1.05f, -sh - ch * 0.9f, cw * 1.05f, -sh - ch * 0.9f, cw, -sh + ch * 0.2f);
    cap.quadraticTo (0.f, -sh - ch * 0.05f, -cw, -sh + ch * 0.2f);
    cap.closeSubPath();
    const auto capCol = juce::Colour (0xffb7834a).interpolatedWith (juce::Colour (0xffd9b07a), hash01 (seed, 1));
    g.setGradientFill (juce::ColourGradient (capCol.brighter (0.35f), -cw * 0.3f, -sh - ch, capCol.darker (0.45f), cw, -sh, false));
    g.fillPath (cap);
    g.setColour (juce::Colour (0xff2a1a0c).withAlpha (0.7f));
    g.strokePath (cap, juce::PathStrokeType (0.9f));
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.fillEllipse (-cw * 0.45f, -sh - ch * 0.75f, cw * 0.4f, ch * 0.25f);
}

// Over everything in Soppy Forest: mushrooms growing out of the seams. They sway on their own; moving a
// control nearby makes them dance (bounce, squash, wobble), harder the bigger the change.
inline void drawForestOverlay (juce::Graphics& g, const std::vector<std::pair<juce::Rectangle<float>, float>>& plates, const SkinState& s)
{
    const float t = (float) s.time;
    int idx = 0;
    for (auto& [r, act] : plates)
    {
        const int n = r.getWidth() > 600.f ? 4 : 2;
        for (int i = 0; i < n; ++i, ++idx)
        {
            // spots chosen to sit on plate edges away from the main controls
            const float fx = n == 4 ? std::array<float, 4> { 0.004f, 0.442f, 0.857f, 0.996f } [(size_t) i] : (i == 0 ? 0.03f : 0.97f);
            const juce::Point<float> base (r.getX() + fx * r.getWidth() + (hash01 (idx, 3) - 0.5f) * 10.f, r.getBottom() - 1.f);
            const int cluster = 1 + (int) (hash01 (idx, 4) * 2.99f);
            for (int c = 0; c < cluster; ++c)
            {
                const auto b = base + juce::Point<float> ((c - cluster * 0.5f) * 9.f, -c * 1.5f);
                const float size = 20.f + 12.f * hash01 (idx * 5 + c, 5);
                const float e = juce::jmin (1.5f, pingEnergy (s, b, 160.f) + act * 0.6f);
                const float ph = t * (1.3f + 0.5f * hash01 (idx, c)) + idx * 1.7f + c;
                const float rot = std::sin (ph) * 0.06f + std::sin (t * 9.f + c * 2.f + idx) * 0.32f * e;
                const float bounce = std::abs (std::sin (t * 8.f + idx + c)) * 5.f * e;
                const float squash = 1.f - 0.18f * e * std::abs (std::sin (t * 8.f + idx + c + 1.2f));
                drawMushroom (g, b.translated (0.f, -bounce), size, rot, squash, idx * 7 + c);
            }
        }
    }
}

// Pad as an opal gem: shifting iridescent pastel, deck-tinted when a cue is stored.
inline void drawOpalPad (juce::Graphics& g, juce::Rectangle<float> r, bool set, bool down, juce::Colour accent, int number, float t, int seed)
{
    if (down) r.translate (1.f, 1.f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRoundedRectangle (r.translated (1.5f, 2.f), 6.f);
    juce::ColourGradient gr (juce::Colours::white, r.getX(), r.getY(), juce::Colours::white, r.getRight(), r.getBottom(), false);
    gr.clearColours();
    for (int k = 0; k <= 5; ++k)
    {
        const float hue = fract (k * 0.17f + t * 0.05f + seed * 0.11f);
        auto c = juce::Colour::fromHSV (hue, 0.35f, 1.f, 1.f);
        if (set) c = c.interpolatedWith (accent, 0.55f);
        gr.addColour (k / 5.0, c);
    }
    g.setGradientFill (gr);
    g.fillRoundedRectangle (r, 6.f);
    for (int k = 0; k < 6; ++k)   // play of colour flecks
    {
        g.setColour (juce::Colour::fromHSV (fract (hash01 (seed, k) + t * 0.1f), 0.6f, 1.f, 0.45f));
        g.fillEllipse (r.getX() + hash01 (seed, k + 10) * r.getWidth(), r.getY() + hash01 (seed, k + 20) * r.getHeight(), 4.f, 2.5f);
    }
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.fillRoundedRectangle (r.reduced (4.f, 0.f).withHeight (r.getHeight() * 0.3f).translated (0.f, 2.f), 4.f);
    g.setColour (juce::Colour (0xff2a1d10));
    g.drawRoundedRectangle (r, 6.f, 1.6f);
    g.setColour (juce::Colour (0xff1d1530));
    g.setFont (bold (13.f));
    g.drawText (juce::String (number), r, juce::Justification::centred);
}

// =============================================================================================
// SEWERPUNX: braided cables that twitch and spark when you move controls near them
} // namespace ui

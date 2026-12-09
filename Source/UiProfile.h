#pragma once
#include "Breakdown.h"
#include <map>

// How the app looks for this user: where the containers sit, which are in their own windows, the order and colours of the
// kit ranks, and the bars on screen. App-wide (not in the session): Profiles/Current.xml, and named profiles beside it.
namespace ui
{
enum Zone { zTop = 0, zDeck, zWave, zScreen, zKit, zCards, zRack, numZones };
inline const char* zoneIds[numZones] { "top", "deck", "wave", "screen", "kit", "cards", "rack" };
inline const char* zoneNames[numZones] { "TOP BAR", "DECK", "WAVEFORM", "SCREEN", "KIT", "OTHER DECKS", "FX BUSES" };
// the size a container likes (px on the 1580 x 1070 board). Bars keep their height in a column; the others share the rest
inline const int zoneNatW[numZones] { 1560, 240, 690, 620, 1560, 1560, 1560 };
inline const int zoneNatH[numZones] { 100, 300, 300, 300, 472, 112, 28 };
inline bool zoneIsBar (int z) { return z == zTop || z == zCards || z == zRack; }

// Rows and columns of containers. Every container is in it exactly once, so nothing can overlap or get lost.
class LayoutTree
{
public:
    struct Node { int zone = -1; bool row = false; float w = 1.f; std::vector<std::unique_ptr<Node>> kids; Node* parent = nullptr; };
    struct Border { juce::Rectangle<int> r; Node* a; Node* b; bool row; };
    static constexpr int gap = 6;
    static const char* defaultText() { return "1:C(100:top,300:R(240:deck,690:wave,620:screen),472:kit,112:cards,28:rack)"; }
    static const char* classicText() { return "1:C(100:top,640:R(150:deck,1060:C(230:wave,410:kit),342:screen),234:cards,28:rack)"; }
    static const char* kitFirstText() { return "1:C(100:top,472:kit,300:R(240:deck,690:wave,620:screen),112:cards,28:rack)"; }

    LayoutTree() { set (defaultText()); }
    bool set (const juce::String& text)
    {
        auto p = text.getCharPointer();
        auto n = parse (p, 0);
        int seen[numZones] {};
        if (n == nullptr || ! p.isEmpty() || ! count (*n, seen)) return false;
        for (int s : seen) if (s != 1) return false;
        root = std::move (n);
        return true;
    }
    juce::String text() const { juce::String s; write (*root, s); return s; }

    // rects of the containers shown (hidden = in their own windows), and the borders between them
    void place (juce::Rectangle<int> area, const bool (&hidden)[numZones], juce::Rectangle<int> (&out)[numZones], std::vector<Border>& borders) const
    {
        for (auto& o : out) o = {};
        borders.clear();
        if (shown (*root, hidden)) place (*root, area, hidden, out, borders);
    }
    void swap (int a, int b)
    {
        auto *x = find (*root, a), *y = find (*root, b);
        if (x == nullptr || y == nullptr || x == y) return;
        std::swap (x->zone, y->zone);
        if (x->parent == y->parent) std::swap (x->w, y->w);   // the same column or row: each keeps its size
        else for (auto* n : { x, y }) if (n->parent != nullptr && ! n->parent->row) n->w = (float) zoneNatH[n->zone];   // in a row the place keeps its width
    }
    // the border between two neighbours moves by px (sizes = their sizes when the drag began)
    static void resize (const Border& b, int sizeA, int sizeB, int px)
    {
        const int lo = 24, minA = juce::jmin (sizeA, b.a->zone == zRack ? lo : 64), minB = juce::jmin (sizeB, b.b->zone == zRack ? lo : 64);
        px = juce::jlimit (minA - sizeA, sizeB - minB, px);
        b.a->w = (float) (sizeA + px); b.b->w = (float) (sizeB - px);
    }
    // all neighbours get their size on screen as their weight, so a drag moves only the two at the border
    void pin (Node& parent, const bool (&hidden)[numZones], const juce::Rectangle<int> (&rects)[numZones])
    {
        for (auto& k : parent.kids) if (shown (*k, hidden)) { const auto r = bounds (*k, hidden, rects); k->w = (float) (parent.row ? r.getWidth() : r.getHeight()); }
    }
    static juce::Rectangle<int> bounds (const Node& n, const bool (&hidden)[numZones], const juce::Rectangle<int> (&rects)[numZones])
    {
        if (n.zone >= 0) return hidden[n.zone] ? juce::Rectangle<int>() : rects[n.zone];
        juce::Rectangle<int> r;
        for (auto& k : n.kids) r = r.isEmpty() ? bounds (*k, hidden, rects) : (bounds (*k, hidden, rects).isEmpty() ? r : r.getUnion (bounds (*k, hidden, rects)));
        return r;
    }

private:
    std::unique_ptr<Node> root;
    static std::unique_ptr<Node> parse (juce::String::CharPointerType& p, int depth)
    {
        if (depth > 6) return nullptr;
        auto n = std::make_unique<Node>();
        juce::String num;
        while (p.isDigit() || *p == '.') num << juce::String::charToString (p.getAndAdvance());
        if (num.isEmpty() || p.getAndAdvance() != ':') return nullptr;
        n->w = juce::jlimit (1.f, 4000.f, num.getFloatValue());
        if (*p == 'R' || *p == 'C')
        {
            n->row = p.getAndAdvance() == 'R';
            if (p.getAndAdvance() != '(') return nullptr;
            for (;;)
            {
                auto k = parse (p, depth + 1);
                if (k == nullptr || n->kids.size() > 12) return nullptr;
                k->parent = n.get(); n->kids.push_back (std::move (k));
                const auto c = p.getAndAdvance();
                if (c == ')') return n;
                if (c != ',') return nullptr;
            }
        }
        juce::String id;
        while (p.isLetter()) id << juce::String::charToString (p.getAndAdvance());
        for (int z = 0; z < numZones; ++z) if (id == zoneIds[z]) { n->zone = z; return n; }
        return nullptr;
    }
    static bool count (const Node& n, int* seen)
    {
        if (n.zone >= 0) { ++seen[n.zone]; return true; }
        for (auto& k : n.kids) if (! count (*k, seen)) return false;
        return ! n.kids.empty();
    }
    static void write (const Node& n, juce::String& s)
    {
        s << juce::roundToInt (n.w) << ":";
        if (n.zone >= 0) { s << zoneIds[n.zone]; return; }
        s << (n.row ? "R(" : "C(");
        for (size_t i = 0; i < n.kids.size(); ++i) { if (i > 0) s << ","; write (*n.kids[i], s); }
        s << ")";
    }
    static Node* find (Node& n, int z)
    {
        if (n.zone == z) return &n;
        for (auto& k : n.kids) if (auto* f = find (*k, z)) return f;
        return nullptr;
    }
    static bool shown (const Node& n, const bool (&hidden)[numZones])
    {
        if (n.zone >= 0) return ! hidden[n.zone];
        for (auto& k : n.kids) if (shown (*k, hidden)) return true;
        return false;
    }
    static void place (const Node& n, juce::Rectangle<int> area, const bool (&hidden)[numZones], juce::Rectangle<int> (&out)[numZones], std::vector<Border>& borders)
    {
        if (n.zone >= 0) { out[n.zone] = area; return; }
        std::vector<Node*> v;
        for (auto& k : n.kids) if (shown (*k, hidden)) v.push_back (k.get());
        const int total = (n.row ? area.getWidth() : area.getHeight()) - gap * ((int) v.size() - 1);
        auto isFixed = [&] (Node* k) { return ! n.row && k->zone >= 0 && zoneIsBar (k->zone); };
        float fixedPx = 0.f, flex = 0.f;
        for (auto* k : v) (isFixed (k) ? fixedPx : flex) += k->w;
        // the bars never take more than half when something else needs room
        const float fs = flex <= 0.f ? (float) total / juce::jmax (1.f, fixedPx) : juce::jmin (1.f, total * 0.5f / juce::jmax (1.f, fixedPx));
        const float left = (float) total - fixedPx * fs;
        float pos = 0.f;
        Node* prev = nullptr;
        for (size_t i = 0; i < v.size(); ++i)
        {
            const float px = isFixed (v[i]) ? v[i]->w * fs : left * v[i]->w / juce::jmax (1.f, flex);
            const int p0 = juce::roundToInt (pos) + (int) i * gap, p1 = i + 1 == v.size() ? total + (int) i * gap : juce::roundToInt (pos + px) + (int) i * gap;
            auto r = n.row ? area.withX (area.getX() + p0).withWidth (p1 - p0) : area.withY (area.getY() + p0).withHeight (p1 - p0);
            if (prev != nullptr)
                borders.push_back ({ n.row ? r.withX (r.getX() - gap).withWidth (gap) : r.withY (r.getY() - gap).withHeight (gap), prev, v[i], n.row });
            place (*v[i], r, hidden, out, borders);
            pos += px; prev = v[i];
        }
    }
};

struct UiPrefs
{
    juce::Colour rowCol[bd::numRows];
    int order[bd::numRows];
    juce::Colour deckC[4] { juce::Colour (0xffff3b30), juce::Colour (0xff3d8bff), juce::Colour (0xff3fd16b), juce::Colour (0xffffcc29) };
    int zoomBars = 16;
    bool locked = false, bigRows = false;
    juce::String layout { LayoutTree::defaultText() };
    std::map<int, juce::Rectangle<int>> windows;   // containers in their own windows (screen px)
    int gen = 0;                                    // goes up with each change of colours or order

    static const juce::Colour* defaultColours()
    {
        // row colours run with frequency, SUB BASS .. CYMBAL: red -> bright yellow, one clear step per rank;
        // MELODY / UNIQUE: blues; VOX / ADLIB: greens; FILL / BREAK: greys
        static const juce::Colour c[bd::numRows] {
            juce::Colour (0xffe8202e), juce::Colour (0xffff3a2a), juce::Colour (0xffff5a26), juce::Colour (0xffff7a22), juce::Colour (0xffff9420),
            juce::Colour (0xffffad1e), juce::Colour (0xffffc41e), juce::Colour (0xffffda24), juce::Colour (0xfffff03a), juce::Colour (0xff3f8cff),
            juce::Colour (0xff6fc4ff), juce::Colour (0xff2fd463), juce::Colour (0xff9ae85a), juce::Colour (0xffb4b8bf), juce::Colour (0xff7d838c) };
        return c;
    }
    UiPrefs() { resetColours(); resetOrder(); }
    void resetColours() { for (int r = 0; r < bd::numRows; ++r) rowCol[r] = defaultColours()[r]; ++gen; }
    void resetOrder()   { for (int r = 0; r < bd::numRows; ++r) order[r] = r; ++gen; }
    int posOf (int rank) const { for (int p = 0; p < bd::numRows; ++p) if (order[p] == rank) return p; return 0; }
    void moveRank (int rank, int toPos)
    {
        const int from = posOf (rank);
        toPos = juce::jlimit (0, bd::numRows - 1, toPos);
        if (from < toPos) std::rotate (order + from, order + from + 1, order + toPos + 1);
        else              std::rotate (order + toPos, order + from, order + from + 1);
        ++gen;
    }
    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto x = std::make_unique<juce::XmlElement> ("SiiiiqProfile");
        x->setAttribute ("version", 1);
        x->setAttribute ("layout", layout); x->setAttribute ("locked", locked); x->setAttribute ("bars", zoomBars); x->setAttribute ("bigRanks", bigRows);
        for (int d = 0; d < 4; ++d) x->setAttribute ("deck" + juce::String (d + 1), deckC[d].toString());
        // ranks by name, so a profile stays right if the list of ranks ever changes
        for (int p = 0; p < bd::numRows; ++p) { auto* e = x->createNewChildElement ("Rank"); e->setAttribute ("name", bd::rowNames[order[p]]); e->setAttribute ("colour", rowCol[order[p]].toString()); }
        for (auto& w : windows) { auto* e = x->createNewChildElement ("Window"); e->setAttribute ("id", zoneIds[w.first]); e->setAttribute ("bounds", w.second.toString()); }
        return x;
    }
    bool fromXml (const juce::XmlElement& x)
    {
        if (! x.hasTagName ("SiiiiqProfile")) return false;
        UiPrefs n; n.gen = gen + 1;
        LayoutTree t;
        if (t.set (x.getStringAttribute ("layout"))) n.layout = t.text();   // a broken layout = the default one
        n.locked = x.getBoolAttribute ("locked"); n.bigRows = x.getBoolAttribute ("bigRanks");
        for (int d = 0; d < 4; ++d) if (const auto a = "deck" + juce::String (d + 1); x.hasAttribute (a)) n.deckC[d] = juce::Colour::fromString (x.getStringAttribute (a)).withAlpha (1.f);
        const int b = x.getIntAttribute ("bars", 16);
        n.zoomBars = b == 1 || b == 2 || b == 4 || b == 8 ? b : 16;
        std::vector<int> ord;
        for (auto* e : x.getChildWithTagNameIterator ("Rank"))
            for (int r = 0; r < bd::numRows; ++r)
                if (e->getStringAttribute ("name") == bd::rowNames[r] && std::find (ord.begin(), ord.end(), r) == ord.end())
                { ord.push_back (r); if (e->hasAttribute ("colour")) n.rowCol[r] = juce::Colour::fromString (e->getStringAttribute ("colour")).withAlpha (1.f); }
        for (int r = 0; r < bd::numRows; ++r) if (std::find (ord.begin(), ord.end(), r) == ord.end()) ord.push_back (r);
        std::copy (ord.begin(), ord.end(), n.order);
        for (auto* e : x.getChildWithTagNameIterator ("Window"))
            for (int z = 0; z < numZones; ++z)
                if (e->getStringAttribute ("id") == zoneIds[z]) n.windows[z] = juce::Rectangle<int>::fromString (e->getStringAttribute ("bounds"));
        *this = n;
        return true;
    }
    static juce::File& folder() { static juce::File f; return f; }   // set by the editor
    bool save (const juce::File& f) const { return folder() != juce::File() && f.getParentDirectory().createDirectory().wasOk() && toXml()->writeTo (f); }
    bool load (const juce::File& f) { auto x = juce::parseXML (f); return x != nullptr && fromXml (*x); }
    void keep() const { save (folder().getChildFile ("Current.xml")); }
};
inline UiPrefs& prefs() { static UiPrefs p; return p; }
} // namespace ui

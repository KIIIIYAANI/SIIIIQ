#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

#ifndef SIIIIQ_VERSION
 #define SIIIIQ_VERSION "0.0.0"
#endif

// UPDATES: the app asks GitHub for the newest release of KIIIIYAANI/SIIIIQ. When that release has a higher
// version than this app, it shows a prompt (get it / later / skip this version). Nothing about you is sent:
// only a plain read of the public release list (or, for the private repo, through your own `gh` login).
namespace upd
{
inline const char* repo() { return "KIIIIYAANI/SIIIIQ"; }
inline juce::String currentVersion() { return SIIIIQ_VERSION; }

// "v1.2.10" -> {1,2,10}; letters after the numbers are ignored ("0.3.0-beta" -> 0.3.0)
inline juce::Array<int> parts (juce::String v)
{
    v = v.trim().trimCharactersAtStart ("vV");
    juce::Array<int> p;
    for (auto& s : juce::StringArray::fromTokens (v, ".", "")) p.add (s.getIntValue());
    while (p.size() < 3) p.add (0);
    return p;
}

// < 0: a is older, 0: same, > 0: a is newer
inline int compare (const juce::String& a, const juce::String& b)
{
    auto x = parts (a), y = parts (b);
    for (int i = 0; i < juce::jmax (x.size(), y.size()); ++i)
    {
        const int u = i < x.size() ? x[i] : 0, w = i < y.size() ? y[i] : 0;
        if (u != w) return u < w ? -1 : 1;
    }
    return 0;
}

struct Release { juce::String tag, url, notes, zipUrl; bool ok = false; juce::String error; };

// the JSON of GitHub's "releases/latest"
inline Release parse (const juce::String& json)
{
    Release r;
    auto v = juce::JSON::parse (json);
    if (! v.isObject()) { r.error = "no answer from GitHub"; return r; }
    r.tag = v["tag_name"].toString();
    r.url = v["html_url"].toString();
    r.notes = v["body"].toString();
    if (auto* a = v["assets"].getArray())
        for (auto& asset : *a)
            if (asset["name"].toString().endsWithIgnoreCase (".zip")) { r.zipUrl = asset["browser_download_url"].toString(); break; }
    r.ok = r.tag.isNotEmpty() && r.url.startsWith ("https://github.com/");
    if (! r.ok) r.error = v["message"].toString().isNotEmpty() ? v["message"].toString() : juce::String ("no release found");
    return r;
}

// slow (network): call off the message thread
inline Release fetchLatest()
{
    const juce::String path = "repos/" + juce::String (repo()) + "/releases/latest";
    // 1) your own GitHub login through the gh tool, if you have it: this also reads the private repo
    for (auto gh : { "/opt/homebrew/bin/gh", "/usr/local/bin/gh" })
        if (juce::File (gh).existsAsFile())
        {
            juce::ChildProcess p;
            if (p.start (juce::StringArray { gh, "api", path }, juce::ChildProcess::wantStdOut))
            {
                auto out = p.readAllProcessOutput();
                p.waitForProcessToFinish (8000);
                auto r = parse (out);
                if (r.ok) return r;
            }
            break;
        }
    // 2) a plain read of the public API (works when the repo is public)
    int status = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withConnectionTimeoutMs (8000).withStatusCode (&status)
                    .withExtraHeaders ("Accept: application/vnd.github+json\r\nUser-Agent: SIIIIQ-update-check");
    if (auto in = juce::URL ("https://api.github.com/" + path).createInputStream (opts))
    {
        auto r = parse (in->readEntireStreamAsString());
        if (status == 404 && ! r.ok) r.error = "no public release (the repo may be private)";
        return r;
    }
    Release r; r.error = "no connection to GitHub"; return r;
}
} // namespace upd

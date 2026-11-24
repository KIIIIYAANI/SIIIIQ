#pragma once
#include <juce_graphics/juce_graphics.h>

struct TrackInfo
{
    juce::String title, artist, album;
    juce::Image artwork;
};

// Reads title / artist / album / embedded cover art (MP3 ID3, M4A, FLAC, AIFF...) using AVFoundation.
// Falls back to the file name and to cover.jpg / folder.jpg next to the file.
TrackInfo readTrackInfo (const juce::File& file);

// Encodes a WAV to MP3 (lame) or AAC (afconvert) at the given bitrate. Blocking: call from a background thread.
bool encodeCompressed (const juce::File& wav, const juce::File& dest, int kbps, const TrackInfo& tags, bool aac);

#include "Metadata.h"
#import <AVFoundation/AVFoundation.h>

static NSString* toNS (const juce::String& s) { return [NSString stringWithUTF8String: s.toRawUTF8()]; }
static juce::String fromNS (NSString* s) { return s != nil ? juce::String::fromUTF8 ([s UTF8String]) : juce::String(); }

TrackInfo readTrackInfo (const juce::File& file)
{
    TrackInfo info;
    @autoreleasepool
    {
        NSURL* url = [NSURL fileURLWithPath: toNS (file.getFullPathName())];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL: url options: nil];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSMutableArray* items = [NSMutableArray arrayWithArray: [asset commonMetadata]];
        for (NSString* fmt in [asset availableMetadataFormats])
            [items addObjectsFromArray: [asset metadataForFormat: fmt]];

        for (AVMetadataItem* item in items)
        {
            NSString* key = [item commonKey];
            if (key == nil) continue;
            if ([key isEqualToString: AVMetadataCommonKeyTitle] && info.title.isEmpty())        info.title = fromNS ([item stringValue]);
            else if ([key isEqualToString: AVMetadataCommonKeyArtist] && info.artist.isEmpty()) info.artist = fromNS ([item stringValue]);
            else if ([key isEqualToString: AVMetadataCommonKeyAlbumName] && info.album.isEmpty()) info.album = fromNS ([item stringValue]);
            else if ([key isEqualToString: AVMetadataCommonKeyArtwork] && ! info.artwork.isValid())
            {
                NSData* data = [item dataValue];
                if (data != nil && [data length] > 0)
                    info.artwork = juce::ImageFileFormat::loadFrom ([data bytes], (size_t) [data length]);
            }
        }
#pragma clang diagnostic pop
    }

    if (info.title.trim().isEmpty())
    {
        // untagged file: "Artist - Title.ext" is the usual naming, so take the artist from there
        const auto name = file.getFileNameWithoutExtension();
        for (auto sep : { " - ", " – ", " — " })
            if (info.artist.isEmpty() && name.contains (sep))
            {
                info.artist = name.upToFirstOccurrenceOf (sep, false, false).trim();
                info.title  = name.fromFirstOccurrenceOf (sep, false, false).trim();
            }
        if (info.title.trim().isEmpty()) info.title = name;
    }

    if (! info.artwork.isValid())
    {
        for (auto name : { "cover.jpg", "cover.png", "folder.jpg", "folder.png", "front.jpg", "AlbumArt.jpg" })
        {
            auto f = file.getSiblingFile (name);
            if (f.existsAsFile()) { info.artwork = juce::ImageFileFormat::loadFrom (f); if (info.artwork.isValid()) break; }
        }
    }
    return info;
}

bool encodeCompressed (const juce::File& wav, const juce::File& dest, int kbps, const TrackInfo& tags, bool aac)
{
    juce::StringArray args;
    if (aac)
    {
        args = { "/usr/bin/afconvert", "-f", "m4af", "-d", "aac", "-b", juce::String (kbps * 1000), "-q", "127",
                 wav.getFullPathName(), dest.getFullPathName() };
    }
    else
    {
        juce::String lame;
        for (auto p : { "/opt/homebrew/bin/lame", "/usr/local/bin/lame", "/usr/bin/lame" })
            if (juce::File (p).existsAsFile()) { lame = p; break; }
        if (lame.isEmpty()) return false;
        args = { lame, "-b", juce::String (kbps), "--cbr", "-q", "0", "--tt", tags.title, "--ta", tags.artist,
                 wav.getFullPathName(), dest.getFullPathName() };
    }
    juce::ChildProcess proc;
    if (! proc.start (args, 0)) return false;
    proc.waitForProcessToFinish (120000);
    return proc.getExitCode() == 0 && dest.existsAsFile();
}

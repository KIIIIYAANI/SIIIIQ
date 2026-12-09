#include "StemSeparator.h"
#include <juce_dsp/juce_dsp.h>

StemSeparator::StemSeparator (DoneFn fn) : juce::Thread ("SIIIIQ stems"), onDone (std::move (fn))
{
    formats.registerBasicFormats();
    for (int i = 0; i < Params::numDecks; ++i) { state[i].store (idle); progress[i].store (0.f); }
}

StemSeparator::~StemSeparator()
{
    alive->store (false);
    signalThreadShouldExit();
    notify();
    stopThread (8000);
}

juce::File StemSeparator::engineFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support/SIIIIQ");
}

juce::File StemSeparator::pythonExe() { return engineFolder().getChildFile ("venv/bin/python"); }

juce::File StemSeparator::cacheDirFor (const juce::File& f)
{
    const auto key = f.getFullPathName() + "|" + juce::String (f.getSize()) + "|" + juce::String (f.getLastModificationTime().toMilliseconds());
    const auto hash = juce::String::toHexString (key.hashCode64()).substring (0, 10);
    auto name = juce::File::createLegalFileName (f.getFileNameWithoutExtension()).substring (0, 60);
    return stemsRoot().getChildFile (name + "_" + hash);
}

juce::File StemSeparator::stemsRoot()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("SIIIIQ/Stems");
}

static juce::File retentionFile() { return StemSeparator::engineFolder().getChildFile ("stem_retention_hours.txt"); }
static const char* stampName = ".meltdeck_created";

bool StemSeparator::getAutoStems()
{
    const auto f = engineFolder().getChildFile ("auto_stems.txt");
    return ! f.existsAsFile() || f.loadFileAsString().trim() != "0";
}

void StemSeparator::setAutoStems (bool on)
{
    engineFolder().createDirectory();
    engineFolder().getChildFile ("auto_stems.txt").replaceWithText (on ? "1" : "0");
}

int StemSeparator::getRetentionHours()
{
    const auto f = retentionFile();
    if (! f.existsAsFile()) return 24;   // default: keep stems for a day
    const int h = f.loadFileAsString().trim().getIntValue();
    for (int c : retentionChoices) if (c == h) return h;
    return 24;
}

void StemSeparator::setRetentionHours (int hours)
{
    engineFolder().createDirectory();
    retentionFile().replaceWithText (juce::String (hours));
}

juce::Time StemSeparator::createdTime (const juce::File& dir)
{
    const auto stamp = dir.getChildFile (stampName);
    if (stamp.existsAsFile())
    {
        const auto ms = stamp.loadFileAsString().trim().getLargeIntValue();
        if (ms > 0) return juce::Time (ms);
    }
    return dir.getCreationTime();
}

int StemSeparator::cleanupExpired (const juce::File& keep)
{
    const int hours = getRetentionHours();
    if (hours <= 0) return 0;
    const auto cutoff = juce::Time::getCurrentTime() - juce::RelativeTime::hours (hours);
    int n = 0;
    for (const auto& dir : stemsRoot().findChildFiles (juce::File::findDirectories, false))
        if (dir != keep && createdTime (dir) < cutoff && dir.deleteRecursively()) ++n;
    return n;
}

int StemSeparator::deleteAllStems (const juce::File& keep)
{
    int n = 0;
    for (const auto& dir : stemsRoot().findChildFiles (juce::File::findDirectories, false))
        if (dir != keep && dir.deleteRecursively()) ++n;
    return n;
}

static const char* splitNames[] { "1_Vocals.wav", "2_Drums.wav", "3_Bass_below_230Hz.wav", "4_Music_230Hz-20kHz.wav" };

static const char* kitBassName = "5_Bass_full_range.wav";   // for the KIT (and to drag out)

static bool hasSplit (const juce::File& dir)
{
    for (auto n : splitNames) if (! dir.getChildFile (n).existsAsFile()) return false;
    return ! dir.getChildFile (".meltdeck_partial").existsAsFile();
}

bool StemSeparator::isCached (const juce::File& f)
{
    if (hasSplit (cacheDirFor (f))) return true;
    auto d = cacheDirFor (f).getChildFile ("htdemucs");
    for (auto n : { "vocals.wav", "drums.wav", "bass.wav", "other.wav" })
        if (! d.getChildFile (n).existsAsFile()) return false;
    return true;
}

juce::String StemSeparator::getMessage (int deck) const
{
    const juce::ScopedLock sl (lock);
    return messages[deck];
}

void StemSeparator::request (int deck, std::shared_ptr<SampleData> sample)
{
    if (sample == nullptr || sample->hasStems) return;
    {
        const juce::ScopedLock sl (lock);
        for (auto& j : jobs) if (j.deck == deck) { j.sample = sample; return; }
        jobs.push_back ({ deck, std::move (sample) });
        messages[deck] = "Queued";
    }
    state[deck] = queued;
    progress[deck] = 0.f;
    if (! isThreadRunning()) startThread (juce::Thread::Priority::low);
    notify();
}

void StemSeparator::run()
{
    while (! threadShouldExit())
    {
        Job job { -1, nullptr };
        {
            const juce::ScopedLock sl (lock);
            if (! jobs.empty()) { job = jobs.front(); jobs.pop_front(); }
        }
        if (job.sample == nullptr) { wait (500); continue; }

        const int d = job.deck;
        auto setMsg = [&] (const juce::String& m) { const juce::ScopedLock sl (lock); messages[d] = m; };
        juce::String err;
        const auto& src = *job.sample;
        const auto outDir = cacheDirFor (src.file);
        const auto demucsDir = outDir.getChildFile ("htdemucs");
        { const juce::ScopedLock sl (lock); currentDir = outDir; }
        struct ClearDir { StemSeparator& s; ~ClearDir() { const juce::ScopedLock sl (s.lock); s.currentDir = juce::File(); } } clearDir { *this };

        state[d] = running;
        std::shared_ptr<SampleData> result;
        // a split from before the kit had its own full-range bass is made again (once), if the splitter is here
        if (hasSplit (outDir) && (outDir.getChildFile (kitBassName).existsAsFile() || ! StemEngine::available()))
        {
            setMsg ("Loading stems...");
            result = loadSplit (src, outDir, err);
        }
        else if ((! isCached (src.file) || hasSplit (outDir)) && StemEngine::available())
        {
            // ---- Native, progressive ----
            outDir.createDirectory();
            outDir.getChildFile (stampName).replaceWithText (juce::String (juce::Time::currentTimeMillis()));
            auto s = copyOf (src);
            s->prepareProgressiveStems();
            s->computePeaks();
            post (d, job.sample, s);   // the deck gets its stem mixer now; unfinished parts play the full mix
            setMsg ("Separating...");
            const bool ok = engine.separate (*s,
                [this, d] { return playheadOf ? playheadOf (d) : 0.0; },
                [this] { return threadShouldExit(); },
                [this, d, &setMsg] (float p) { progress[d] = p; setMsg ("Separating " + juce::String (juce::roundToInt (p * 100.f)) + "%"); },
                err);
            if (! ok) { setMsg ("Failed: " + err); state[d] = failed; continue; }
            state[d] = building;
            setMsg ("Saving stems...");
            writeSplit (*s, outDir);
            progress[d] = 1.f;
            state[d] = done;
            setMsg ("Stems ready");
            continue;
        }
        else
        {
            if (! isCached (src.file))
            {
                if (! engineInstalled())
                {
                    setMsg ("Stem model missing: run Tools/export_coreml.py");
                    state[d] = failed;
                    continue;
                }
                setMsg ("Separating (Python)...");
                outDir.createDirectory();
                outDir.getChildFile (stampName).replaceWithText (juce::String (juce::Time::currentTimeMillis()));
                if (! runDemucs (d, src, outDir, err))
                {
                    setMsg ("Failed: " + err);
                    state[d] = failed;
                    continue;
                }
            }
            if (threadShouldExit()) break;
            state[d] = building;
            setMsg ("Building stems...");
            result = build (src, demucsDir, outDir, err);
        }
        if (result == nullptr) { setMsg ("Failed: " + err); state[d] = failed; continue; }

        progress[d] = 1.f;
        state[d] = done;
        setMsg ("Stems ready");
        post (d, job.sample, result);
    }
}

void StemSeparator::post (int d, std::shared_ptr<SampleData> original, std::shared_ptr<SampleData> result)
{
    auto aliveFlag = alive;
    auto* orig = original.get();
    juce::MessageManager::callAsync ([this, aliveFlag, d, orig, original, result]
    {
        if (aliveFlag->load()) onDone (d, orig, result);
    });
}

std::shared_ptr<SampleData> StemSeparator::copyOf (const SampleData& src) const
{
    auto s = std::make_shared<SampleData>();
    s->buffer.makeCopyOf (src.buffer);
    s->sampleRate = src.sampleRate;
    s->name = src.name;
    s->file = src.file;
    s->info = src.info;
    return s;
}

bool StemSeparator::loadStereo (const juce::File& f, const SampleData& src, juce::AudioBuffer<float>& dest, juce::String& err)
{
    const int len = src.length();
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
    if (r == nullptr) { err = "missing " + f.getFileName(); return false; }
    juce::AudioBuffer<float> raw (2, (int) r->lengthInSamples);
    r->read (&raw, 0, (int) r->lengthInSamples, 0, true, true);
    if (r->numChannels == 1) raw.copyFrom (1, 0, raw, 0, 0, raw.getNumSamples());
    dest.setSize (2, len);
    dest.clear();
    if (std::abs (r->sampleRate - src.sampleRate) < 1.0)
    {
        for (int c = 0; c < 2; ++c) dest.copyFrom (c, 0, raw, c, 0, juce::jmin (len, raw.getNumSamples()));
    }
    else
    {
        const double ratio = r->sampleRate / src.sampleRate;
        for (int c = 0; c < 2; ++c)
        {
            juce::LagrangeInterpolator li;
            const int outN = juce::jmin (len, (int) (raw.getNumSamples() / ratio) - 4);
            if (outN > 0) li.process (ratio, raw.getReadPointer (c), dest.getWritePointer (c), outN);
        }
    }
    return true;
}

std::shared_ptr<SampleData> StemSeparator::loadSplit (const SampleData& src, const juce::File& outDir, juce::String& err)
{
    auto s = copyOf (src);
    for (int i = 0; i < Params::numStems; ++i)
        if (! loadStereo (outDir.getChildFile (splitNames[i]), src, s->stems[(size_t) i], err)) return nullptr;
    if (juce::String e2; outDir.getChildFile (kitBassName).existsAsFile() && loadStereo (outDir.getChildFile (kitBassName), src, s->kitBass, e2))
        restoreKitOther (*s);
    s->hasStems = true;
    s->computePeaks();
    return s;
}

// The rest without the bass = Bass + Music stems minus the full-range bass. The two stems add up to the original turned
// by the crossover's phase, so the bass goes through the same crossover before it is taken away.
void StemSeparator::restoreKitOther (SampleData& s)
{
    const int len = s.length();
    s.kitOther.setSize (2, len);
    juce::dsp::LinkwitzRileyFilter<float> xo;
    xo.prepare ({ s.sampleRate, 512, 2 });
    xo.setCutoffFrequency (Params::stemCrossoverHz);
    for (int c = 0; c < 2; ++c)
    {
        const float* b = s.kitBass.getReadPointer (c);
        const float* lo = s.stems[2].getReadPointer (c);
        const float* hi = s.stems[3].getReadPointer (c);
        float* o = s.kitOther.getWritePointer (c);
        for (int i = 0; i < len; ++i) { float bl, bh; xo.processSample (c, b[i], bl, bh); o[i] = lo[i] + hi[i] - (bl + bh); }
    }
}

void StemSeparator::writeSplit (const SampleData& s, const juce::File& outDir)
{
    // Meltdeck's split as files you can drag into Ableton (and the cache for next time)
    juce::WavAudioFormat wav;
    for (int i = 0; i < Params::numStems + 1; ++i)
    {
        const auto& b = i < Params::numStems ? s.stems[(size_t) i] : s.kitBass;
        if (b.getNumSamples() == 0) continue;
        auto f = outDir.getChildFile (i < Params::numStems ? splitNames[i] : kitBassName);
        f.deleteFile();
        std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
        if (os == nullptr) continue;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), s.sampleRate, 2, 24, {}, 0));
        if (w == nullptr) continue;
        os.release();
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
}

bool StemSeparator::runDemucs (int deck, const SampleData& src, const juce::File& outDir, juce::String& err)
{
    outDir.createDirectory();
    // Always hand Demucs a plain WAV of the decoded audio: avoids codec/ffmpeg issues with mp3/m4a
    auto input = outDir.getChildFile ("input.wav");
    {
        input.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> os (input.createOutputStream());
        if (os == nullptr) { err = "can't write " + input.getFullPathName(); return false; }
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), src.sampleRate, 2, 24, {}, 0));
        if (w == nullptr) { err = "wav writer"; return false; }
        os.release();
        w->writeFromAudioSampleBuffer (src.buffer, 0, src.length());
    }

    // Launcher script: written fresh before every run (never trust a file left in the folder), sets the MPS
    // fallback env before torch loads
    auto launcher = engineFolder().getChildFile ("run_demucs.py");
    launcher.replaceWithText ("import os, sys\nos.environ.setdefault('PYTORCH_ENABLE_MPS_FALLBACK', '1')\n"
                                  "from demucs.separate import main\nif __name__ == '__main__':\n    main(sys.argv[1:])\n");

    // htdemucs hits an unsupported op on Apple-GPU (MPS) with torch 2.5, so CPU it is (~0.8x real time on M1)
    for (auto device : { "cpu" })
    {
        juce::StringArray args { pythonExe().getFullPathName(), launcher.getFullPathName(), "-n", "htdemucs", "-d", device,
                                 "--float32", "-o", outDir.getFullPathName(), "--filename", "{stem}.{ext}",
                                 input.getFullPathName() };
        juce::ChildProcess proc;
        if (! proc.start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr)) { err = "can't start python"; return false; }

        juce::String tail;
        char buf[512];
        for (;;)
        {
            if (threadShouldExit()) { proc.kill(); err = "cancelled"; return false; }
            const int n = proc.readProcessOutput (buf, sizeof (buf) - 1);
            if (n <= 0) { if (! proc.isRunning()) break; juce::Thread::sleep (50); continue; }
            buf[n] = 0;
            tail = (tail + juce::String::fromUTF8 (buf, n)).getLastCharacters (2000);
            // tqdm progress looks like " 37%|####      | ..."
            const int pct = tail.lastIndexOf ("%|");
            if (pct > 0)
            {
                int s = pct;
                while (s > 0 && juce::CharacterFunctions::isDigit (tail[s - 1])) --s;
                const float v = tail.substring (s, pct).getFloatValue();
                progress[deck] = juce::jlimit (0.f, 0.99f, v / 100.f);
            }
        }
        if (outDir.getChildFile ("htdemucs/vocals.wav").existsAsFile()) break;
        err = tail.fromLastOccurrenceOf ("Error", true, false).substring (0, 160);
        if (err.isEmpty()) err = "demucs exited with code " + juce::String ((int) proc.getExitCode());
        if (juce::String (device) == "cpu") { input.deleteFile(); return false; }
    }
    input.deleteFile();
    return outDir.getChildFile ("htdemucs/vocals.wav").existsAsFile();
}

std::shared_ptr<SampleData> StemSeparator::build (const SampleData& src, const juce::File& dir, const juce::File& outDir, juce::String& err)
{
    const int len = src.length();
    auto load = [&] (const char* name, juce::AudioBuffer<float>& dest) -> bool
    {
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (dir.getChildFile (name)));
        if (r == nullptr) { err = juce::String ("missing ") + name; return false; }
        juce::AudioBuffer<float> raw (2, (int) r->lengthInSamples);
        r->read (&raw, 0, (int) r->lengthInSamples, 0, true, true);
        if (r->numChannels == 1) raw.copyFrom (1, 0, raw, 0, 0, raw.getNumSamples());
        dest.setSize (2, len);
        dest.clear();
        if (std::abs (r->sampleRate - src.sampleRate) < 1.0)
        {
            for (int c = 0; c < 2; ++c) dest.copyFrom (c, 0, raw, c, 0, juce::jmin (len, raw.getNumSamples()));
        }
        else
        {
            const double ratio = r->sampleRate / src.sampleRate;
            for (int c = 0; c < 2; ++c)
            {
                juce::LagrangeInterpolator li;
                const int outN = juce::jmin (len, (int) (raw.getNumSamples() / ratio) - 4);
                if (outN > 0) li.process (ratio, raw.getReadPointer (c), dest.getWritePointer (c), outN);
            }
        }
        return true;
    };

    auto s = std::make_shared<SampleData>();
    s->buffer.makeCopyOf (src.buffer);
    s->sampleRate = src.sampleRate;
    s->name = src.name;
    s->file = src.file;
    s->info = src.info;

    juce::AudioBuffer<float> bass, other;
    if (! load ("vocals.wav", s->stems[0]) || ! load ("drums.wav", s->stems[1])
        || ! load ("bass.wav", bass) || ! load ("other.wav", other))
        return nullptr;

    s->kitBass.makeCopyOf (bass); s->kitOther.makeCopyOf (other);
    // Everything that isn't vocals or drums, split with a Linkwitz-Riley crossover (bands sum back flat)
    other.addFrom (0, 0, bass, 0, 0, len);
    other.addFrom (1, 0, bass, 1, 0, len);
    s->stems[2].setSize (2, len);
    s->stems[3].setSize (2, len);
    juce::dsp::LinkwitzRileyFilter<float> xo;
    xo.prepare ({ src.sampleRate, 512, 2 });
    xo.setCutoffFrequency (Params::stemCrossoverHz);
    for (int c = 0; c < 2; ++c)
    {
        const float* in = other.getReadPointer (c);
        float* lo = s->stems[2].getWritePointer (c);
        float* hi = s->stems[3].getWritePointer (c);
        for (int i = 0; i < len; ++i) xo.processSample (c, in[i], lo[i], hi[i]);
    }
    s->hasStems = true;
    s->computePeaks();

    writeSplit (*s, outDir);
    return s;
}

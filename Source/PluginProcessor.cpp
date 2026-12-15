#include "PluginProcessor.h"
#include "PluginEditor.h"
#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

// Drains the recorder ring to a WAV file on disk; finalises the take when the audio thread says it's done.
class RecordWriterThread : public juce::Thread
{
public:
    explicit RecordWriterThread (MeltdeckProcessor& p) : juce::Thread ("SIIIIQ recorder"), proc (p) {}
    ~RecordWriterThread() override { stopThread (4000); }

    void run() override
    {
        juce::AudioBuffer<float> chunk (2, 8192);
        while (! threadShouldExit())
        {
            wait (15);
            const int st = proc.uiRecState.load();
            if ((st == 2 || st == 3 || st == 4) && writer == nullptr && ! finalising) open();
            drain (chunk);
            if (st == 4 && writer != nullptr && proc.recFifo.getNumReady() == 0)
            {
                writer.reset();  // flushes + closes the WAV
                finalising = true;
                auto f = file; auto n = written;
                auto alive = proc.aliveFlag;
                juce::MessageManager::callAsync ([&p = proc, f, n, alive] { if (alive->load()) p.finishRecording (f, n); });
            }
            if (st == 0) finalising = false;
            if (st == 4 && writer == nullptr && ! finalising) { finalising = true; proc.recFinalized = true; } // nothing captured
        }
        writer.reset();
    }

private:
    void open()
    {
        auto folder = proc.getRecordingsFolder();
        folder.createDirectory();
        file = folder.getNonexistentChildFile ("SIIIIQ_D" + juce::String (proc.recDeck.load() + 1) + "_"
                                                   + juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S"), ".wav");
        written = 0;
        std::unique_ptr<juce::FileOutputStream> os (file.createOutputStream());
        if (os == nullptr) return;
        juce::WavAudioFormat wav;
        writer.reset (wav.createWriterFor (os.get(), proc.recSampleRate.load(), 2, 24, {}, 0));
        if (writer != nullptr) os.release();
    }

    void drain (juce::AudioBuffer<float>& chunk)
    {
        for (;;)
        {
            const int ready = juce::jmin (proc.recFifo.getNumReady(), chunk.getNumSamples());
            if (ready <= 0) return;
            int s1, n1, s2, n2;
            proc.recFifo.prepareToRead (ready, s1, n1, s2, n2);
            for (int c = 0; c < 2; ++c)
            {
                if (n1 > 0) chunk.copyFrom (c, 0, proc.recRing, c, s1, n1);
                if (n2 > 0) chunk.copyFrom (c, n1, proc.recRing, c, s2, n2);
            }
            proc.recFifo.finishedRead (n1 + n2);
            if (writer != nullptr) { writer->writeFromAudioSampleBuffer (chunk, 0, n1 + n2); written += n1 + n2; }
        }
    }

    MeltdeckProcessor& proc;
    std::unique_ptr<juce::AudioFormatWriter> writer;
    juce::File file;
    juce::int64 written = 0;
    bool finalising = false;
};

// Takes: drains the 10-channel ring to one WAV per stream (Master.wav, Deck 1.wav ...) in a new folder
class TakeWriterThread : public juce::Thread
{
public:
    explicit TakeWriterThread (MeltdeckProcessor& p) : juce::Thread ("SIIIIQ takes"), proc (p) {}
    ~TakeWriterThread() override { stopThread (4000); }

    void run() override
    {
        juce::AudioBuffer<float> chunk (2 * MeltdeckProcessor::takeStreams, 8192);
        while (! threadShouldExit())
        {
            wait (15);
            const int st = proc.uiTakeState.load();
            if ((st == 2 || st == 3 || st == 4) && ! open && ! finalising) openAll();
            drain (chunk);
            if (st == 4 && open && proc.takeFifo.getNumReady() == 0)
            {
                for (auto& w : writers) w.reset();   // flush + close
                open = false;
                finalising = true;
                auto folderCopy = folder; auto filesCopy = files;
                auto alive = proc.aliveFlag;
                juce::MessageManager::callAsync ([&p = proc, folderCopy, filesCopy, alive] { if (alive->load()) p.finishTake (folderCopy, filesCopy); });
            }
            if (st == 0) finalising = false;
            if (st == 4 && ! open && ! finalising) { finalising = true; proc.takeFinalized = true; }
        }
        for (auto& w : writers) w.reset();
    }

private:
    void openAll()
    {
        folder = proc.getRecordingsFolder().getNonexistentChildFile ("Take_" + juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S"), {});
        folder.createDirectory();
        files.clear();
        const int mask = proc.takeMask.load();
        for (int k = 0; k < MeltdeckProcessor::takeStreams; ++k)
        {
            writers[(size_t) k].reset();
            if (((mask >> k) & 1) == 0) continue;
            auto f = folder.getChildFile (k == 0 ? juce::String ("Master.wav") : "Deck " + juce::String (k) + ".wav");
            std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
            if (os == nullptr) continue;
            juce::WavAudioFormat wav;
            writers[(size_t) k].reset (wav.createWriterFor (os.get(), proc.takeSampleRate.load(), 2, 24, {}, 0));
            if (writers[(size_t) k] != nullptr) { os.release(); files.add (f); }
        }
        open = true;
    }

    void drain (juce::AudioBuffer<float>& chunk)
    {
        for (;;)
        {
            const int ready = juce::jmin (proc.takeFifo.getNumReady(), chunk.getNumSamples());
            if (ready <= 0) return;
            int s1, n1, s2, n2;
            proc.takeFifo.prepareToRead (ready, s1, n1, s2, n2);
            for (int c = 0; c < chunk.getNumChannels(); ++c)
            {
                if (n1 > 0) chunk.copyFrom (c, 0, proc.takeRing, c, s1, n1);
                if (n2 > 0) chunk.copyFrom (c, n1, proc.takeRing, c, s2, n2);
            }
            proc.takeFifo.finishedRead (n1 + n2);
            for (int k = 0; k < MeltdeckProcessor::takeStreams; ++k)
                if (auto& w = writers[(size_t) k])
                {
                    const float* chans[2] { chunk.getReadPointer (2 * k), chunk.getReadPointer (2 * k + 1) };
                    w->writeFromFloatArrays (chans, 2, n1 + n2);
                }
        }
    }

    MeltdeckProcessor& proc;
    std::array<std::unique_ptr<juce::AudioFormatWriter>, MeltdeckProcessor::takeStreams> writers;
    juce::File folder;
    juce::Array<juce::File> files;
    bool open = false, finalising = false;
};

// Old names: the app was Meltdeck, then STEM SIIQ. Move its folders (recordings, stems, sessions, models) to the
// SIIIIQ names, once. A link stays at the old name (the stem engine's Python setup has the old path inside it)
static bool migrateOldFolders()
{
    if (juce::SystemStats::getEnvironmentVariable ("SIIQ_HOME", {}).isNotEmpty()) return false;   // (tests: never your folders)
    auto move = [] (const juce::File& from, const juce::File& to)
    {
        if (from.isDirectory() && ! from.isSymbolicLink() && ! to.exists() && from.moveFileTo (to))
            to.createSymbolicLink (from, false);
    };
    const auto music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    const auto app = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
    for (const char* old : { "STEM SIIQ", "Meltdeck" })
    {
        move (music.getChildFile (old), music.getChildFile ("SIIIIQ"));
        move (app.getChildFile (old), app.getChildFile ("SIIIIQ"));
    }
    // the standalone's saved setup (audio device, last session)
    for (const char* old : { "STEM SIIQ.settings", "Meltdeck.settings" })
        if (const auto oldSet = app.getChildFile (old), newSet = app.getChildFile ("SIIIIQ.settings"); oldSet.existsAsFile() && ! newSet.exists())
            oldSet.copyFileTo (newSet);
    return true;
}

MeltdeckProcessor::MeltdeckProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MELTDECK", Params::createLayout())
{
    static const bool migrated = migrateOldFolders();
    juce::ignoreUnused (migrated);
    formatManager.registerBasicFormats();
    for (int i = 0; i < Params::numDecks; ++i) decks.push_back (std::make_unique<Deck> (i, apvts));
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm)) paramList.push_back (r);
    for (auto& a : ccMap) a.store (-1);
    for (auto& a : noteMap) a.store (-1);

    pBpm = p ("bpm"); pHostSync = p ("hostSync"); pMGain = p ("mgain");
    pRecTarget = p ("recTarget"); pRecSource = p ("recSource"); pRecQuant = p ("recQuant"); pRec = p ("rec"); pInMon = p ("inMon"); pInGain = p ("inGain"); pRecFormat = p ("recFormat");
    pdOn = p ("pd_on"); pdSemi = p ("pd_semi"); pdJit = p ("pd_jit"); pdMix = p ("pd_mix");
    dsOn = p ("ds_on"); dsDrive = p ("ds_drive"); dsCrush = p ("ds_crush"); dsMix = p ("ds_mix");
    gtOn = p ("gt_on"); gtRate = p ("gt_rate"); gtPat = p ("gt_pat"); gtDepth = p ("gt_depth");
    mlOn = p ("ml_on"); mlAmt = p ("ml_amt"); mlWob = p ("ml_wob"); mlMix = p ("ml_mix");
    fzOn = p ("fz_on"); fzSize = p ("fz_size"); fzJit = p ("fz_jit"); fzMix = p ("fz_mix");
    ppOn = p ("pp_on"); ppTime = p ("pp_time"); ppFb = p ("pp_fb"); ppMix = p ("pp_mix");
    for (int f = 0; f < Params::numFx; ++f)
    {
        for (int t = 0; t < Params::numFxTargets; ++t) fxTarget[f][t] = apvts.getRawParameterValue (Params::targetID (f, t));
        fxSeqOn[f] = apvts.getRawParameterValue (Params::fxSeqID (f));
        if (f < Params::numDecks) { pMute[f] = apvts.getRawParameterValue (Params::d (f, "mute")); pSolo[f] = apvts.getRawParameterValue (Params::d (f, "solo")); }
        fxSeqMask[f].store (0x5555);   // a starting pattern (every other step) for when a unit's lane is switched on
    }
    pFxSeqRate = apvts.getRawParameterValue ("fxSeqRate");
    rack.bind (apvts);
    for (int i = 0; i < Params::numDecks; ++i)
    {
        auto dp = [&] (const char* n) { return apvts.getRawParameterValue (Params::d (i, n)); };
        pKit[i] = dp ("kit"); pKitLen[i] = dp ("kitLen"); pKitTrack[i] = dp ("kitTrack"); pRoute[i] = dp ("route");
        pGainD[i] = dp ("gain"); pSyncD[i] = dp ("sync"); pTrimD[i] = dp ("trim"); pPanD[i] = dp ("pan");
        pLoopVol[i] = dp ("loopVol"); pLoopAud[i] = dp ("loopAud"); pKitVol[i] = dp ("kitVol"); pLoopFx[i] = dp ("loopFx"); pKitFx[i] = dp ("kitFx");
        pLoopFxM[i] = dp ("loopFxM"); pLoopFxS[i] = dp ("loopFxS"); pKitFxM[i] = dp ("kitFxM"); pKitFxS[i] = dp ("kitFxS");
        pEq[i][0] = dp ("eqOn"); pEq[i][1] = dp ("eqOut");
        for (int b = 0; b < Params::numEqBands; ++b)
        {
            const juce::String bp = "eq" + juce::String (b + 1);
            pEq[i][2 + b * 4] = dp ((bp + "On").toRawUTF8()); pEq[i][3 + b * 4] = dp ((bp + "Hz").toRawUTF8());
            pEq[i][4 + b * 4] = dp ((bp + "Db").toRawUTF8()); pEq[i][5 + b * 4] = dp ((bp + "Q").toRawUTF8());
        }
    }
    mbOn = p ("mb_on"); mbAmt = p ("mb_amt"); mbLow = p ("mb_low"); mbMid = p ("mb_mid"); mbHigh = p ("mb_high");
    mbClip = p ("mb_clip"); mbX1 = p ("mb_x1"); mbX2 = p ("mb_x2");
    rvOn = p ("rv_on"); rvSize = p ("rv_size"); rvDamp = p ("rv_damp"); rvMix = p ("rv_mix");

    stemSeparator = std::make_unique<StemSeparator> ([this] (int deck, SampleData* original, std::shared_ptr<SampleData> withStems)
    {
        auto& d = *decks[(size_t) deck];
        if (d.getSampleForGui().get() == original) d.replaceSampleKeepState (withStems);
    });
    stemSeparator->playheadOf = [this] (int deck) { return decks[(size_t) deck]->uiPos.load(); };
    recWriter = std::make_unique<RecordWriterThread> (*this);
    recWriter->startThread();
    pTake = p ("take"); pTakeMaster = p ("takeMaster");
    for (int i = 0; i < Params::numDecks; ++i) pArm[i] = p (Params::d (i, "arm").toRawUTF8());
    takeWriter = std::make_unique<TakeWriterThread> (*this);
    takeWriter->startThread();
    startTimerHz (20);
    if (! apvts.state.getChildWithName ("MACROS").isValid()) for (int d = 0; d < Params::numDecks; ++d) macroDefaults (d);
    macroTimer = std::make_unique<MacroTimer> (*this);
    macroTimer->startTimerHz (60);
    restoreLastRecordings();
    if (wrapperType == wrapperType_Standalone)
    {
        // a marker that lives while the app runs: still there at the next start = the app did not close normally
        crashedLastRun = runningMarker().existsAsFile();
        runningMarker().getParentDirectory().createDirectory();
        runningMarker().replaceWithText (juce::Time::getCurrentTime().toISO8601 (true));
    }
}

MeltdeckProcessor::~MeltdeckProcessor()
{
    if (wrapperType == wrapperType_Standalone) runningMarker().deleteFile();   // a normal close
    stopTimer();
    aliveFlag->store (false);
    recWriter.reset();
    takeWriter.reset();
    stemSeparator.reset();
    externalIO.disable();
}

bool MeltdeckProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    auto in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void MeltdeckProcessor::prepareToPlay (double sampleRate, int block)
{
    sr = sampleRate;
    for (auto& d : decks) d->prepare (sampleRate, block);
    for (auto& k : kits) k.prepare (sampleRate, block);
    squash.prepare (sampleRate, block);
    rack.prepare (sampleRate, block);
    limLA = juce::jmax (1, (int) std::lround (0.0015 * sampleRate));
    limDL.assign ((size_t) limLA, 0.f); limDR.assign ((size_t) limLA, 0.f); limNeed.assign ((size_t) limLA + 1, 1.f);
    limW = 0; limG = 1.f;
    for (auto& b : deckBufs) b.setSize (2, block);
    for (auto& b : kitOnly) b.setSize (2, block);
    fxByp.setSize (2, block);
    for (auto& dq : loopEq) for (auto& b : dq) b.reset();
    for (auto& kq : loopEqKey) for (auto& v : kq) v = -999.f;
    for (auto& b : keyBufs) b.setSize (2, block);
    for (auto& b : rowKeyBuf) b.setSize (2, block);
    for (auto& ds : duckSt)
    {
        ds = {};
        ds.lpS.set (3, sampleRate, 200.0, 0.707, 0.0); ds.hpS.set (4, sampleRate, 2500.0, 0.707, 0.0);
        ds.lpK = ds.lpS; ds.hpK = ds.hpS;
    }
    for (auto& kt : kitTaps)
    {
        kt.tmp.setSize (2, block);
        for (auto* b : { &kt.ring, &kt.heard }) { b->setSize (2, (int) (8.0 * sampleRate) + 8); b->clear(); }
        kt.w = 0; kt.tap = kt.oldTap = 0.f; kt.src = kt.oldSrc = 0; kt.xf = 0;
    }
    fxDry.setSize (2, block);
    fxBus.setSize (2, block); dryBus.setSize (2, block);
    mHist.setSize (2, (int) (sampleRate * 48.0)); mHist.clear();
    mHistW.store (0); mHistFill.store (0); mHistSr = sampleRate;
    inBuf.setSize (2, block); extInBuf.setSize (2, block); sysInBuf.setSize (2, block);
    for (auto& fs : fxSets)
    {
        fs.pitchDist.prepare (sampleRate); fs.distort.prepare (sampleRate); fs.gate.prepare (sampleRate);
        fs.melt.prepare (sampleRate); fs.freeze.prepare (sampleRate); fs.pingPong.prepare (sampleRate); fs.reverb.prepare (sampleRate, block);
        for (auto& t : fs.tail) t = 0;
    }
    if (uiRecState.load() == 0)
    {
        const int ringLen = (int) (sampleRate * 20.0);
        recRing.setSize (2, ringLen);
        recFifo.setTotalSize (ringLen);
        recFifo.reset();
    }
    if (uiTakeState.load() == 0)
    {
        const int ringLen = (int) (sampleRate * 10.0);
        takeRing.setSize (2 * takeStreams, ringLen);
        takeFifo.setTotalSize (ringLen);
        takeFifo.reset();
    }

    if (extWanted && ! externalIO.isEnabled()) setExternalIOEnabled (true);
}

//==============================================================================
void MeltdeckProcessor::sendCommand (CmdType t, int deck, int idx, double value)
{
    int s1, n1, s2, n2;
    if (t == CmdType::KitPad && value == 0.0) value = juce::Time::getMillisecondCounterHiRes();   // when the pad was hit
    cmdFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0) cmdBuf[(size_t) s1] = { t, deck, idx, value };
    else if (n2 > 0) cmdBuf[(size_t) s2] = { t, deck, idx, value };
    cmdFifo.finishedWrite (n1 + n2);
}

void MeltdeckProcessor::handleCommands (const BeatContext& ctx)
{
    const int ready = cmdFifo.getNumReady();
    int s1, n1, s2, n2;
    cmdFifo.prepareToRead (ready, s1, n1, s2, n2);
    auto run = [&] (const Command& c)
    {
        auto& d = *decks[(size_t) juce::jlimit (0, Params::numDecks - 1, c.deck)];
        switch (c.type)
        {
            case CmdType::CueDown:    d.cueDown (c.idx, ctx); break;
            case CmdType::CueUp:      d.cueUp (c.idx); break;
            case CmdType::CueClear:   d.clearCue (c.idx); break;
            case CmdType::PlayToggle: d.togglePlay (ctx); break;
            case CmdType::MasterToggle:
            {
                // master transport: anything running -> every deck pauses back to its START; else every loaded deck
                // starts from its START together, on the next launch boundary (at once when the launch grid is Off)
                bool any = false;
                for (auto& dd : decks) any |= dd->uiPlaying.load() || dd->uiPending.load();
                if (any)
                    for (auto& dd : decks) { const bool keep = dd->pauseToStart; dd->pauseToStart = true; dd->pauseDeck(); dd->pauseToStart = keep; }
                else
                {
                    const double q = Params::launchBeatsFor ((int) apvts.getRawParameterValue ("launchQ")->load(), (int) apvts.getRawParameterValue ("timeSig")->load());
                    const double at = q > 0.0 ? std::ceil (ctx.beatPos / q - 1.0e-6) * q : ctx.beatPos;
                    for (auto& dd : decks) if (dd->getSampleForGui() != nullptr) dd->launchAt (at, ctx);
                }
                break;
            }
            case CmdType::DeckOnly:
            {
                // Cmd+Space: only this deck. Playing -> it pauses back to START. Else every other deck pauses and this one
                // starts from START on the next launch boundary
                if (d.uiPlaying.load() || d.uiPending.load()) { const bool keep = d.pauseToStart; d.pauseToStart = true; d.pauseDeck(); d.pauseToStart = keep; break; }
                for (auto& dd : decks)
                    if (dd.get() != &d) { const bool keep = dd->pauseToStart; dd->pauseToStart = true; dd->pauseDeck(); dd->pauseToStart = keep; }
                if (d.getSampleForGui() == nullptr) break;
                const double q = Params::launchBeatsFor ((int) apvts.getRawParameterValue ("launchQ")->load(), (int) apvts.getRawParameterValue ("timeSig")->load());
                d.launchAt (q > 0.0 ? std::ceil (ctx.beatPos / q - 1.0e-6) * q : ctx.beatPos, ctx);
                break;
            }
            case CmdType::Stop:       d.stop(); break;
            case CmdType::Slice:      d.triggerSlice (c.idx, ctx); break;
            case CmdType::Seek:       d.seek (c.value, ctx, c.idx == 1); break;   // idx 1 = exact (no jump-grid snap)
            case CmdType::SetGrid:    d.setGridAnchorHere(); break;
            case CmdType::MoveLoop:   d.moveLoop (c.value); break;
            case CmdType::KitHit:     kits[(size_t) c.deck].audition (c.idx / 256, c.idx % 256, (int) c.value); break;
            case CmdType::KitPad:
            {
                // offset in this block = how long after the last block started the hit came in: every hit is exactly
                // one block late, so a typed beat keeps its timing (no block-size jitter)
                int at = 0;
                if (c.value > 0.0 && prevBlockMs > 0.0 && curBlockMs - prevBlockMs < 250.0)
                    at = (int) ((c.value - prevBlockMs) * 0.001 * sr);
                kits[(size_t) c.deck].padDown (c.idx / 256, c.idx % 256, juce::jlimit (0, juce::jmax (0, curBlockN - 1), at));
                break;
            }
            case CmdType::KitPadUp:   kits[(size_t) c.deck].padUp (c.idx); break;
            case CmdType::Key:
                handleMidi (c.value > 0.5 ? juce::MidiMessage::noteOn (Params::keyMidiChannel, c.idx, 1.f)
                                          : juce::MidiMessage::noteOff (Params::keyMidiChannel, c.idx), ctx);
                break;
        }
    };
    for (int i = 0; i < n1; ++i) run (cmdBuf[(size_t) (s1 + i)]);
    for (int i = 0; i < n2; ++i) run (cmdBuf[(size_t) (s2 + i)]);
    cmdFifo.finishedRead (n1 + n2);
}

//==============================================================================
int MeltdeckProcessor::targetForParam (const juce::String& id) const
{
    for (size_t i = 0; i < paramList.size(); ++i)
        if (paramList[i]->paramID == id) return (int) i;
    return -1;
}

juce::String MeltdeckProcessor::describeTarget (int t) const
{
    if (t < 0) return "-";
    const int np = (int) paramList.size();
    if (t < np) return paramList[(size_t) t]->name;
    t -= np;
    if (t < Params::numDecks * Params::numCues) return "Deck " + juce::String (t / Params::numCues + 1) + " Cue " + juce::String (t % Params::numCues + 1);
    t -= Params::numDecks * Params::numCues;
    return "Deck " + juce::String (t + 1) + " Play";
}

juce::String MeltdeckProcessor::paramForTarget (int t) const { return t >= 0 && t < (int) paramList.size() ? paramList[(size_t) t]->paramID : juce::String(); }

juce::String MeltdeckProcessor::describeMappingFor (int target) const
{
    juce::StringArray s;
    for (int i = 0; i < 16 * 128; ++i)
    {
        if (ccMap[(size_t) i].load() == target) s.add ("CC" + juce::String (i % 128) + " ch" + juce::String (i / 128 + 1));
        if (noteMap[(size_t) i].load() == target) s.add (juce::MidiMessage::getMidiNoteName (i % 128, true, true, 3) + " ch" + juce::String (i / 128 + 1));
    }
    return s.joinIntoString (", ");
}

void MeltdeckProcessor::clearMappingsFor (int target)
{
    for (auto& a : ccMap) if (a.load() == target) a.store (-1);
    for (auto& a : noteMap) if (a.load() == target) a.store (-1);
}

void MeltdeckProcessor::clearAllMappings()
{
    for (auto& a : ccMap) a.store (-1);
    for (auto& a : noteMap) a.store (-1);
}

void MeltdeckProcessor::applyTarget (int t, float norm, bool on, const BeatContext& ctx)
{
    const int np = (int) paramList.size();
    if (t < np)
    {
        auto* prm = paramList[(size_t) t];
        if (dynamic_cast<juce::AudioParameterBool*> (prm) != nullptr) prm->setValueNotifyingHost (on ? 1.f : 0.f);
        else prm->setValueNotifyingHost (norm);
        return;
    }
    t -= np;
    if (t < Params::numDecks * Params::numCues)
    {
        auto& d = *decks[(size_t) (t / Params::numCues)];
        if (on) d.cueDown (t % Params::numCues, ctx);
        else d.cueUp (t % Params::numCues);
        return;
    }
    t -= Params::numDecks * Params::numCues;
    if (t < Params::numDecks && on) decks[(size_t) t]->togglePlay (ctx);
}

void MeltdeckProcessor::handleMidi (const juce::MidiMessage& m, const BeatContext& ctx)
{
    const int ch = juce::jlimit (1, 16, m.getChannel()) - 1;
    const bool isCC = m.isController();
    const bool isNote = m.isNoteOnOrOff();
    if (! isCC && ! isNote) return;
    const int num = isCC ? m.getControllerNumber() : m.getNoteNumber();
    const size_t key = (size_t) (ch * 128 + num);

    // kit pads (the open deck's kit): learn a pad's note, then pads play
    if (isNote)
    {
        auto& kit = kits[(size_t) juce::jlimit (0, Params::numDecks - 1, kitFocusDeck.load())];
        if (const int pl = kit.padLearn.load(); pl >= 0 && m.isNoteOn())
        {
            for (int i = 0; i < bd::numPadSlots; ++i) if (kit.padMidi[i].load() == (int) key) kit.padMidi[i].store (-1);
            kit.padMidi[pl].store ((int) key);
            kit.padLearn.store (-1);
            return;
        }
        if (learnTarget.load() < 0)
            if (const int pd = kit.padForNote (ch, num); pd >= 0)
            {
                if (m.isNoteOn()) kit.padDown (pd, m.getVelocity());
                else kit.padUp (pd);
                return;
            }
    }

    // MIDI learn: the first CC or note-on after selecting a control gets bound to it
    const int lt = learnTarget.load();
    if (lt >= 0 && (isCC || m.isNoteOn()))
    {
        (isCC ? ccMap : noteMap)[key].store (lt);
        learnTarget.store (-1);
        lastLearnedTarget.store (lt);
        return;
    }

    if (isCC)
    {
        const int t = ccMap[key].load();
        const int v = m.getControllerValue();
        if (t >= 0) { applyTarget (t, (float) v / 127.f, v >= 64, ctx); uiCcTarget.store (t); }
        return;
    }

    const bool on = m.isNoteOn();
    const int t = noteMap[key].load();
    if (t >= 0) { applyTarget (t, on ? m.getFloatVelocity() : 0.f, on, ctx); return; }

    // ---- Default note map ----
    // Channel 1: notes 36-67 = hot cues (8 per deck: C2-G2 deck 1, G#2-D#3 deck 2 ...), 68-71 = play/pause decks 1-4
    // Channels 2-5: notes 36+ = slices for decks 1-4 (velocity-sensitive hits; note-off ends Gate hits)
    // Channel 16: the laptop keyboard. Notes 0-15 = left key grid, 16-31 = right key grid, each on its chosen deck:
    //   Slice Pads on: slices 1-16; off: keys 1-8 play hot cues 1-8.
    if (ch == 0)
    {
        if (num >= 36 && num < 36 + Params::numDecks * Params::numCues)
        {
            auto& d = *decks[(size_t) ((num - 36) / Params::numCues)];
            if (on) d.cueDown ((num - 36) % Params::numCues, ctx);
            else d.cueUp ((num - 36) % Params::numCues);
        }
        else if (num >= 68 && num < 72 && on) decks[(size_t) (num - 68)]->togglePlay (ctx);
    }
    else if (ch >= 1 && ch <= 4 && num >= 36)
    {
        auto& d = *decks[(size_t) (ch - 1)];
        if (on) d.hitDown (num - 36, m.getFloatVelocity(), ctx); else d.hitUp (num - 36);
    }
    else if (ch == Params::keyMidiChannel - 1 && num < 32)
    {
        auto* side = apvts.getRawParameterValue (num < 16 ? "keysLeft" : "keysRight");
        auto& d = *decks[(size_t) juce::jlimit (0, Params::numDecks - 1, (int) side->load())];
        const int k = num % 16;
        if (d.slicePadsOn()) { if (on) d.hitDown (k, 1.f, ctx); else d.hitUp (k); }
        else if (k < Params::numCues) { if (on) d.cueDown (k, ctx); else d.cueUp (k); }
    }
}

//==============================================================================
void MeltdeckProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    prevBlockMs = curBlockMs;
    curBlockMs = juce::Time::getMillisecondCounterHiRes();
    curBlockN = n;
    if (n > fxBus.getNumSamples())
    {
        for (auto& b : deckBufs) b.setSize (2, n, false, false, true);
        for (auto& b : kitOnly) b.setSize (2, n, false, false, true);
        fxByp.setSize (2, n, false, false, true);
        for (auto& b : keyBufs) b.setSize (2, n, false, false, true);
        for (auto& b : rowKeyBuf) b.setSize (2, n, false, false, true);
        for (auto& kt : kitTaps) kt.tmp.setSize (2, n, false, false, true);
        fxDry.setSize (2, n, false, false, true);
        for (auto* b : { &fxBus, &dryBus, &inBuf, &extInBuf, &sysInBuf }) b->setSize (2, n, false, false, true);
    }

    // ---- Inputs ----
    const int numIn = getTotalNumInputChannels();
    inBuf.clear();
    if (numIn > 0)
    {
        inBuf.copyFrom (0, 0, buffer, 0, 0, n);
        inBuf.copyFrom (1, 0, buffer, numIn > 1 ? 1 : 0, 0, n);
        // mono mics (e.g. built-in / USB mic) only fill the left channel: copy it across
        if (inBuf.getMagnitude (1, 0, n) == 0.f && inBuf.getMagnitude (0, 0, n) > 0.f) inBuf.copyFrom (1, 0, inBuf, 0, 0, n);
    }
    externalIO.pullInput (extInBuf.getWritePointer (0), extInBuf.getWritePointer (1), n);
    systemAudio.pull (sysInBuf.getWritePointer (0), sysInBuf.getWritePointer (1), n);

    // ---- Clock ----
    BeatContext ctx;
    ctx.sampleRate = sr;
    ctx.bpm = pBpm->load();
    bool hostPlaying = false;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (pHostSync->load() > 0.5f)
            {
                if (auto b = pos->getBpm()) ctx.bpm = *b;
                if (pos->getIsPlaying())
                    if (auto ppq = pos->getPpqPosition()) { ctx.beatPos = *ppq; hostPlaying = true; }
            }
        }
    }
    ctx.bpm = juce::jlimit (20.0, 400.0, ctx.bpm);
    ctx.beatsPerSample = ctx.bpm / 60.0 / sr;
    if (! hostPlaying) ctx.beatPos = internalBeat;
    internalBeat = ctx.beatPos + n * ctx.beatsPerSample;
    uiBpm = ctx.bpm;
    uiBeat = ctx.beatPos;

    // ---- Events ----
    {
        const int sig = (int) apvts.getRawParameterValue ("timeSig")->load();
        const double lb = Params::launchBeatsFor ((int) apvts.getRawParameterValue ("launchQ")->load(), sig);
        for (auto& k : kits) k.barSteps.store (juce::jmax (4, (int) std::lround (Params::barBeatsFor (sig) * 4.0)));
        const bool pts = apvts.getRawParameterValue ("pauseToStart")->load() > 0.5f;
        // KIT mode always plays from the top: a paused deck with its kit on goes back to START (and the kit to bar 1)
        for (int i = 0; i < Params::numDecks; ++i)
            { decks[(size_t) i]->launchBeats = lb; decks[(size_t) i]->pauseToStart = pts || pKit[i]->load() > 0.5f; }
    }
    handleCommands (ctx);
    for (const auto meta : midi) handleMidi (meta.getMessage(), ctx);
    midi.clear();

    // ---- FX rack: each unit runs on every target it's switched to (Master and/or deck inserts) ----
    // A unit's step lane (when sequenced) gates it on lit steps only.
    const double fxStepBeats = Params::seqRateBeats[juce::jlimit (0, 3, (int) pFxSeqRate->load())];
    const int fxStep = (int) ((((long long) std::floor (ctx.beatPos / fxStepBeats + 1.0e-9)) % Params::numSteps + Params::numSteps) % Params::numSteps);
    bool anyFxSeq = false;
    bool unitOn[Params::numFx];
    {
        std::atomic<float>* onP[Params::numFx] { pdOn, dsOn, gtOn, mlOn, fzOn, ppOn, rvOn };
        for (int f = 0; f < Params::numFx; ++f)
        {
            bool on = onP[f]->load() > 0.5f;
            if (fxSeqOn[f]->load() > 0.5f) { anyFxSeq = true; on = on && ((fxSeqMask[f].load() >> fxStep) & 1u) != 0u; }
            unitOn[f] = on;
            fxImpactBlock[f] = 0.f;
        }
    }
    uiFxStep = anyFxSeq ? fxStep : -1;
    const int tailLen = (int) (sr * 6.0);

    auto runFx = [&] (juce::AudioBuffer<float>& buf, int target)
    {
        auto& fs = fxSets[(size_t) target];
        float* L = buf.getWritePointer (0);
        float* R = buf.getWritePointer (1);
        // a unit runs here while switched to this target, and keeps running (off) until its tail has rung out
        auto mine = [&] (int f)
        {
            // M overrides the deck targets: while a unit is on Master it runs there only
            const bool here = fxTarget[f][target]->load() > 0.5f && (target == 0 || fxTarget[f][0]->load() < 0.5f);
            if (here) fs.tail[f] = tailLen;
            else if (fs.tail[f] > 0) fs.tail[f] -= n;
            if (! here && fs.tail[f] <= 0) return false;
            fxDry.copyFrom (0, 0, buf, 0, 0, n);
            fxDry.copyFrom (1, 0, buf, 1, 0, n);
            return true;
        };
        auto on = [&] (int f) { return unitOn[f] && fxTarget[f][target]->load() > 0.5f && (target == 0 || fxTarget[f][0]->load() < 0.5f); };
        // after a unit runs: measure how far it pushed the signal away from what went in
        auto measure = [&] (int f)
        {
            double dIn = 0.0, dDiff = 0.0;
            for (int c = 0; c < 2; ++c)
            {
                const float* w = buf.getReadPointer (c);
                const float* d = fxDry.getReadPointer (c);
                for (int i = 0; i < n; i += 2) { dIn += d[i] * d[i]; dDiff += (w[i] - d[i]) * (w[i] - d[i]); }
            }
            const double inRms = std::sqrt (dIn / (n + 1)), diffRms = std::sqrt (dDiff / (n + 1));
            fxImpactBlock[f] = juce::jmax (fxImpactBlock[f], (float) juce::jlimit (0.0, 1.0, std::sqrt (diffRms / juce::jmax (0.03, inRms))));
        };
        if (mine (0)) { fs.pitchDist.process (L, R, n, on (0), pdSemi->load(), pdJit->load(), pdMix->load()); measure (0); }
        if (mine (1)) { fs.distort.process (L, R, n, on (1), dsDrive->load(), dsCrush->load(), dsMix->load()); measure (1); }
        if (mine (2)) { fs.gate.process (L, R, n, on (2), gtRate->load(), (int) gtPat->load(), gtDepth->load(), ctx); measure (2); }
        if (mine (3)) { fs.melt.process (L, R, n, on (3), mlAmt->load(), mlWob->load(), mlMix->load()); measure (3); }
        if (mine (4)) { fs.freeze.process (L, R, n, on (4), fzSize->load(), fzJit->load(), fzMix->load()); measure (4); }
        if (mine (5)) { fs.pingPong.process (L, R, n, on (5), ppTime->load(), ppFb->load(), ppMix->load(), ctx); measure (5); }
        if (mine (6)) { fs.reverb.process (L, R, n, on (6), rvSize->load(), rvDamp->load(), rvMix->load()); measure (6); }
    };

    // ---- Decks: inserts per deck, then everything goes to the master bus (where Master-targeted units run) ----
    fxBus.clear(); dryBus.clear();
    bool anySolo = false;
    for (int i = 0; i < Params::numDecks; ++i) anySolo |= pSolo[i]->load() > 0.5f;
    // render every deck (+ its breakdown kit) first, then run inserts in routing order: a deck that feeds another
    // deck is finished (inserts, mute) before it's mixed into that deck, which then runs its own inserts
    {
        uint32_t want[Params::numDecks] {};
        for (int i = 0; i < Params::numDecks; ++i)
            if (const int d = routeOf (i); d >= 0) want[d] |= duckRowMask[i].load();
        for (int i = 0; i < Params::numDecks; ++i) kits[(size_t) i].keyMask.store (want[i]);
    }
    for (int i = 0; i < Params::numDecks; ++i)
    {
        auto& db = deckBufs[(size_t) i];
        auto& kit = kits[(size_t) i];
        const bool kitOn = pKit[i]->load() > 0.5f && kit.uiState.load() == 2;
        decks[(size_t) i]->kitReplaces.store (false);   // the track keeps playing under the kit (LOOP VOL sets its level)
        auto& dk = *decks[(size_t) i];
        dk.render (db, n, ctx);
        {
            // LOOP VOL (smoothed): the loop's own level. The kit is added after this, with KIT VOL.
            // LOOP off (loopAud): the loop part is silent (a 10 ms fade, no click); LOOP VOL stays where it is
            const float target = pLoopAud[i]->load() > 0.5f ? pLoopVol[i]->load() : 0.f;
            float gsm = loopGainSm[i];
            const float a = (float) (1.0 - std::exp (-1.0 / (0.01 * sr)));
            float* L0 = db.getWritePointer (0); float* R0 = db.getWritePointer (1);
            for (int k = 0; k < n; ++k) { gsm += (target - gsm) * a; L0[k] *= gsm; R0[k] *= gsm; }
            loopGainSm[i] = gsm;
        }
        // the kit plays into its own buffer, goes into its history, and is read back live or from the past
        // (wherever the deck's Repeat / Stutter / Chop / Glitch head is), then added to the deck
        {
            // RANK PREVIEW: a new one (or a stop) from the message thread, then play it into the deck once
            if (const juce::SpinLock::ScopedTryLockType sl (rankPrevLock); sl.isLocked() && rankPrevNew[i].load())
            {
                rankPrevNew[i].store (false);
                std::swap (rankPrevAudio[(size_t) i], rankPrev[(size_t) i]);   // the old buffer is freed on the message thread later
                rankPrevPos[i] = 0;
                if (rankPrevAudio[(size_t) i] != nullptr && rankPrevAudio[(size_t) i]->getNumSamples() == 0) rankPrevAudio[(size_t) i] = nullptr;
            }
        }
        auto& kt = kitTaps[(size_t) i];
        kt.tmp.clear (0, n);
        // the kit runs on its track's clock (tempo and beat phase), not the master's, so the loop and the kit are
        // always together: with SYNC on the track is on the master anyway; with SYNC off the kit follows the track
        BeatContext kctx = ctx;
        // only while the track plays: a paused track's clock stands still, so the kit starts on the track's own
        // beat (not on a clock that ran on while paused)
        if (dk.kitClockOk && dk.kitClockBps > 0.0 && dk.uiPlaying.load())
        {
            const double bps = dk.kitClockBps;
            if (! kitClockInit[i]) { kitBeat[i] = dk.kitClockBeat; kitClockInit[i] = true; }
            // stay on the track's beat phase (within a bar): small drift is pulled in, a jump (seek, loop) snaps
            const double want = dk.kitClockBeat - std::floor (dk.kitClockBeat / 4.0) * 4.0;
            const double have = kitBeat[i] - std::floor (kitBeat[i] / 4.0) * 4.0;
            double diff = want - have;
            if (diff > 2.0) diff -= 4.0; else if (diff < -2.0) diff += 4.0;
            if (std::abs (diff) > 0.2) kitBeat[i] += diff; else kitBeat[i] += diff * 0.1;
            kctx.beatPos = kitBeat[i];
            kctx.beatsPerSample = bps;
            kctx.bpm = bps * 60.0 * sr;
            kitBeat[i] += bps * n;
        }
        else kitClockInit[i] = false;
        uiKitBpm[i].store ((float) kctx.bpm);
        // TEMPO FIT: under SYNC the slices play at the master tempo (and keep their pitch)
        if (dk.kitTrackBpm > 20.0) kit.trackBpm.store ((float) dk.kitTrackBpm);
        kit.fitOn.store (pSyncD[i]->load() > 0.5f);
        kit.render (kt.tmp, n, kctx, kitOn, dk.uiPlaying.load(), pGainD[i]->load() * juce::Decibels::decibelsToGain (pTrimD[i]->load()) * pKitVol[i]->load(), pPanD[i]->load());
        // KIT A-D: the ranks / slices sent to a kit bus run through that bus's FX RACK chain, then join the kit
        for (int kb = 0; kb < bd::KitPlayer::numKitBuses; ++kb)
        {
            if (kit.busN < n) break;
            float* bl = kit.busL[kb].data(); float* br = kit.busR[kb].data();
            rack.process (rk::kitBus (i, kb), bl, br, n, kctx);
            kt.tmp.addFrom (0, 0, bl, n);
            kt.tmp.addFrom (1, 0, br, n);
        }
        kitOnly[(size_t) i].clear (0, n);
        {
            // two histories: what the kit played (dry) and what you heard (heard). A first pass reads the dry
            // history; once a loop (Repeat / Stutter) has gone round, it reads the heard one a loop back, so a
            // held repeat keeps looping for as long as you hold it
            const int rl = kt.ring.getNumSamples();
            float* dL = kt.ring.getWritePointer (0); float* dR = kt.ring.getWritePointer (1);
            float* hL = kt.heard.getWritePointer (0); float* hR = kt.heard.getWritePointer (1);
            const float* kL = kt.tmp.getReadPointer (0); const float* kR = kt.tmp.getReadPointer (1);
            float* oL = db.getWritePointer (0); float* oR = db.getWritePointer (1);
            const bool used = dk.kitTapUsed;
            const int tn = (int) dk.kitTap.size();
            auto read = [&] (const float* bl, const float* br, float d, float& l, float& r)
            {
                d = juce::jlimit (1.f, (float) (rl - 4), d);
                double p = (double) kt.w - (double) d;
                if (p < 0.0) p += rl;
                const int a0 = (int) p, a1 = a0 + 1 >= rl ? 0 : a0 + 1;
                const float f = (float) (p - a0);
                l = bl[a0] + (bl[a1] - bl[a0]) * f; r = br[a0] + (br[a1] - br[a0]) * f;
            };
            // src 0 = live, 1 = dry history, 2 = heard history
            auto tapRead = [&] (int src, float d, int k, float& l, float& r)
            {
                if (src == 0) { l = kL[k]; r = kR[k]; }
                else if (src == 1) read (dL, dR, d, l, r);
                else read (hL, hR, d, l, r);
            };
            for (int k = 0; k < n; ++k)
            {
                dL[kt.w] = kL[k]; dR[kt.w] = kR[k];
                const bool tapped = used && k < tn;
                const float d = tapped ? dk.kitTap[(size_t) k] : 0.f;
                const float lp = tapped ? dk.kitLoop[(size_t) k] : 0.f;
                const float g = tapped ? dk.kitTapGain[(size_t) k] : 1.f;
                int src = 0; float dd = 0.f;
                if (lp >= 8.f && d >= lp * 0.9f) { src = 2; dd = lp; }   // gone round once (the track's tempo can wobble a little)
                else if (d >= 0.5f) { src = 1; dd = d; }
                if (src != kt.src || std::abs (dd - kt.tap) > 4.f) { kt.oldSrc = kt.src; kt.oldTap = kt.tap; kt.xf = 128; }   // a jump: crossfade
                kt.src = src; kt.tap = dd;
                float l, r;
                tapRead (src, dd, k, l, r);
                if (kt.xf > 0)
                {
                    float ol, orr;
                    tapRead (kt.oldSrc, kt.oldTap, k, ol, orr);
                    const float x = (float) kt.xf / 128.f;
                    l = l * (1.f - x) + ol * x; r = r * (1.f - x) + orr * x;
                    --kt.xf;
                }
                hL[kt.w] = l; hR[kt.w] = r;   // heard history: before the gain (so a stutter's decay doesn't stack)
                oL[k] += l * g; oR[k] += r * g;
                kitOnly[(size_t) i].setSample (0, k, l * g); kitOnly[(size_t) i].setSample (1, k, r * g);
                if (++kt.w >= rl) kt.w = 0;
            }
            {
                // LOOP <> KIT duck: the ducked part dips with the other part's level (fast attack, ~150 ms release)
                const int mode = (int) apvts.getRawParameterValue (Params::d (i, "lkDuck"))->load();
                if (mode > 0)
                {
                    const float amt = apvts.getRawParameterValue (Params::d (i, "lkDuckAmt"))->load();
                    auto pv = [&] (const char* id) { return apvts.getRawParameterValue (Params::d (i, id))->load(); };
                    const float at = (float) (1.0 - std::exp (-1.0 / (pv ("dkAtk") * 0.001 * sr))), rl = (float) (1.0 - std::exp (-1.0 / (pv ("dkRel") * 0.001 * sr)));
                    const int holdN = (int) (pv ("dkHold") * 0.001 * sr);
                    const float kn = juce::jlimit (0.f, 1.f, pv ("dkKnee") / 24.f);
                    int& hl = lkHold[i];
                    auto& ko = kitOnly[(size_t) i];
                    float* xL = db.getWritePointer (0); float* xR = db.getWritePointer (1);
                    float* kL = ko.getWritePointer (0); float* kR = ko.getWritePointer (1);
                    float e = lkEnv[i], red = 0.f;
                    for (int k = 0; k < n; ++k)
                    {
                        const float lL = xL[k] - kL[k], lR = xR[k] - kR[k];
                        const float key = mode == 1 ? juce::jmax (std::abs (kL[k]), std::abs (kR[k])) : juce::jmax (std::abs (lL), std::abs (lR));
                        if (key > e) { e += (key - e) * at; hl = holdN; }
                        else if (hl > 0) --hl;
                        else e += (key - e) * rl;
                        const float x = juce::jlimit (0.f, 1.f, e * 4.f), soft = x * x * (3.f - 2.f * x);
                        red = amt * (x + (soft - x) * kn);   // KNEE: soft = the dip eases in
                        const float g = 1.f - red;
                        if (mode == 1) { xL[k] = lL * g + kL[k]; xR[k] = lR * g + kR[k]; }
                        else { kL[k] *= g; kR[k] *= g; xL[k] = lL + kL[k]; xR[k] = lR + kR[k]; }
                    }
                    lkEnv[i] = e;
                    uiLkDuck[i].store (red);
                }
                else { lkEnv[i] = 0.f; uiLkDuck[i].store (0.f); }
            }
            if (auto* pv = rankPrevAudio[(size_t) i].get(); pv != nullptr && dk.uiPlaying.load())
            { rankPrevPos[i] = pv->getNumSamples(); uiRankPreview[i].store (-1); }   // the track started: the play-through ends
            if (auto* pv = rankPrevAudio[(size_t) i].get())
            {
                const int left = juce::jmin (n, pv->getNumSamples() - rankPrevPos[i]);
                for (int c = 0; c < 2; ++c)
                {
                    db.addFrom (c, 0, *pv, c, rankPrevPos[i], left);
                    kitOnly[(size_t) i].addFrom (c, 0, *pv, c, rankPrevPos[i], left);
                }
                rankPrevPos[i] += left;
                if (rankPrevPos[i] >= pv->getNumSamples()) uiRankPreview[i].store (-1);
            }
            {
                auto& ko = kitOnly[(size_t) i];
                decks[(size_t) i]->liveKit.push (ko.getReadPointer (0), ko.getReadPointer (1), n, sr);
                decks[(size_t) i]->liveLoop.push (db.getReadPointer (0), db.getReadPointer (1), n, sr, ko.getReadPointer (0), ko.getReadPointer (1));
            }
        }
    }
    // each deck's own sound, before others are routed into it: the key that a routed deck ducks under
    for (int i = 0; i < Params::numDecks; ++i)
        for (int c = 0; c < 2; ++c) keyBufs[(size_t) i].copyFrom (c, 0, deckBufs[(size_t) i], c, 0, n);
    int depth[Params::numDecks] {};
    for (int i = 0; i < Params::numDecks; ++i)
        for (int j = routeOf (i); j >= 0 && depth[i] < Params::numDecks; j = routeOf (j)) ++depth[i];
    int order[Params::numDecks] { 0, 1, 2, 3 };
    std::stable_sort (std::begin (order), std::end (order), [&] (int a, int b) { return depth[a] > depth[b]; });
    for (int i : order)
    {
        auto& db = deckBufs[(size_t) i];
        {
            // FX > LOOP / FX > KIT, and for each of them FX on MID / SIDE: the parts switched off skip the deck's inserts
            // (set aside, then added back). Mid = (L + R) / 2, side = (L - R) / 2; L = mid + side, R = mid - side
            const bool fxLoop = pLoopFx[i]->load() > 0.5f, fxKit = pKitFx[i]->load() > 0.5f;
            const float lM = fxLoop && pLoopFxM[i]->load() > 0.5f ? 1.f : 0.f, lS = fxLoop && pLoopFxS[i]->load() > 0.5f ? 1.f : 0.f;
            const float kM = fxKit && pKitFxM[i]->load() > 0.5f ? 1.f : 0.f, kS = fxKit && pKitFxS[i]->load() > 0.5f ? 1.f : 0.f;
            fxByp.clear (0, n);
            auto& ko = kitOnly[(size_t) i];
            {
                float* xl = db.getWritePointer (0); float* xr = db.getWritePointer (1);
                float* bl = fxByp.getWritePointer (0); float* br = fxByp.getWritePointer (1);
                const float* kl = ko.getReadPointer (0); const float* kr = ko.getReadPointer (1);
                for (int k = 0; k < n; ++k)
                {
                    const float pl = xl[k] - kl[k], pr = xr[k] - kr[k];           // the loop (track) part
                    const float loM = 0.5f * (pl + pr), loS = 0.5f * (pl - pr);
                    const float kiM = 0.5f * (kl[k] + kr[k]), kiS = 0.5f * (kl[k] - kr[k]);
                    const float fM = loM * lM + kiM * kM, fS = loS * lS + kiS * kS;            // into the FX
                    const float dM = loM * (1.f - lM) + kiM * (1.f - kM), dS = loS * (1.f - lS) + kiS * (1.f - kS);   // around them
                    xl[k] = fM + fS; xr[k] = fM - fS;
                    bl[k] = dM + dS; br[k] = dM - dS;
                }
            }
            rack.process (i + 1, db.getWritePointer (0), db.getWritePointer (1), n, ctx);   // the deck's own FX RACK chain
            db.addFrom (0, 0, fxByp, 0, 0, n);
            db.addFrom (1, 0, fxByp, 1, 0, n);
        }
        {
            // TRACK EQ: 8 bands on all of this deck's sound (loop, kit, decks routed in, after its FX), then the output gain
            if (pEq[i][0]->load() > 0.5f)
            {
                for (int b = 0; b < Params::numEqBands; ++b)
                {
                    float key[4];
                    for (int k = 0; k < 4; ++k) key[k] = pEq[i][2 + b * 4 + k]->load();
                    if (std::memcmp (key, &loopEqKey[i][b * 4], sizeof (key)) != 0)
                    {
                        loopEq[i][b].set (Params::eqBandType[b], sr, juce::jmin ((double) key[1], sr * 0.45), key[3], key[2]);
                        std::memcpy (&loopEqKey[i][b * 4], key, sizeof (key));
                    }
                    if (key[0] < 0.5f) continue;
                    if (Params::eqBandType[b] != 3 && Params::eqBandType[b] != 4 && std::abs (key[2]) < 0.01f) continue;   // flat
                    for (int c = 0; c < 2; ++c)
                    {
                        float* x = db.getWritePointer (c);
                        for (int k = 0; k < n; ++k) x[k] = loopEq[i][b].process (x[k], c);
                    }
                }
                const float og = juce::Decibels::decibelsToGain (pEq[i][1]->load());
                if (std::abs (og - 1.f) > 1.0e-4f) db.applyGain (0, n, og);
            }
            decks[(size_t) i]->loopScope.push (db.getReadPointer (0), db.getReadPointer (1), n);   // the EQ screen's spectrum
        }
        // mute / solo (after the deck's inserts, so tails go quiet too), with a short fade
        {
            const float target = (pMute[i]->load() > 0.5f || (anySolo && pSolo[i]->load() < 0.5f)) ? 0.f : 1.f;
            if (target != muteGain[i] || target < 1.f)
            {
                const float stp = (float) (1.0 / (0.005 * sr));
                for (int k = 0; k < n; ++k)
                {
                    muteGain[i] = target > muteGain[i] ? juce::jmin (target, muteGain[i] + stp) : juce::jmax (target, muteGain[i] - stp);
                    db.setSample (0, k, db.getSample (0, k) * muteGain[i]);
                    db.setSample (1, k, db.getSample (1, k) * muteGain[i]);
                }
            }
        }
        decks[(size_t) i]->uiPeak.store (juce::jmax (db.getMagnitude (0, 0, n), db.getMagnitude (1, 0, n)));
        decks[(size_t) i]->scope.push (db.getReadPointer (0), db.getReadPointer (1), n);   // all of the deck: track, kit, routed-in decks, inserts
        decks[(size_t) i]->live.push (db.getReadPointer (0), db.getReadPointer (1), n, sr);
        if (const int rt = routeOf (i); rt >= 0)
        {
            if (duckRowMask[i].load() != 0)
            {
                // duck under only the chosen kit rows of the target deck
                auto& kk = kits[(size_t) rt];
                auto& kb = rowKeyBuf[(size_t) i];
                kb.clear (0, n);
                const int m = juce::jmin (n, kk.keyN);
                if (m > 0) { kb.copyFrom (0, 0, kk.keyL.data(), m); kb.copyFrom (1, 0, kk.keyR.data(), m); }
                duckUnder (i, db, kb, n);
            }
            else duckUnder (i, db, keyBufs[(size_t) rt], n);
        }
        else uiDuckDb[i].store (0.f);
        auto& dest = routeOf (i) >= 0 ? deckBufs[(size_t) routeOf (i)] : fxBus;
        dest.addFrom (0, 0, db, 0, 0, n);
        dest.addFrom (1, 0, db, 1, 0, n);
    }

    // ---- Live input monitor (through the FX) ----
    const float mon = pInMon->load() * juce::Decibels::decibelsToGain (pInGain->load());
    if (mon > 0.0001f)
    {
        const int rs = (int) pRecSource->load();
        auto& src = rs == 1 ? extInBuf : (rs == 3 ? sysInBuf : inBuf);   // (master and decks are already in the mix)
        fxBus.addFrom (0, 0, src, 0, 0, n, mon);
        fxBus.addFrom (1, 0, src, 1, 0, n, mon);
    }

    // ---- Master FX chain ----
    juce::ignoreUnused (runFx);   // (the old FX row is gone: its units moved into the FX RACK)
    rack.process (0, fxBus.getWritePointer (0), fxBus.getWritePointer (1), n, ctx);   // the MAIN FX RACK chain
    {
        // the visuals follow the FX RACK: how hard each kind of device is working, on MAIN and on each deck (its own + KIT A-D)
        float dk[Params::numDecks][Params::numFx] {};
        for (int b = 0; b < rk::numBuses; ++b)
        {
            if (rack.used[b].load() == 0) continue;
            for (int q = 0; q < rk::numSlots; ++q)
            {
                const int f = rk::visOf (rack.typeAt (b, q));
                if (f < 0) continue;
                const float lv = rack.uiLevel[b][q].load();
                if (b == 0) fxImpactBlock[f] = juce::jmax (fxImpactBlock[f], lv);
                else if (const int d = rk::deckOfBus (b); d >= 0) dk[d][f] = juce::jmax (dk[d][f], lv);
            }
        }
        for (int d = 0; d < Params::numDecks; ++d)
            for (int f = 0; f < Params::numFx; ++f) deckFxImpact[d][f].store (dk[d][f]);
    }
    for (int f = 0; f < Params::numFx; ++f)
    {
        const float x = fxImpactBlock[f];
        fxImpactSm[f] += (x - fxImpactSm[f]) * (x > fxImpactSm[f] ? 0.5f : 0.08f);
        fxImpact[f].store (fxImpactSm[f]);
    }

    // ---- Output ----
    const float mg = pMGain->load();
    buffer.clear();
    for (int c = 0; c < juce::jmin (2, buffer.getNumChannels()); ++c)
    {
        buffer.addFrom (c, 0, fxBus, c, 0, n, mg);
        buffer.addFrom (c, 0, dryBus, c, 0, n, mg);
    }
    {
        // master limiter: the peaks are held under -0.3 dBFS (both channels together, so the image stays put).
        // It looks 1.5 ms ahead, so the gain eases down before a peak arrives instead of cutting into the hit
        // (that flattened the transients), and comes back over ~80 ms. A hard clip at the ceiling is only a last guard.
        const float ceil = 0.966f, rel = (float) (1.0 - std::exp (-1.0 / (0.08 * sr)));
        const float att = (float) (1.0 - std::exp (-5.0 / limLA));
        const int nc = juce::jmin (2, buffer.getNumChannels());
        float* L = buffer.getWritePointer (0);
        float* R = buffer.getWritePointer (nc - 1);
        float gmin = 1.f;
        const int nn = (int) limNeed.size();
        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i], inR = nc > 1 ? R[i] : L[i];
            const float pk = juce::jmax (std::abs (inL), std::abs (inR));
            limNeed[(size_t) (limW % nn)] = pk > ceil ? ceil / pk : 1.f;
            float target = 1.f;
            for (float v : limNeed) target = juce::jmin (target, v);   // the lowest gain any sample in the look-ahead needs
            limG = target < limG ? limG + (target - limG) * att : limG + (target - limG) * rel;
            gmin = juce::jmin (gmin, limG);
            const int di = limW % limLA;
            const float oL = limDL[(size_t) di], oR = limDR[(size_t) di];
            limDL[(size_t) di] = inL; limDR[(size_t) di] = inR;
            ++limW; if (limW >= nn * limLA) limW = 0;
            L[i] = juce::jlimit (-ceil, ceil, oL * limG);
            if (nc > 1) R[i] = juce::jlimit (-ceil, ceil, oR * limG);
        }
        uiLimitDb.store (juce::Decibels::gainToDecibels (gmin, -40.f));
    }
    uiLevel = buffer.getMagnitude (0, n);
    masterScope.push (buffer.getReadPointer (0), buffer.getReadPointer (juce::jmin (1, buffer.getNumChannels() - 1)), n);
    {
        // master history for the MASTER drag-out (what you hear, after the limiter)
        const int len = mHist.getNumSamples();
        if (len > n)
        {
            int w = mHistW.load();
            const int first = juce::jmin (n, len - w);
            for (int c = 0; c < 2; ++c)
            {
                const int sc = juce::jmin (c, buffer.getNumChannels() - 1);
                mHist.copyFrom (c, w, buffer, sc, 0, first);
                if (first < n) mHist.copyFrom (c, 0, buffer, sc, first, n - first);
            }
            w = (w + n) % len;
            mHistSeq.fetch_add (1);
            mHistW.store (w);
            mHistBeat.store (ctx.beatPos + n * ctx.beatsPerSample);
            mHistBpm.store (ctx.bpm);
            mHistFill.store (juce::jmin (len, mHistFill.load() + n));
            mHistSeq.fetch_add (1);
        }
    }

    // ---- Sub hit detector (drives the UI tremor) ----
    {
        const float c = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 90.0 / sr));
        const float atk = (float) (1.0 - std::exp (-1.0 / (0.004 * sr)));
        const float rel = (float) std::exp (-1.0 / (0.09 * sr));
        const float slw = (float) (1.0 - std::exp (-1.0 / (0.6 * sr)));
        const float* l = buffer.getReadPointer (0);
        const float* r = buffer.getReadPointer (juce::jmin (1, buffer.getNumChannels() - 1));
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (l[i] + r[i]);
            subLp1 += (m - subLp1) * c;
            subLp2 += (subLp1 - subLp2) * c;
            const float a = std::abs (subLp2);
            subFast = a > subFast ? subFast + (a - subFast) * atk : subFast * rel;
            subSlow += (subFast - subSlow) * slw;
            if (subHold > 0) --subHold;
            else if (subFast > 0.05f && subFast > subSlow * 1.7f)
            {
                subHitStrength = juce::jlimit (0.25f, 1.f, subFast * 2.5f);
                subHitCount.fetch_add (1);
                subHold = (int) (0.11 * sr);
            }
        }
    }

    // ---- Recorder ----
    {
        const int src = (int) pRecSource->load();
        // 0 app input, 1 external input, 2 master, 3 computer audio, 4-7 a deck (after its inserts)
        const auto& srcBuf = src == 0 ? inBuf : src == 1 ? extInBuf : src == 2 ? buffer : src == 3 ? sysInBuf
                           : deckBufs[(size_t) juce::jlimit (0, Params::numDecks - 1, src - 4)];
        const int srcR = (src == 2 && buffer.getNumChannels() < 2) ? 0 : 1;
        recScope.push (srcBuf.getReadPointer (0), srcBuf.getReadPointer (srcR), n);
        const float inG = juce::Decibels::decibelsToGain (pInGain->load());   // record input GAIN
        const float pk = inG * juce::jmax (srcBuf.getMagnitude (0, 0, n), srcBuf.getMagnitude (srcR, 0, n));
        inLevelHold = juce::jmax (pk, inLevelHold * 0.93f);
        uiInLevel = inLevelHold;

        const bool recParam = pRec->load() > 0.5f;
        const bool quant = pRecQuant->load() > 0.5f;
        int state = uiRecState.load();
        if (state == 4 && recFinalized.exchange (false)) state = 0;
        if (recParam && ! recParamWas && state == 0)
        {
            recPos = 0;
            recFifo.reset();
            recDropped = 0;
            recDeck = (int) pRecTarget->load();
            recBpm = ctx.bpm;
            recSampleRate = sr;
            recQuantised = quant;
            if (quant) { recStartBeat = std::ceil (ctx.beatPos / 4.0 - 1e-6) * 4.0; state = 1; }
            else state = 2;
        }
        if (! recParam && recParamWas && (state == 1 || state == 2))
        {
            if (state == 1) state = 0;
            else if (quant) { recStopBeat = std::ceil (ctx.beatPos / 4.0 + 1e-9) * 4.0; state = 3; }
            else state = 4;
        }
        recParamWas = recParam;

        if (state == 1 || state == 2 || state == 3)
        {
            // find the slice of this block that belongs to the take
            int i0 = 0, i1 = n;
            if (state == 1)
            {
                i0 = n;
                for (int i = 0; i < n; ++i) if (ctx.beatPos + i * ctx.beatsPerSample >= recStartBeat) { i0 = i; state = 2; break; }
            }
            if (state == 3)
                for (int i = i0; i < n; ++i) if (ctx.beatPos + i * ctx.beatsPerSample >= recStopBeat) { i1 = i; state = 4; break; }
            const int cnt = i1 - i0;
            if (cnt > 0)
            {
                if (recFifo.getFreeSpace() >= cnt)
                {
                    int s1, n1, s2, n2;
                    recFifo.prepareToWrite (cnt, s1, n1, s2, n2);
                    for (int c = 0; c < 2; ++c)
                    {
                        const int sc = c == 0 ? 0 : srcR;
                        if (n1 > 0) recRing.copyFrom (c, s1, srcBuf.getReadPointer (sc, i0), n1, inG);
                        if (n2 > 0) recRing.copyFrom (c, s2, srcBuf.getReadPointer (sc, i0 + n1), n2, inG);
                    }
                    recFifo.finishedWrite (n1 + n2);
                }
                else recDropped += cnt;   // disk writer fell 20 s behind
                recPos += cnt;
            }
        }
        uiRecState = state;
        uiRecSeconds = (double) recPos / sr;
    }

    // ---- Take (multitrack): master + armed decks (after their inserts and mute/solo), bar-synced like REC ----
    {
        const bool takeParam = pTake->load() > 0.5f;
        const bool quant = pRecQuant->load() > 0.5f;
        int state = uiTakeState.load();
        if (state == 4 && takeFinalized.exchange (false)) state = 0;
        if (takeParam && ! takeParamWas && state == 0)
        {
            int mask = pTakeMaster->load() > 0.5f ? 1 : 0;
            for (int i = 0; i < Params::numDecks; ++i) if (pArm[i]->load() > 0.5f) mask |= 1 << (i + 1);
            if (mask == 0) mask = 1;   // nothing armed: record the master
            takeMask = mask;
            takePos = 0;
            takeFifo.reset();
            takeSampleRate = sr;
            if (quant) { takeStartBeat = std::ceil (ctx.beatPos / 4.0 - 1e-6) * 4.0; state = 1; }
            else state = 2;
        }
        if (! takeParam && takeParamWas && (state == 1 || state == 2))
        {
            if (state == 1) state = 0;
            else if (quant) { takeStopBeat = std::ceil (ctx.beatPos / 4.0 + 1e-9) * 4.0; state = 3; }
            else state = 4;
        }
        takeParamWas = takeParam;
        if (state == 1 || state == 2 || state == 3)
        {
            int i0 = 0, i1 = n;
            if (state == 1)
            {
                i0 = n;
                for (int i = 0; i < n; ++i) if (ctx.beatPos + i * ctx.beatsPerSample >= takeStartBeat) { i0 = i; state = 2; break; }
            }
            if (state == 3)
                for (int i = i0; i < n; ++i) if (ctx.beatPos + i * ctx.beatsPerSample >= takeStopBeat) { i1 = i; state = 4; break; }
            const int cnt = i1 - i0;
            if (cnt > 0 && takeFifo.getFreeSpace() >= cnt)
            {
                int s1, n1, s2, n2;
                takeFifo.prepareToWrite (cnt, s1, n1, s2, n2);
                for (int k = 0; k < takeStreams; ++k)
                {
                    const auto& src = k == 0 ? buffer : deckBufs[(size_t) (k - 1)];
                    for (int c = 0; c < 2; ++c)
                    {
                        const int sc = juce::jmin (c, src.getNumChannels() - 1);
                        if (n1 > 0) takeRing.copyFrom (2 * k + c, s1, src, sc, i0, n1);
                        if (n2 > 0) takeRing.copyFrom (2 * k + c, s2, src, sc, i0 + n1, n2);
                    }
                }
                takeFifo.finishedWrite (n1 + n2);
            }
            if (cnt > 0) takePos += cnt;
        }
        uiTakeState = state;
        uiTakeSeconds = (double) takePos / sr;
    }

    // ---- Virtual output ----
    externalIO.pushOutput (buffer.getReadPointer (0), buffer.getReadPointer (juce::jmin (1, buffer.getNumChannels() - 1)), n);

    // ---- Bank preview: only in your speakers ----
    {
        if (const juce::SpinLock::ScopedTryLockType sl (bankPrevLock); sl.isLocked() && bankPrevNew.load())
        {
            bankPrevNew.store (false);
            std::swap (bankPrevAudio, bankPrev);   // the old buffer is freed on the message thread
            bankPrevPos = 0.0;
            bankPrevStep = bankPrevRateNew / sr;
            if (bankPrevAudio != nullptr && bankPrevAudio->getNumSamples() == 0) bankPrevAudio = nullptr;
        }
        if (auto* pv = bankPrevAudio.get())
        {
            float* L = buffer.getWritePointer (0);
            float* R = buffer.getWritePointer (juce::jmin (1, buffer.getNumChannels() - 1));
            const int len = pv->getNumSamples(), pc = pv->getNumChannels();
            const float* a = pv->getReadPointer (0);
            const float* b = pv->getReadPointer (juce::jmin (1, pc - 1));
            for (int i = 0; i < n && bankPrevPos < len - 1; ++i)
            {
                const int k = (int) bankPrevPos; const float f = (float) (bankPrevPos - k);
                L[i] += a[k] + (a[k + 1] - a[k]) * f;
                if (R != L) R[i] += b[k] + (b[k + 1] - b[k]) * f;
                bankPrevPos += bankPrevStep;
            }
            uiBankPreview.store (bankPrevPos >= len - 1 ? -1.f : (float) (bankPrevPos / len));
        }
    }

    // ---- Metronome (CLICK): only in your speakers, after recording and the virtual out ----
    {
        const int sig = juce::jlimit (0, 6, (int) apvts.getRawParameterValue ("timeSig")->load());
        const double unit = Params::timeSigUnitBeats[sig];
        const bool on = apvts.getRawParameterValue ("metro")->load() > 0.5f;
        float* L = buffer.getWritePointer (0);
        float* R = buffer.getWritePointer (juce::jmin (1, buffer.getNumChannels() - 1));
        const float clickDecay = (float) std::exp (-1.0 / (0.0008 * sr));
        for (int i = 0; i < n; ++i)
        {
            const long long u = (long long) std::floor ((uiBeat.load() + i * (uiBpm.load() / 60.0 / sr)) / unit + 1.0e-9);
            if (u != metroLast)
            {
                metroLast = u;
                if (on)
                {
                    // a clock: TOCK on the first beat of the bar (lower, woodier body), TICK on the others (small and dry)
                    const bool accent = (((u % Params::timeSigUnits[sig]) + Params::timeSigUnits[sig]) % Params::timeSigUnits[sig]) == 0;
                    static constexpr double tockF[3] { 1180.0, 1910.0, 3050.0 }, tickF[3] { 2350.0, 3720.0, 5480.0 };
                    static constexpr double tockT[3] { 0.026, 0.016, 0.009 }, tickT[3] { 0.014, 0.009, 0.006 };
                    static constexpr float  modeG[3] { 1.0f, 0.55f, 0.3f };
                    for (int k = 0; k < 3; ++k)
                    {
                        const double f = juce::jmin (accent ? tockF[k] : tickF[k], sr * 0.45);
                        const double rr = std::exp (-1.0 / ((accent ? tockT[k] : tickT[k]) * sr));
                        metroA1[k] = (float) (2.0 * rr * std::cos (juce::MathConstants<double>::twoPi * f / sr));
                        metroA2[k] = (float) (-rr * rr);
                        metroG[k] = modeG[k] * (float) (1.0 - rr);   // keeps each mode's loudness about the same at any rate
                    }
                    metroClick = accent ? 1.0f : 0.75f;
                }
            }
            // the strike: about 1 ms of soft noise
            float ex = 0.f;
            if (metroClick > 1.0e-4f)
            {
                metroNoise = metroNoise * 1664525u + 1013904223u;
                const float w = (float) (metroNoise >> 8) / 8388608.f - 1.f;
                metroLp += 0.5f * (w - metroLp);
                ex = metroLp * metroClick;
                metroClick *= clickDecay;
            }
            float x = 0.f;
            for (int k = 0; k < 3; ++k)
            {
                const float y = metroA1[k] * metroY1[k] + metroA2[k] * metroY2[k] + ex * metroG[k];
                metroY2[k] = metroY1[k]; metroY1[k] = y;
                x += y;
            }
            x = juce::jlimit (-1.f, 1.f, x * 14.f);
            if (std::abs (x) < 1.0e-7f) x = 0.f;
            if (x != 0.f)
            {
                L[i] += x;
                if (R != L) R[i] += x;
            }
        }
    }
}

//==============================================================================
// the app's home folder (Music/SIIIIQ). SIIQ_HOME moves it (the tests use a scratch folder, never yours)
static juce::File siiqHome()
{
    if (const auto t = juce::SystemStats::getEnvironmentVariable ("SIIQ_HOME", {}); t.isNotEmpty()) return juce::File (t);
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("SIIIIQ");
}

juce::File MeltdeckProcessor::getRecordingsFolder() const
{
    return siiqHome().getChildFile ("Recordings");
}

void MeltdeckProcessor::timerCallback()
{
    // The standalone app ships with "mute audio input" on; Meltdeck never passes input straight through, so it's safe to open it
    unmuteStandaloneInput();
    autoBreakDown();
    for (int d = 0; d < Params::numDecks; ++d) syncLoopTakes (d);
    if (stemCleanTicks-- <= 0) { stemCleanTicks = 20 * 600; cleanStems(); }
}

void MeltdeckProcessor::cleanStems (bool all)
{
    auto st = stemClean;
    if (st->running.exchange (true)) return;
    const auto keep = stemSeparator->activeDir();   // never pull files out from under a running separation
    juce::Thread::launch ([all, keep, st]
    {
        st->lastDeleted = all ? StemSeparator::deleteAllStems (keep) : StemSeparator::cleanupExpired (keep);
        st->running = false;
    });
}

bool MeltdeckProcessor::isStandaloneInputMuted() const
{
   #if JucePlugin_Build_Standalone
    if (wrapperType == wrapperType_Standalone)
        if (auto* h = juce::StandalonePluginHolder::getInstance())
            return (bool) h->getMuteInputValue().getValue();
   #endif
    return false;
}

void MeltdeckProcessor::unmuteStandaloneInput()
{
   #if JucePlugin_Build_Standalone
    if (isStandaloneInputMuted())
        if (auto* h = juce::StandalonePluginHolder::getInstance())
            h->getMuteInputValue().setValue (false);
   #endif
}

void MeltdeckProcessor::finishRecording (const juce::File& f, juce::int64 samples)
{
    const int deck = recDeck.load();
    if (samples < 64) f.deleteFile();
    else if (loadFile (deck, f))
    {
        lastRecordedFile = f.getFullPathName();
        if (auto* prm = apvts.getParameter (Params::d (deck, "sbpm")))
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) recBpm.load()));
        if (recQuantised.load())  // bar-synced takes are perfect loops that start on a downbeat
            if (auto* w = apvts.getParameter (Params::d (deck, "wrap"))) w->setValueNotifyingHost (1.f);
        decks[(size_t) deck]->gridAnchor.store (0.0);

        // Compressed copy (MP3 / AAC at 320 kbps) encoded in the background; the WAV stays as the lossless master
        const int fmt = (int) pRecFormat->load();
        if (fmt > 0)
        {
            const bool aac = fmt == 2;
            auto dest = f.withFileExtension (aac ? "m4a" : "mp3");
            TrackInfo tags;
            tags.title = "Deck " + juce::String (deck + 1) + " take " + juce::Time::getCurrentTime().formatted ("%H:%M:%S");
            tags.artist = "SIIIIQ";
            encodeState = 1;
            auto alive = aliveFlag;
            juce::Thread::launch ([this, alive, f, dest, tags, aac]
            {
                const bool ok = encodeCompressed (f, dest, 320, tags, aac);
                if (alive->load()) encodeState = ok ? 2 : 3;
            });
        }
    }
    if (auto* prm = apvts.getParameter ("rec")) prm->setValueNotifyingHost (0.f);
    recFinalized = true;   // audio thread may now start a new take
}

void MeltdeckProcessor::finishTake (const juce::File& folder, const juce::Array<juce::File>& files)
{
    lastTakeFolder = folder;
    lastTakeFiles.clear();
    for (auto& f : files) lastTakeFiles.add (f.getFileName());
    // compressed copies too, in the chosen format (the WAVs stay as the lossless masters)
    const int fmt = (int) pRecFormat->load();
    if (fmt > 0 && ! files.isEmpty())
    {
        const bool aac = fmt == 2;
        encodeState = 1;
        auto alive = aliveFlag;
        const auto stamp = folder.getFileName();
        juce::Thread::launch ([this, alive, files, aac, stamp]
        {
            bool ok = true;
            for (auto& f : files)
            {
                TrackInfo tags;
                tags.title = f.getFileNameWithoutExtension() + " (" + stamp + ")";
                tags.artist = "SIIIIQ";
                ok = encodeCompressed (f, f.withFileExtension (aac ? "m4a" : "mp3"), 320, tags, aac) && ok;
                if (! alive->load()) return;
            }
            encodeState = ok ? 2 : 3;
        });
    }
    if (auto* prm = apvts.getParameter ("take")) prm->setValueNotifyingHost (0.f);
    takeFinalized = true;
}

//==============================================================================
static double estimateBpm (double seconds)
{
    if (seconds <= 0.1) return 120.0;
    double best = 120.0, bestScore = 1e9;
    for (int beats = 1; beats <= 512; beats *= 2)
    {
        const double bpm = beats * 60.0 / seconds;
        if (bpm < 70.0 || bpm > 180.0) continue;
        const double score = std::abs (bpm - 120.0);
        if (score < bestScore) { bestScore = score; best = bpm; }
    }
    return juce::jlimit (40.0, 240.0, best);
}

bool MeltdeckProcessor::loadFile (int deck, const juce::File& f)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (f));
    if (reader == nullptr) return false;
    const auto maxLen = (juce::int64) (reader->sampleRate * 600.0);
    const int len = (int) juce::jmin (reader->lengthInSamples, maxLen);
    if (len < 16) return false;

    auto s = std::make_shared<SampleData>();
    s->buffer.setSize (2, len);
    reader->read (&s->buffer, 0, len, 0, true, true);
    if (reader->numChannels == 1) s->buffer.copyFrom (1, 0, s->buffer, 0, 0, len);
    s->sampleRate = reader->sampleRate;
    s->file = f;
    s->name = f.getFileName();
    s->info = readTrackInfo (f);
    s->computePeaks();
    s->detectBeats();   // real tempo + downbeat, so the deck's grid sits on the music

    decks[(size_t) deck]->setSample (s);
    const bool tracked = s->detectedBpm > 0.0 && s->beatConfidence > 0.02f;
    if (auto* prm = apvts.getParameter (Params::d (deck, "sbpm")))
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) (tracked ? s->detectedBpm : estimateBpm (len / reader->sampleRate))));
    decks[(size_t) deck]->gridAnchor.store (tracked ? s->detectedAnchor : 0.0);
    // every new track follows the master tempo (switch SYNC off on the deck to free it)
    if (auto* sy = apvts.getParameter (Params::d (deck, "sync"))) sy->setValueNotifyingHost (1.f);
    // Short samples loop; full tracks play once and stop instead of restarting from the top
    if (auto* w = apvts.getParameter (Params::d (deck, "wrap")))
        w->setValueNotifyingHost (len / reader->sampleRate <= 30.0 ? 1.f : 0.f);
    // Like a DJ app: separate every track as it loads (natively, from the playhead), or reuse cached stems
    if (StemSeparator::isCached (f) || (StemSeparator::getAutoStems() && StemSeparator::nativeAvailable())) requestStems (deck);
    return true;
}

void MeltdeckProcessor::requestStems (int deck)
{
    stemSeparator->request (deck, decks[(size_t) deck]->getSampleForGui());
}

void MeltdeckProcessor::unloadDeck (int deck) { decks[(size_t) deck]->setSample (nullptr); }

namespace
{
// performance switches and the transport are not undo steps (they are played, not edited)
bool undoSkips (const juce::String& id)
{
    for (auto* k : { "loop", "repeat", "stutter", "chop", "glitch", "tdist", "seqRec", "take", "rec" })
        if (id == k || id.endsWith ("_" + juce::String (k))) return true;
    return false;
}
bool sameSnap (const MeltdeckProcessor::UndoSnap& a, const MeltdeckProcessor::UndoSnap& b)
{
    return a.params == b.params && a.pat == b.pat && a.vel == b.vel && a.sub == b.sub && a.semis == b.semis && a.kitVals == b.kitVals;
}
}

MeltdeckProcessor::UndoSnap MeltdeckProcessor::captureUndo() const
{
    UndoSnap u;
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
            u.params.push_back (undoSkips (rp->getParameterID()) ? -1.f : rp->getValue());
    const size_t per = (size_t) bd::numPats * bd::numRows * bd::maxSteps;
    u.pat.resize (per * Params::numDecks); u.vel.resize (per * Params::numDecks); u.sub.resize (per * Params::numDecks); u.semis.resize (per * Params::numDecks);
    size_t i = 0;
    for (auto& k : kits)
    {
        for (int p = 0; p < bd::numPats; ++p)
            for (int r = 0; r < bd::numRows; ++r)
                for (int st = 0; st < bd::maxSteps; ++st, ++i) { u.pat[i] = k.pat[p][r][st].load (std::memory_order_relaxed); u.vel[i] = k.vel[p][r][st].load (std::memory_order_relaxed); u.sub[i] = k.split[p][r][st].load (std::memory_order_relaxed); u.semis[i] = k.semis[p][r][st].load (std::memory_order_relaxed); }
        for (int p = 0; p < bd::numPats; ++p) { u.kitVals.push_back ((float) k.lenIdx[p].load()); u.kitVals.push_back ((float) k.reps[p].load()); }
        u.kitVals.push_back (k.chain.load() ? 1.f : 0.f);
        u.kitVals.push_back (k.swing.load());
        for (auto& q : k.rs)
            for (float v : { q.vol.load(), q.pitch.load(), q.attack.load(), q.sustain.load(), q.low.load(), q.mid.load(), q.high.load(),
                             q.rev.load(), q.revSize.load(), q.dly.load(), q.dlyTime.load(), q.drive.load(), q.crush.load(), q.filt.load(),
                             q.chop.load(), q.glitch.load(), q.mute.load() ? 1.f : 0.f, q.solo.load() ? 1.f : 0.f, q.backward.load() ? 1.f : 0.f,
                             (float) q.sel.load(), q.swing.load() ? 1.f : 0.f, (float) q.duckSrc.load(), q.duckAmt.load(), q.duckRel.load(),
                             q.duckAtk.load(), q.duckHold.load(), q.duckKnee.load(), (float) q.bandRange.load(), (float) q.bus.load() })
                u.kitVals.push_back (v);
    }
    return u;
}

void MeltdeckProcessor::startRankPreview (int deck, int row)
{
    deck = juce::jlimit (0, Params::numDecks - 1, deck);
    auto buf = std::make_shared<juce::AudioBuffer<float>>();
    kits[(size_t) deck].renderOffline (1 << row, kits[(size_t) deck].editPat.load(), uiBpm.load(), sr > 0 ? sr : 44100.0, *buf);
    {
        const juce::SpinLock::ScopedLockType sl (rankPrevLock);
        rankPrev[(size_t) deck] = buf;   // picked up by the audio thread
        rankPrevNew[deck].store (true);
    }
    uiRankPreview[deck].store (row);
}

void MeltdeckProcessor::previewBankFile (const juce::File& f)
{
    auto buf = std::make_shared<juce::AudioBuffer<float>>();   // empty = stop
    double rate = 44100.0;
    if (f.existsAsFile())
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); r != nullptr && r->lengthInSamples < (juce::int64) (r->sampleRate * 120))
        {
            buf->setSize ((int) juce::jmax (1u, r->numChannels), (int) r->lengthInSamples + 1);
            buf->clear();
            r->read (buf.get(), 0, (int) r->lengthInSamples, 0, true, true);
            rate = r->sampleRate;
        }
    }
    const juce::SpinLock::ScopedLockType sl (bankPrevLock);
    bankPrev = buf;
    bankPrevRateNew = rate;
    bankPrevNew.store (true);
    uiBankPreview.store (buf->getNumSamples() > 0 ? 0.f : -1.f);
}

void MeltdeckProcessor::stopRankPreview (int deck)
{
    deck = juce::jlimit (0, Params::numDecks - 1, deck);
    {
        const juce::SpinLock::ScopedLockType sl (rankPrevLock);
        rankPrev[(size_t) deck] = std::make_shared<juce::AudioBuffer<float>>();   // empty = stop
        rankPrevNew[deck].store (true);
    }
    uiRankPreview[deck].store (-1);
}

void MeltdeckProcessor::updateComputerCapture()
{
    const bool want = (int) pRecSource->load() == 3;
    if (want && ! systemAudio.isRunning()) systemAudio.start (getSampleRate() > 0 ? getSampleRate() : 48000.0);
    else if (! want && systemAudio.isRunning()) systemAudio.stop();
}

void MeltdeckProcessor::applyUndo (const UndoSnap& u)
{
    size_t pi = 0;
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            if (pi < u.params.size() && u.params[pi] >= 0.f && std::abs (rp->getValue() - u.params[pi]) > 1.0e-6f) rp->setValueNotifyingHost (u.params[pi]);
            ++pi;
        }
    size_t i = 0, kv = 0;
    for (auto& k : kits)
    {
        for (int p = 0; p < bd::numPats; ++p)
            for (int r = 0; r < bd::numRows; ++r)
                for (int st = 0; st < bd::maxSteps; ++st, ++i)
                    if (i < u.pat.size()) { k.pat[p][r][st].store (u.pat[i]); k.vel[p][r][st].store (u.vel[i]); if (i < u.sub.size()) k.split[p][r][st].store (u.sub[i]); if (i < u.semis.size()) k.semis[p][r][st].store (u.semis[i]); }
        if (kv + 2 * bd::numPats + 2 + bd::numRows * 29 > u.kitVals.size()) break;
        for (int p = 0; p < bd::numPats; ++p) { k.lenIdx[p].store ((int) u.kitVals[kv++]); k.reps[p].store ((int) u.kitVals[kv++]); }
        k.chain.store (u.kitVals[kv++] > 0.5f);
        k.swing.store (u.kitVals[kv++]);
        for (auto& q : k.rs)
        {
            for (auto* a : { &q.vol, &q.pitch, &q.attack, &q.sustain, &q.low, &q.mid, &q.high, &q.rev, &q.revSize, &q.dly, &q.dlyTime,
                             &q.drive, &q.crush, &q.filt, &q.chop, &q.glitch })
                a->store (u.kitVals[kv++]);
            q.mute.store (u.kitVals[kv++] > 0.5f); q.solo.store (u.kitVals[kv++] > 0.5f); q.backward.store (u.kitVals[kv++] > 0.5f);
            q.sel.store ((int) u.kitVals[kv++]);
            q.swing.store (u.kitVals[kv++] > 0.5f);
            q.duckSrc.store ((int) u.kitVals[kv++]); q.duckAmt.store (u.kitVals[kv++]); q.duckRel.store (u.kitVals[kv++]);
            q.duckAtk.store (u.kitVals[kv++]); q.duckHold.store (u.kitVals[kv++]); q.duckKnee.store (u.kitVals[kv++]);
            q.bandRange.store ((int) u.kitVals[kv++]);
            q.bus.store ((int) u.kitVals[kv++]);
        }
    }
}

void MeltdeckProcessor::undoTick()
{
    auto now = captureUndo();
    const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (! undoReady) { undoCurrent = now; undoLast = now; undoReady = true; return; }
    if (! sameSnap (now, undoLast)) { undoLast = std::move (now); undoPendingChange = ! sameSnap (undoLast, undoCurrent); undoChangedAt = t; return; }
    // settled for 0.6 s: the change is one undo step
    if (undoPendingChange && t - undoChangedAt > 0.6)
    {
        undoStack.push_back (std::move (undoCurrent));
        if (undoStack.size() > 80) undoStack.erase (undoStack.begin());
        undoCurrent = undoLast;
        redoStack.clear();
        undoPendingChange = false;
    }
}

bool MeltdeckProcessor::undo()
{
    if (! undoReady) return false;
    // a change still settling counts as the newest step
    auto now = captureUndo();
    if (! sameSnap (now, undoCurrent)) { undoStack.push_back (std::move (undoCurrent)); undoCurrent = std::move (now); redoStack.clear(); }
    undoPendingChange = false;
    if (undoStack.empty()) return false;
    redoStack.push_back (std::move (undoCurrent));
    undoCurrent = std::move (undoStack.back());
    undoStack.pop_back();
    applyUndo (undoCurrent);
    undoLast = undoCurrent;
    return true;
}

bool MeltdeckProcessor::redo()
{
    if (! undoReady || redoStack.empty()) return false;
    undoStack.push_back (std::move (undoCurrent));
    undoCurrent = std::move (redoStack.back());
    redoStack.pop_back();
    applyUndo (undoCurrent);
    undoLast = undoCurrent;
    undoPendingChange = false;
    return true;
}

bool MeltdeckProcessor::duplicateDeck (int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= Params::numDecks || to >= Params::numDecks) return false;
    auto s = decks[(size_t) from]->getSampleForGui();
    if (s == nullptr) return false;
    backup ("before duplicate deck " + juce::String (from + 1) + " to " + juce::String (to + 1));
    if (! loadFile (to, s->file)) return false;
    // the deck's own settings, except where it is routed (that stays the target deck's)
    const auto pa = Params::d (from, ""), pb = Params::d (to, "");
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm); rp != nullptr && rp->getParameterID().startsWith (pa))
        {
            const auto suffix = rp->getParameterID().substring (pa.length());
            if (suffix == "route" || suffix == "arm") continue;
            if (auto* dst = apvts.getParameter (pb + suffix)) dst->setValueNotifyingHost (rp->getValue());
        }
    auto& a = *decks[(size_t) from]; auto& b = *decks[(size_t) to];
    for (int c = 0; c < Params::numCues; ++c) b.cues[c].store (a.cues[c].load());
    b.gridAnchor.store (a.gridAnchor.load());
    b.startPoint.store (a.startPoint.load());
    for (int k = 0; k < Params::maxSlices; ++k) b.sliceAt[k].store (a.sliceAt[k].load());
    b.sliceManual.store (a.sliceManual.load());
    // the kit: same patterns and rows; the new deck's kit is cut again from the same file and keeps them
    kits[(size_t) to].copySettingsFrom (kits[(size_t) from]);
    restoredKitFile[to] = s->file.getFullPathName();
    return true;
}

void MeltdeckProcessor::setExternalIOEnabled (bool shouldEnable)
{
    extWanted = shouldEnable;
    if (shouldEnable) { externalIO.enable (sr, pendingExtState.get()); pendingExtState.reset(); }
    else externalIO.disable();
}

//==============================================================================
// every slice of a kit as the analysis cut it (before SLICE EDIT): "row~start,len,level,hz,name;..." rows split by "|"
juce::String MeltdeckProcessor::hitsToString (const bd::KitData& k)
{
    juce::StringArray rows;
    for (int r = 0; r < bd::numRows; ++r)
    {
        juce::StringArray hs;
        for (auto& h : k.rows[r])
            hs.add (juce::String (h.cutStart >= 0.0 ? h.cutStart : h.start, 1) + "," + juce::String (h.cutLen >= 0.0 ? h.cutLen : h.len, 1) + ","
                    + juce::String (h.level, 5) + "," + juce::String (h.hz, 2) + "," + juce::URL::addEscapeChars (h.name, true));
        rows.add (hs.joinIntoString (";"));
    }
    return rows.joinIntoString ("|");
}

bool MeltdeckProcessor::hitsFromString (const juce::String& v, bd::KitData& k)
{
    auto rows = juce::StringArray::fromTokens (v, "|", {});
    if (rows.size() != bd::numRows || k.src == nullptr) return false;
    std::vector<bd::Hit> out[bd::numRows];
    for (int r = 0; r < bd::numRows; ++r)
    {
        const double n = (double) k.bufferFor (r).getNumSamples();
        for (auto& it : juce::StringArray::fromTokens (rows[r], ";", {}))
        {
            auto f = juce::StringArray::fromTokens (it, ",", {});
            if (f.size() < 5) continue;
            bd::Hit h;
            h.start = f[0].getDoubleValue(); h.len = f[1].getDoubleValue();
            h.level = (float) f[2].getDoubleValue(); h.hz = (float) f[3].getDoubleValue();
            h.name = juce::URL::removeEscapeChars (f[4]);
            if (h.start < 0.0 || h.len <= 0.0 || h.start >= n) return false;   // not this audio (a slice may ring past the end)
            out[r].push_back (h);
        }
    }
    for (int r = 0; r < bd::numRows; ++r) k.rows[r] = std::move (out[r]);
    return true;
}

void MeltdeckProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    // the kits' slices go with the session: reopened, every slice is where it was (not cut again, maybe a little elsewhere)
    for (int i = 0; i < Params::numDecks; ++i)
    {
        auto k = kits[(size_t) i].getKitForGui();
        auto s = decks[(size_t) i]->getSampleForGui();
        if (k != nullptr && k->src != nullptr && s != nullptr && k->src->file == s->file
            && (k->fromStems || ! s->hasStems || s->stemProgress.load() >= 0.999f))
            apvts.state.setProperty ("kitHits" + juce::String (i), s->file.getFullPathName() + "#" + hitsToString (*k), nullptr);
    }
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());

    auto* decksXml = xml->createNewChildElement ("Decks");
    for (int i = 0; i < Params::numDecks; ++i)
    {
        auto* dx = decksXml->createNewChildElement ("Deck");
        if (auto s = decks[(size_t) i]->getSampleForGui()) dx->setAttribute ("file", s->file.getFullPathName());
        juce::StringArray cs;
        for (auto& c : decks[(size_t) i]->cues) cs.add (juce::String (c.load()));
        dx->setAttribute ("cues", cs.joinIntoString (","));
        dx->setAttribute ("grid", decks[(size_t) i]->gridAnchor.load());
        dx->setAttribute ("start", decks[(size_t) i]->startPoint.load());
        {
            // moved slices (empty = slices come from Slice By)
            juce::StringArray ms;
            for (int k = 0; k < decks[(size_t) i]->sliceManual.load(); ++k) ms.add (juce::String (decks[(size_t) i]->sliceAt[k].load(), 1));
            dx->setAttribute ("slices", ms.joinIntoString (","));
        }
        // sequencer: slice lane as "step:slice" pairs, FX lanes as lit step lists ("1.4.9|...|...")
        auto& dk = *decks[(size_t) i];
        juce::StringArray sl, lanes;
        for (int st = 0; st < Params::maxSeqSteps; ++st)
            if (const int v = dk.seqSlice[st].load(); v > 0) sl.add (juce::String (st) + ":" + juce::String (v));
        for (int ln = 0; ln < Params::numLanes; ++ln)
        {
            juce::StringArray lit;
            for (int st = 0; st < Params::maxSeqSteps; ++st) if (dk.seqLit[ln][st].load() != 0) lit.add (juce::String (st));
            lanes.add (lit.joinIntoString ("."));
        }
        dx->setAttribute ("seqSlices", sl.joinIntoString (","));
        dx->setAttribute ("seqLanes", lanes.joinIntoString ("|"));
        // breakdown kit (v2): 4 patterns as "step:hit:vel" per row, lengths, chain, pads, row chains, and the file it belongs to
        auto& kit = kits[(size_t) i];
        // while a restored kit is being broken down again, its patterns are already back in memory: save them too
        // (else an autosave in those seconds would write the session without its kit)
        const juce::String kitSrc = kit.sourceFile.isNotEmpty() ? kit.sourceFile : restoredKitFile[i];
        if (kitSrc.isNotEmpty())
        {
            dx->setAttribute ("kitV", 5);
            dx->setAttribute ("kitBands", (int) kit.bands.load());
            for (int p = 0; p < bd::numPats; ++p)
            {
                juce::StringArray kp;
                for (int r = 0; r < bd::numRows; ++r)
                {
                    juce::StringArray st;
                    for (int k = 0; k < bd::maxSteps; ++k)
                        if (const int v = kit.hitAt (p, r, k); v > 0)
                            st.add (juce::String (k) + ":" + juce::String (v) + ":" + juce::String (kit.rawAt (p, r, k)) + (kit.semisAt (p, r, k) != 0 ? (kit.splitAt (p, r, k) ? ":1:" : ":0:") + juce::String (kit.semisAt (p, r, k)) : juce::String (kit.splitAt (p, r, k) ? ":1" : "")));   // :split:semitones
                    kp.add (st.joinIntoString ("."));
                }
                dx->setAttribute ("kitPat" + juce::String (p), kp.joinIntoString ("|"));
            }
            juce::StringArray lens, reps, pads, kr;
            for (int p = 0; p < bd::numPats; ++p) { lens.add (juce::String (kit.lenIdx[p].load())); reps.add (juce::String (kit.reps[p].load())); }
            for (int pd = 0; pd < bd::numPadSlots; ++pd)
                pads.add (juce::String (kit.padRow[pd].load()) + ":" + juce::String (kit.padHit[pd].load()) + ":" + juce::String (kit.padMidi[pd].load()));
            for (int r = 0; r < bd::numRows; ++r)
            {
                auto& q = kit.rs[r];
                kr.add (juce::StringArray { juce::String (q.vol.load()), juce::String (q.pitch.load()), juce::String (q.attack.load()),
                                            juce::String (q.sustain.load()), juce::String (q.low.load()), juce::String (q.mid.load()),
                                            juce::String (q.high.load()), juce::String ((int) q.mute.load()), juce::String ((int) q.solo.load()),
                                            juce::String (q.sel.load()), juce::String (q.rev.load()), juce::String (q.revSize.load()),
                                            juce::String (q.dly.load()), juce::String (q.dlyTime.load()), juce::String (q.drive.load()),
                                            juce::String (q.crush.load()), juce::String (q.filt.load()), juce::String ((int) q.backward.load()),
                                            juce::String (q.chop.load()), juce::String (q.glitch.load()), juce::String ((int) q.swing.load()), juce::String (q.duckSrc.load()),
                                            juce::String (q.duckAmt.load()), juce::String (q.duckRel.load()),
                                            juce::String (q.duckAtk.load()), juce::String (q.duckHold.load()), juce::String (q.duckKnee.load()), juce::String (q.bandRange.load()),
                                            juce::String (q.bus.load()) }.joinIntoString (","));
            }
            {
                // single slices sent to their own KIT bus: rank:slice:bus
                juce::StringArray hb;
                for (int r = 0; r < bd::numRows; ++r)
                    for (int h = 0; h < bd::maxHits; ++h)
                        if (const int b = kit.hitBus[r][h].load(); b >= 0) hb.add (juce::String (r) + ":" + juce::String (h) + ":" + juce::String (b));
                dx->setAttribute ("kitHitBus", hb.joinIntoString (","));
            }
            dx->setAttribute ("kitLens", lens.joinIntoString (","));
            dx->setAttribute ("kitReps", reps.joinIntoString (","));
            dx->setAttribute ("kitChain", (int) kit.chain.load());
            dx->setAttribute ("kitCueQ", kit.cueQ.load());
            dx->setAttribute ("kitSwing", (double) kit.swing.load());
            dx->setAttribute ("kitSwingGrid", kit.swingGrid.load());
            dx->setAttribute ("kitEdit", kit.editPat.load());
            dx->setAttribute ("kitMusic", juce::String (kit.playG[1].load()) + "," + juce::String (kit.editG[1].load()));   // MUSIC's own pattern
            dx->setAttribute ("kitPads", pads.joinIntoString (","));
            dx->setAttribute ("kitPadOpts", juce::String ((int) kit.noteRepeat.load()) + "," + juce::String (kit.nrRate.load()) + ","
                                              + juce::String ((int) kit.fullLevel.load()));
            dx->setAttribute ("kitPadLen", kit.padLen.load());
            dx->setAttribute ("kitPadBank", kit.padBank.load());
            dx->setAttribute ("kitSliceSrc", kit.sliceSrc.load());
            {
                juce::StringArray bn;
                for (auto& n : kit.bankName) bn.add (n.removeCharacters ("|"));
                dx->setAttribute ("kitBankNames", bn.joinIntoString ("|"));
            }
            dx->setAttribute ("kitFile", kitSrc);
            dx->setAttribute ("kitRows", kr.joinIntoString ("|"));
        }
    }

    {
        juce::StringArray fm;
        for (auto& m : fxSeqMask) fm.add (juce::String ((int) m.load()));
        xml->createNewChildElement ("FxSeq")->setAttribute ("masks", fm.joinIntoString (","));
    }
    auto* mm = xml->createNewChildElement ("MidiMap");
    for (int k = 0; k < 16 * 128; ++k)
    {
        if (int t = ccMap[(size_t) k].load(); t >= 0)
        { auto* e = mm->createNewChildElement ("CC"); e->setAttribute ("key", k); e->setAttribute ("target", describeTarget (t)); e->setAttribute ("t", t); }
        if (int t = noteMap[(size_t) k].load(); t >= 0)
        { auto* e = mm->createNewChildElement ("Note"); e->setAttribute ("key", k); e->setAttribute ("target", describeTarget (t)); e->setAttribute ("t", t); }
    }

    auto* ext = xml->createNewChildElement ("ExternalIO");
    ext->setAttribute ("enabled", externalIO.isEnabled());
    if (externalIO.isEnabled())
        if (auto dev = externalIO.createStateXml()) ext->addChildElement (dev.release());

    copyXmlToBinary (*xml, dest);
}

void MeltdeckProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml == nullptr) return;

    std::unique_ptr<juce::XmlElement> decksXml, mm, ext;
    if (auto* e = xml->getChildByName ("Decks")) { decksXml = std::make_unique<juce::XmlElement> (*e); xml->removeChildElement (e, true); }
    if (auto* e = xml->getChildByName ("MidiMap")) { mm = std::make_unique<juce::XmlElement> (*e); xml->removeChildElement (e, true); }
    if (auto* e = xml->getChildByName ("ExternalIO")) { ext = std::make_unique<juce::XmlElement> (*e); xml->removeChildElement (e, true); }
    if (auto* e = xml->getChildByName ("FxSeq"))
    {
        juce::StringArray fm; fm.addTokens (e->getStringAttribute ("masks"), ",", {});
        for (int f = 0; f < juce::jmin (fm.size(), Params::numFx); ++f) fxSeqMask[f].store ((uint32_t) fm[f].getIntValue());
        xml->removeChildElement (e, true);
    }

    if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
    rackSyncFromState();
    migrateOldFx();
    if (! apvts.state.getChildWithName ("MACROS").isValid()) for (int d = 0; d < Params::numDecks; ++d) macroDefaults (d);   // (an older session)
    else macroMigrate();
    macroResync();
    for (int i = 0; i < Params::numDecks; ++i)
        duckRowMask[i].store ((uint32_t) (int) apvts.state.getProperty ("duckRows" + juce::String (i), 0));

    // Open clean: the playhead effects are performance switches, so a session never reopens with one held on
    // (Loop / Repeat / Stutter / Chop / Glitch / Time). The standalone app also opens with the FX rack units off;
    // in a DAW the rack comes back as the project saved it.
    {
        auto off = [this] (const juce::String& id) { if (auto* prm = apvts.getParameter (id)) prm->setValueNotifyingHost (0.f); };
        for (int i = 0; i < Params::numDecks; ++i)
            for (auto id : { "loop", "repeat", "stutter", "chop", "glitch", "tdist", "seq", "seqRec" }) off (Params::d (i, id));
        if (wrapperType == wrapperType_Standalone)
            for (auto id : { "pd_on", "ds_on", "gt_on", "ml_on", "fz_on", "pp_on", "rv_on" }) off (id);
    }

    // Restore samples + cues (keep the saved sample BPM rather than re-estimating)
    if (decksXml != nullptr)
    {
        int i = 0;
        for (auto* dx : decksXml->getChildIterator())
        {
            if (i >= Params::numDecks) break;
            auto* sbpm = apvts.getParameter (Params::d (i, "sbpm"));
            const float savedBpm = sbpm->getValue();
            auto* wrapP = apvts.getParameter (Params::d (i, "wrap"));
            const float savedWrap = wrapP->getValue();
            {
                auto& dk = *decks[(size_t) i];
                dk.clearSeq (true, true);
                if (dx->hasAttribute ("seqLanes"))
                {
                    juce::StringArray lanes; lanes.addTokens (dx->getStringAttribute ("seqLanes"), "|", {});
                    for (int ln = 0; ln < juce::jmin (lanes.size(), (int) Params::numLanes); ++ln)
                    {
                        juce::StringArray lit; lit.addTokens (lanes[ln], ".", {});
                        for (auto& t : lit) if (t.isNotEmpty()) dk.seqLit[ln][juce::jlimit (0, Params::maxSeqSteps - 1, t.getIntValue())].store (1);
                    }
                    juce::StringArray sl; sl.addTokens (dx->getStringAttribute ("seqSlices"), ",", {});
                    for (auto& t : sl)
                        if (t.contains (":"))
                            dk.seqSlice[juce::jlimit (0, Params::maxSeqSteps - 1, t.upToFirstOccurrenceOf (":", false, false).getIntValue())]
                                .store ((int8_t) juce::jlimit (0, Params::maxSlices, t.fromFirstOccurrenceOf (":", false, false).getIntValue()));
                }
                else
                {
                    // older sessions: one 16-step bit mask per lane
                    juce::StringArray ms; ms.addTokens (dx->getStringAttribute ("seq"), ",", {});
                    for (int ln = 0; ln < juce::jmin (ms.size(), (int) Params::numLanes); ++ln)
                        for (int st = 0; st < 16; ++st) dk.seqLit[ln][st].store ((uint8_t) ((((uint32_t) ms[ln].getIntValue()) >> st) & 1u));
                }
            }
            {
                auto& kit = kits[(size_t) i];
                kit.clearPattern (-2);
                restoredKitFile[i] = dx->getStringAttribute ("kitFile");
                savedCut[i] = apvts.state.getProperty (kitCutKey (i)).toString();
                savedHits[i] = apvts.state.getProperty ("kitHits" + juce::String (i)).toString();
                oldCutFile[i] = savedCut[i].isEmpty() ? restoredKitFile[i] : juce::String();
                kit.bands.store (dx->getIntAttribute ("kitBands", 1) != 0);
                const int ver = dx->getIntAttribute ("kitV");
                const bool v2 = ver >= 2;
                auto rowOf = [ver] (int r)
                {
                    if (ver >= 5) return r;
                    if (ver == 4) return r < 15 ? bd::rowMapV4[r] : -1;
                    if (ver == 3) return r < 14 ? bd::rowMapV3[r] : -1;
                    if (ver == 2) return r < 13 ? bd::rowMapV2[r] : -1;
                    return r < 10 ? bd::rowMapV1[r] : -1;
                };
                auto readPat = [&] (int p, const juce::String& text)
                {
                    juce::StringArray kp; kp.addTokens (text, "|", {});
                    for (int r0 = 0; r0 < kp.size(); ++r0)
                    {
                        const int r = rowOf (r0);
                        if (r < 0 || r >= bd::numRows) continue;
                        juce::StringArray st; st.addTokens (kp[r0], ".", {});
                        for (auto& t : st)
                        {
                            juce::StringArray f; f.addTokens (t, ":", {});
                            if (f.size() < 2) continue;
                            const int sk = juce::jlimit (0, bd::maxSteps - 1, f[0].getIntValue());
                            kit.setStep (p, r, sk, f[1].getIntValue(), f.size() > 2 ? f[2].getIntValue() : bd::defVel);
                            kit.setSplit (p, r, sk, f.size() > 3 && f[3].getIntValue() != 0 && f[1].getIntValue() > 0);
                            kit.setSemis (p, r, sk, f.size() > 4 && f[1].getIntValue() > 0 ? f[4].getIntValue() : 0);
                        }
                    }
                };
                if (v2) for (int p = 0; p < bd::numPats; ++p) readPat (p, dx->getStringAttribute ("kitPat" + juce::String (p)));
                else readPat (0, dx->getStringAttribute ("kitPat"));
                {
                    juce::StringArray lens, reps, pads, opts;
                    lens.addTokens (dx->getStringAttribute ("kitLens"), ",", {});
                    reps.addTokens (dx->getStringAttribute ("kitReps"), ",", {});
                    pads.addTokens (dx->getStringAttribute ("kitPads"), ",", {});
                    opts.addTokens (dx->getStringAttribute ("kitPadOpts"), ",", {});
                    for (int p = 0; p < bd::numPats; ++p)
                    {
                        kit.lenIdx[p].store (p < lens.size() ? juce::jlimit (0, 5, lens[p].getIntValue()) : juce::jlimit (0, 5, (int) pKitLen[i]->load()));
                        kit.reps[p].store (p < reps.size() ? juce::jlimit (0, 16, reps[p].getIntValue()) : 1);
                    }
                    for (int pd = 0; pd < juce::jmin (pads.size(), (int) bd::numPadSlots); ++pd)
                    {
                        juce::StringArray f; f.addTokens (pads[pd], ":", {});
                        if (f.size() < 3) continue;
                        const int pr = rowOf (f[0].getIntValue());
                        if (pr >= 0) kit.padRow[pd].store (pr);
                        kit.padHit[pd].store (f[1].getIntValue());
                        kit.padMidi[pd].store (f[2].getIntValue());
                    }
                    kit.padLen.store (juce::jlimit (0, bd::numPadLens - 1, dx->getIntAttribute ("kitPadLen", 0)));
                    kit.padBank.store (juce::jlimit (0, bd::numPadBanks - 1, dx->getIntAttribute ("kitPadBank", 0)));
                    kit.sliceSrc.store (juce::jlimit (-1, 4, dx->getIntAttribute ("kitSliceSrc", -1)));
                    {
                        juce::StringArray bn; bn.addTokens (dx->getStringAttribute ("kitBankNames"), "|", {});
                        for (int b = 0; b < bd::numPadBanks; ++b) kit.bankName[b] = b < bn.size() ? bn[b] : juce::String();
                    }
                    if (opts.size() >= 3) { kit.noteRepeat.store (false);   // NOTE REPEAT is now SLICE LEN
                                             kit.nrRate.store (juce::jlimit (0, 3, opts[1].getIntValue())); kit.fullLevel.store (opts[2].getIntValue() != 0); }
                    kit.chain.store (dx->getIntAttribute ("kitChain") != 0);
                    kit.cueQ.store (juce::jlimit (0, bd::KitPlayer::numCueQ - 1, dx->getIntAttribute ("kitCueQ", 0)));
                    kit.swing.store (juce::jlimit (0.5f, 0.75f, (float) dx->getDoubleAttribute ("kitSwing", 0.62)));
                    kit.swingGrid.store (juce::jlimit (0, 1, dx->getIntAttribute ("kitSwingGrid", 0)));
                    const int ep = juce::jlimit (0, bd::numPats - 1, dx->getIntAttribute ("kitEdit"));
                    kit.editPat.store (ep);
                    for (int g = 0; g < bd::numGroups; ++g) { kit.playG[g].store (ep); kit.editG[g].store (ep); kit.cuedG[g].store (-1); }
                    if (auto ms = dx->getStringAttribute ("kitMusic"); ms.isNotEmpty())
                    {
                        kit.playG[1].store (juce::jlimit (0, bd::numPats - 1, ms.upToFirstOccurrenceOf (",", false, false).getIntValue()));
                        kit.editG[1].store (juce::jlimit (0, bd::numPats - 1, ms.fromFirstOccurrenceOf (",", false, false).getIntValue()));
                    }
                }
                juce::StringArray kr;
                kr.addTokens (dx->getStringAttribute ("kitRows"), "|", {});
                for (int r0 = 0; r0 < kr.size(); ++r0)
                {
                    const int r = rowOf (r0);
                    juce::StringArray v; v.addTokens (kr[r0], ",", {});
                    if (r < 0 || r >= bd::numRows || v.size() < 10) continue;
                    auto& q = kit.rs[r];
                    q.vol = v[0].getFloatValue(); q.pitch = v[1].getFloatValue(); q.attack = v[2].getFloatValue();
                    {
                        // v3: 0..1 tail. v2: 0 = one shot, 1..7 = 1/16 .. 4 bars. v1: a tail shaper (-> as cut)
                        const float sv = v[3].getFloatValue();
                        if (ver >= 3) q.sustain = juce::jlimit (0.f, 1.f, sv);
                        else if (ver == 2 && sv >= 0.5f) q.sustain = bd::susNatural + (1.f - bd::susNatural) * juce::jlimit (0.f, 1.f, (std::round (sv) - 1.f) / 6.f + 0.001f);
                        else q.sustain = bd::susNatural;
                    }
                    q.low = v[4].getFloatValue(); q.mid = v[5].getFloatValue(); q.high = v[6].getFloatValue();
                    q.mute = v[7].getIntValue() != 0; q.solo = v[8].getIntValue() != 0; q.sel = v[9].getIntValue();
                    if (v.size() >= 17)
                    {
                        q.rev = v[10].getFloatValue(); q.revSize = v[11].getFloatValue(); q.dly = v[12].getFloatValue(); q.dlyTime = v[13].getFloatValue();
                        q.drive = v[14].getFloatValue(); q.crush = v[15].getFloatValue(); q.filt = v[16].getFloatValue();
                    }
                    q.backward = v.size() >= 18 && v[17].getIntValue() != 0;
                    q.chop = v.size() >= 20 ? juce::jlimit (0.f, 1.f, v[18].getFloatValue()) : 0.f;
                    q.glitch = v.size() >= 20 ? juce::jlimit (0.f, 1.f, v[19].getFloatValue()) : 0.f;
                    q.swing = v.size() >= 21 && v[20].getIntValue() != 0;
                    q.duckSrc = v.size() >= 24 ? juce::jlimit (-1, bd::numRows - 1, v[21].getIntValue() < 0 ? -1 : rowOf (v[21].getIntValue())) : -1;
                    if (q.duckSrc.load() == r) q.duckSrc = -1;
                    q.duckAmt = v.size() >= 24 ? juce::jlimit (0.f, 1.f, v[22].getFloatValue()) : 0.7f;
                    q.duckRel = v.size() >= 24 ? juce::jlimit (0.f, 1.f, v[23].getFloatValue()) : 0.35f;
                    q.duckAtk = v.size() >= 27 ? juce::jlimit (0.f, 1.f, v[24].getFloatValue()) : 0.16f;
                    q.duckHold = v.size() >= 27 ? juce::jlimit (0.f, 1.f, v[25].getFloatValue()) : 0.f;
                    q.duckKnee = v.size() >= 27 ? juce::jlimit (0.f, 1.f, v[26].getFloatValue()) : 0.f;
                    q.bandRange = v.size() >= 28 ? juce::jlimit (bd::bandRangeMin, bd::bandRangeMax, v[27].getIntValue()) : 0;
                    q.bus = v.size() >= 29 ? juce::jlimit (0, bd::KitPlayer::numKitBuses, v[28].getIntValue()) : 0;
                }
                for (auto& rr : kit.hitBus) for (auto& h : rr) h.store (-1);
                juce::StringArray hb; hb.addTokens (dx->getStringAttribute ("kitHitBus"), ",", {});
                for (auto& t : hb)
                {
                    juce::StringArray f; f.addTokens (t, ":", {});
                    if (f.size() == 3 && f[0].getIntValue() >= 0 && f[0].getIntValue() < bd::numRows && f[1].getIntValue() >= 0 && f[1].getIntValue() < bd::maxHits)
                        kit.hitBus[f[0].getIntValue()][f[1].getIntValue()].store ((int8_t) juce::jlimit (0, bd::KitPlayer::numKitBuses, f[2].getIntValue()));
                }
            }
            juce::File f (dx->getStringAttribute ("file"));
            if (f.existsAsFile() && loadFile (i, f))
            {
                sbpm->setValueNotifyingHost (savedBpm);
                wrapP->setValueNotifyingHost (savedWrap);
                juce::StringArray cs; cs.addTokens (dx->getStringAttribute ("cues"), ",", {});
                for (int c = 0; c < juce::jmin (cs.size(), Params::numCues); ++c)
                    decks[(size_t) i]->setCuePosition (c, cs[c].getDoubleValue());
                decks[(size_t) i]->gridAnchor.store (dx->getDoubleAttribute ("grid", 0.0));
                decks[(size_t) i]->startPoint.store (dx->getDoubleAttribute ("start", -1.0));
                juce::StringArray ms; ms.addTokens (dx->getStringAttribute ("slices"), ",", {});
                const int nm = juce::jmin (ms.size(), Params::maxSlices);
                for (int k = 0; k < nm; ++k) decks[(size_t) i]->sliceAt[k].store (ms[k].getDoubleValue());
                decks[(size_t) i]->sliceManual.store (nm);
            }
            ++i;
        }
    }

    if (mm != nullptr)
    {
        clearAllMappings();
        for (auto* e : mm->getChildIterator())
        {
            const int k = e->getIntAttribute ("key", -1), t = e->getIntAttribute ("t", -1);
            if (k < 0 || k >= 16 * 128 || t < 0) continue;
            (e->hasTagName ("CC") ? ccMap : noteMap)[(size_t) k].store (t);
        }
    }

    if (ext != nullptr && ext->getBoolAttribute ("enabled"))
    {
        if (auto* dev = ext->getFirstChildElement()) pendingExtState = std::make_unique<juce::XmlElement> (*dev);
        externalIO.disable();
        setExternalIOEnabled (true);
    }
}

//==============================================================================
void MeltdeckProcessor::duckUnder (int src, juce::AudioBuffer<float>& b, const juce::AudioBuffer<float>& key, int n)
{
    auto& ds = duckSt[(size_t) src];
    const float amt = apvts.getRawParameterValue (Params::d (src, "duck"))->load();
    if (amt < 0.001f) { for (auto& g : ds.gr) g = 1.f; uiDuckDb[src].store (0.f); return; }
    // a sidechain compressor per band: threshold -36 dB, ratio up to 8:1, up to 24 dB of reduction (more in the lows)
    auto pv = [&] (const char* id) { return apvts.getRawParameterValue (Params::d (src, id))->load(); };
    const float atk = (float) (1.0 - std::exp (-1.0 / (pv ("dkAtk") * 0.001 * sr))), rel = (float) (1.0 - std::exp (-1.0 / (pv ("dkRel") * 0.001 * sr)));
    const int holdN = (int) (pv ("dkHold") * 0.001 * sr);
    const float knee = pv ("dkKnee");
    const float gs = (float) (1.0 - std::exp (-1.0 / (0.003 * sr)));
    const float ratio = 1.f + 7.f * amt, maxDb = 24.f * amt, weight[3] { 1.f, 0.85f, 0.6f };
    float* L = b.getWritePointer (0); float* R = b.getWritePointer (1);
    const float* kL = key.getReadPointer (0); const float* kR = key.getReadPointer (1);
    float minG = 1.f;
    for (int i = 0; i < n; ++i)
    {
        const float k = 0.5f * (kL[i] + kR[i]);
        const float kb[3] { ds.lpK.process (k, 0), 0.f, ds.hpK.process (k, 1) };
        const float kmid = k - kb[0] - kb[2];
        const float kv[3] { std::abs (kb[0]), std::abs (kmid), std::abs (kb[2]) };
        const float lo[2] { ds.lpS.process (L[i], 0), ds.lpS.process (R[i], 1) };
        const float hi[2] { ds.hpS.process (L[i], 0), ds.hpS.process (R[i], 1) };
        const float mid[2] { L[i] - lo[0] - hi[0], R[i] - lo[1] - hi[1] };
        for (int bnd = 0; bnd < 3; ++bnd)
        {
            // HOLD: after the key falls, the dip stays this long before the release starts
            if (kv[bnd] > ds.envK[bnd]) { ds.envK[bnd] += (kv[bnd] - ds.envK[bnd]) * atk; ds.hold[bnd] = holdN; }
            else if (ds.hold[bnd] > 0) --ds.hold[bnd];
            else ds.envK[bnd] += (kv[bnd] - ds.envK[bnd]) * rel;
            const float db = juce::Decibels::gainToDecibels (ds.envK[bnd], -100.f);
            // KNEE (dB): a soft knee eases into the ratio around the -36 dB threshold
            const float over = db + 36.f;
            float o = over > 0.f ? over : 0.f;
            if (knee > 0.01f && 2.f * std::abs (over) <= knee) o = (over + knee * 0.5f) * (over + knee * 0.5f) / (2.f * knee);
            const float red = juce::jmin (maxDb, o * (1.f - 1.f / ratio)) * weight[bnd];
            const float target = juce::Decibels::decibelsToGain (-red);
            ds.gr[bnd] += (target - ds.gr[bnd]) * gs;
            minG = juce::jmin (minG, ds.gr[bnd]);
        }
        L[i] = lo[0] * ds.gr[0] + mid[0] * ds.gr[1] + hi[0] * ds.gr[2];
        R[i] = lo[1] * ds.gr[0] + mid[1] * ds.gr[1] + hi[1] * ds.gr[2];
    }
    uiDuckDb[src].store (juce::Decibels::gainToDecibels (minG, -60.f));
}

void MeltdeckProcessor::setDuckRows (int deck, uint32_t mask)
{
    mask &= (1u << bd::numRows) - 1u;
    duckRowMask[deck].store (mask);
    apvts.state.setProperty ("duckRows" + juce::String (deck), (int) mask, nullptr);
}

int MeltdeckProcessor::routeOf (int deck) const
{
    const int r = (int) pRoute[deck]->load() - 1;
    if (r < 0 || r == deck || r >= Params::numDecks) return -1;
    // follow the chain: if it comes back to this deck it's a loop, so this deck goes to master
    int j = r;
    for (int k = 0; k < Params::numDecks; ++k)
    {
        const int nx = (int) pRoute[j]->load() - 1;
        if (nx < 0 || nx >= Params::numDecks || nx == j) return r;
        if (nx == deck) return -1;
        j = nx;
    }
    return -1;
}

int MeltdeckProcessor::kitSteps (int deck) const
{
    auto& k = kits[(size_t) deck];
    return k.patSteps (k.editPat.load());
}

// Breakdown runs by itself: when a track is loaded (from the mix), and again once its stems are finished.
// Patterns you've edited stay as long as it's the same file.
void MeltdeckProcessor::autoBreakDown()
{
    for (int d = 0; d < Params::numDecks; ++d)
    {
        auto s = decks[(size_t) d]->getSampleForGui();
        auto& kit = kits[(size_t) d];
        if (s == nullptr || s == kit.analysedFrom || kit.uiState.load() == 1) continue;
        if (s->hasStems && s->stemProgress.load() < 0.999f && kit.getKitForGui() != nullptr) continue;   // wait for the stems
        breakDown (d, true);
    }
}

void MeltdeckProcessor::breakDown (int deck, bool asSaved)
{
    auto s = decks[(size_t) deck]->getSampleForGui();
    auto& kit = kits[(size_t) deck];
    if (s == nullptr) return;
    kit.analysedFrom = s;
    kit.uiState.store (1);
    const auto grid = decks[(size_t) deck]->gridFor (*s);
    const int source = kit.sliceSrc.load();
    // the session's kit for this file was cut with (or without) the stems / the full-range bass stems: cut it the same way again,
    // or the slices land elsewhere (the pattern's notes and the slice edits would point at other sounds)
    int kitStems = -1; bool mixOnly = false; int version = bd::cutVersion;
    if (asSaved)
    {
        auto f = juce::StringArray::fromTokens (savedCut[deck], "|", {});
        if (f.size() >= 3 && f[0] == s->file.getFullPathName())
        {
            mixOnly = f[1].getIntValue() == 0;
            kitStems = f[2].getIntValue() != 0 ? 1 : 0;
            version = f.size() >= 4 ? f[3].getIntValue() : 1;
        }
        else if (oldCutFile[deck] == s->file.getFullPathName()) version = 1;   // an older session: cut as it was then
    }
    else { savedCut[deck].clear(); savedHits[deck].clear(); oldCutFile[deck].clear(); }   // RESCAN: a new cut, from what is there now
    juce::String hitsBack;
    if (asSaved && savedHits[deck].upToFirstOccurrenceOf ("#", false, false) == s->file.getFullPathName())
        hitsBack = savedHits[deck].fromFirstOccurrenceOf ("#", false, false);
    else if (asSaved)
        if (auto cur = kit.getKitForGui(); cur != nullptr && cur->src != nullptr && cur->src->file == s->file)
        {
            // cut again by itself (the stems came): you have notes or slice edits on this cut, so every slice stays where it is
            bool used = false;
            for (int q = 0; q < bd::numPats && ! used; ++q) used = kit.patternHasNotes (q);
            for (int r = 0; r < bd::numRows && ! used; ++r) for (auto& h : cur->rows[r]) used |= h.edited();
            if (used) hitsBack = hitsToString (*cur);
        }
    std::weak_ptr<std::atomic<bool>> alive = aliveFlag;
    juce::Thread::launch ([this, deck, s, grid, alive, source, kitStems, mixOnly, hitsBack, version]
    {
        auto result = bd::analyse (s, grid, source, kitStems, mixOnly, version);
        if (result != nullptr) result->cutVersion = version;
        // a reopened session: its slices exactly as they were (once the stems it was cut from are here)
        if (result != nullptr && hitsBack.isNotEmpty() && (result->fromStems || ! s->hasStems || mixOnly))
            hitsFromString (hitsBack, *result);
        juce::MessageManager::callAsync ([this, deck, s, result, alive]
        {
            auto a = alive.lock();
            if (a == nullptr || ! a->load()) return;
            auto& k = kits[(size_t) deck];
            if (k.analysedFrom != s) return;   // a newer track is being analysed
            const bool sameFile = k.sourceFile == s->file.getFullPathName() && k.getKitForGui() != nullptr;
            bool anyPattern = false;
            for (int q = 0; q < bd::numPats && ! anyPattern; ++q) anyPattern = k.patternHasNotes (q);
            if (result != nullptr) applySliceEdits (deck, *result);   // moved slice starts, kept with the session
            if (result != nullptr && (result->fromStems || ! s->hasStems || s->stemProgress.load() >= 0.999f))   // (not the quick cut before the stems are ready)
                apvts.state.setProperty (kitCutKey (deck), s->file.getFullPathName() + "|" + juce::String (result->fromStems ? 1 : 0) + "|" + juce::String (result->usedKitStems ? 1 : 0) + "|" + juce::String (result->cutVersion), nullptr);
            k.setKit (result, sameFile || (restoredKitFile[deck] == s->file.getFullPathName() && anyPattern));
            restoredKitFile[deck].clear();
            k.sourceFile = s->file.getFullPathName();
            k.uiState.store (2);
        });
    });
}

void MeltdeckProcessor::rescanRank (int deck, int row)
{
    if (row < 0 || row >= bd::numRows) return;
    auto s = decks[(size_t) deck]->getSampleForGui();
    auto cur = kits[(size_t) deck].getKitForGui();
    if (s == nullptr || cur == nullptr || cur->src == nullptr || cur->src->file != s->file || rankScanBusy.load() >= 0) return;
    backup ("before rescan " + juce::String (bd::rowNames[row]));
    rankScanBusy.store (row);
    const auto grid = decks[(size_t) deck]->gridFor (*s);
    const int source = kits[(size_t) deck].sliceSrc.load(), kitStems = cur->usedKitStems ? 1 : 0;
    const bool mixOnly = ! cur->fromStems;
    std::weak_ptr<std::atomic<bool>> alive = aliveFlag;
    juce::Thread::launch ([this, deck, row, s, grid, source, kitStems, mixOnly, alive]
    {
        auto fresh = bd::analyse (s, grid, source, kitStems, mixOnly, bd::cutVersion);
        juce::MessageManager::callAsync ([this, deck, row, s, fresh, alive]
        {
            auto a = alive.lock();
            if (a == nullptr || ! a->load()) return;
            rankScanBusy.store (-1);
            auto& k = kits[(size_t) deck];
            auto now = k.getKitForGui();
            if (fresh == nullptr || now == nullptr || now->src == nullptr || now->src->file != s->file) return;
            // the rank's old slice edits: kept in the session as unmatched (a later cut may match them again)
            saveSliceEdits (deck, *now);
            const auto v = apvts.state.getProperty (sliceEditsKey (deck)).toString();
            if (v.isNotEmpty())
                for (auto& it : juce::StringArray::fromTokens (v.fromFirstOccurrenceOf ("|", false, false), ";", {}))
                    if (it.upToFirstOccurrenceOf (":", false, false).getIntValue() == row && ! unmatchedEdits[deck].contains (it)) unmatchedEdits[deck].add (it);
            auto nk = std::make_shared<bd::KitData> (*now);
            nk->rows[row] = fresh->rows[row];
            k.setKit (nk, true);
            saveSliceEdits (deck, *nk);
        });
    });
}

juce::File MeltdeckProcessor::renderKitToFile (int deck, int rowMask, const juce::String& label)
{
    juce::AudioBuffer<float> buf;
    kits[(size_t) deck].renderOffline (rowMask, kits[(size_t) deck].editPat.load(), uiBpm.load(), sr, buf);
    auto dir = getRecordingsFolder().getChildFile ("Breakdown");
    dir.createDirectory();
    auto s = decks[(size_t) deck]->getSampleForGui();
    const auto base = (s != nullptr ? s->file.getFileNameWithoutExtension() : juce::String ("Deck " + juce::String (deck + 1)))
                    + " - " + label + " " + juce::String (juce::roundToInt (uiBpm.load())) + "bpm";
    auto f = dir.getChildFile (juce::File::createLegalFileName (base) + ".wav");
    f.deleteFile();
    if (auto os = f.createOutputStream())
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, 2, 24, {}, 0));
        if (w != nullptr)
        {
            os.release();
            w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
        }
    }
    return f;
}

bool MeltdeckProcessor::setSliceStart (int deck, int row, int hit, double pos)
{
    // the start moves, the end stays put (pos < 0 = back to the cut, length too)
    auto k = kits[(size_t) deck].getKitForGui();
    if (k == nullptr || row < 0 || row >= bd::numRows || hit < 0 || hit >= (int) k->rows[row].size()) return false;
    const auto& h = k->rows[row][(size_t) hit];
    if (pos < 0.0) return setSliceEdit (deck, row, hit, -1.0, -1.0, h.bandC, h.bandW);
    const double end = h.start + h.len;
    return setSliceEdit (deck, row, hit, pos, end - juce::jmin (pos, end - 0.005 * k->src->sampleRate), h.bandC, h.bandW);
}

bool MeltdeckProcessor::setSliceEdit (int deck, int row, int hit, double start, double len, float bandC, float bandW)
{
    auto& kp = kits[(size_t) deck];
    auto k = kp.getKitForGui();
    if (k == nullptr || row < 0 || row >= bd::numRows || hit < 0 || hit >= (int) k->rows[row].size()) return false;
    auto nk = std::make_shared<bd::KitData> (*k);   // the audio keeps the old one until the swap
    auto& h = nk->rows[row][(size_t) hit];
    const double sr = nk->src->sampleRate, srcLen = (double) nk->bufferFor (row).getNumSamples();
    const double cut = h.cutStart >= 0.0 ? h.cutStart : h.start, cutLen = h.cutLen >= 0.0 ? h.cutLen : h.len;
    if (start < 0.0) start = cut;
    if (len <= 0.0) len = cutLen;
    const double minLen = 0.005 * sr;
    start = juce::jlimit (0.0, juce::jmax (0.0, srcLen - minLen), start);
    len = juce::jlimit (minLen, juce::jmax (minLen, srcLen - start), len);
    h.start = start; h.len = len;
    h.cutStart = std::abs (start - cut) < 0.5 ? -1.0 : cut;
    h.cutLen = std::abs (len - cutLen) < 0.5 ? -1.0 : cutLen;
    h.bandC = bandC > 0.f ? juce::jlimit (20.f, 18000.f, bandC) : 0.f;
    h.bandW = juce::jlimit (0.05f, 6.f, bandW);
    if (h.takes.on()) { h.takes.starts[0] = h.start; h.takes.len = h.len; }   // take 1 follows the slice's start / length
    if (h.mixed() || h.takes.on()) nk->buildMix (h);   // the mix window follows the new start / length
    kp.setKit (nk, true);
    saveSliceEdits (deck, *nk);
    return true;
}

bool MeltdeckProcessor::setSliceStems (int deck, int row, int hit, const float* gains)
{
    auto& kp = kits[(size_t) deck];
    auto k = kp.getKitForGui();
    if (k == nullptr || row < 0 || row >= bd::numRows || hit < 0 || hit >= (int) k->rows[row].size()) return false;
    if (gains != nullptr && ! k->canMix()) return false;
    auto nk = std::make_shared<bd::KitData> (*k);   // the audio keeps the old one until the swap
    auto& h = nk->rows[row][(size_t) hit];
    for (int i = 0; i < bd::KitData::numMixStems; ++i) h.stemMix[i] = gains != nullptr ? juce::jlimit (0.f, 2.f, gains[i]) : -1.f;
    if (gains == nullptr && h.takes.on()) nk->defaultMix (row, h.stemMix);   // takes keep levels: the rank's own stems
    nk->buildMix (h);
    kp.setKit (nk, true);
    saveSliceEdits (deck, *nk);
    return true;
}

bool MeltdeckProcessor::setSliceTakes (int deck, int row, int hit, const bd::Takes* t)
{
    auto& kp = kits[(size_t) deck];
    auto k = kp.getKitForGui();
    if (k == nullptr || row < 0 || row >= bd::numRows || hit < 0 || hit >= (int) k->rows[row].size()) return false;
    if (t != nullptr && (! t->on() || ! k->canMix())) return false;
    auto nk = std::make_shared<bd::KitData> (*k);   // the audio keeps the old one until the swap
    auto& h = nk->rows[row][(size_t) hit];
    if (t != nullptr)
    {
        const bool was = h.takes.on();
        h.takes = *t;
        if (h.takes.starts.size() > (size_t) bd::Takes::maxTakes) h.takes.starts.resize ((size_t) bd::Takes::maxTakes);
        h.takes.setCells (h.takes.cells);
        if (! was) { h.cutStart = h.cutStart >= 0.0 ? h.cutStart : h.start; h.cutLen = h.cutLen >= 0.0 ? h.cutLen : h.len; }
        if (! h.mixed()) nk->defaultMix (row, h.stemMix);   // the lanes play at the STEMS levels
    }
    else if (h.takes.on())
    {
        // takes off: the slice is its first take again (start / length as take 1)
        h.takes = {};
    }
    nk->buildMix (h);
    kp.setKit (nk, true);
    saveSliceEdits (deck, *nk);
    return true;
}

bool MeltdeckProcessor::loopStemsReady (int deck) const
{
    auto s = decks[(size_t) deck]->getSampleForGui();
    return s != nullptr && s->hasStems && s->stemProgress.load() >= 0.999f && s->stems[0].getNumSamples() == s->length();
}

void MeltdeckProcessor::syncLoopTakes (int deck)
{
    auto s = decks[(size_t) deck]->getSampleForGui();
    const juce::Identifier key ("loopTakes" + juce::String (deck));
    const auto prop = apvts.state.getProperty (key).toString();
    auto& list = loopTakes[deck];
    if (s != loopTakesFor[deck].lock() || prop != loopTakesProp[deck])
    {
        loopTakesFor[deck] = s;
        loopTakesProp[deck] = prop;
        list.clear();
        loopTakesBuilt[deck] = false;
        // "<file>|<start>:<takes>;<start>:<takes>"
        if (s != nullptr && prop.isNotEmpty() && prop.upToLastOccurrenceOf ("|", false, false) == s->file.getFullPathName())
            for (const auto& it : juce::StringArray::fromTokens (prop.fromLastOccurrenceOf ("|", false, false), ";", ""))
            {
                LoopTakes lt;
                lt.start = it.upToFirstOccurrenceOf (":", false, false).getDoubleValue();
                if (bd::takesFromString (it.fromFirstOccurrenceOf (":", false, false), lt.takes) && lt.takes.on()) list.push_back (std::move (lt));
            }
    }
    if (loopTakesBuilt[deck] || s == nullptr || (! list.empty() && ! loopStemsReady (deck))) return;
    loopTakesBuilt[deck] = true;
    Deck::LoopComps comps;
    for (auto& lt : list)
    {
        auto c = std::make_shared<Deck::LoopComp>();
        auto& tk = lt.takes;
        tk.setCells (tk.cells);
        c->start = std::floor (lt.start); c->len = tk.len;
        const int N = juce::jmax (16, (int) std::ceil (tk.len)), xf = juce::jmax (8, (int) (0.003 * s->sampleRate)), nt = (int) tk.starts.size();
        const double cellLen = tk.len / juce::jmax (1, tk.cells);
        for (int k = 0; k < Params::numStems; ++k)
        {
            auto& out = c->stems[(size_t) k];
            out.setSize (2, N); out.clear();
            const auto& in = s->stems[(size_t) k];
            const int sn = in.getNumSamples();
            if (sn == 0) continue;
            auto takeOf = [&] (int cell) { const int x = tk.pick[k][(size_t) juce::jlimit (0, tk.cells - 1, cell)]; return x >= 0 && x < nt ? x : -1; };
            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = in.getReadPointer (juce::jmin (ch, in.getNumChannels() - 1));
                float* o = out.getWritePointer (ch);
                auto at = [&] (int t, int i) { if (t < 0) return 0.f; const juce::int64 p = (juce::int64) (t == 0 ? lt.start : tk.starts[(size_t) t]) + i; return p >= 0 && p < sn ? src[p] : 0.f; };
                for (int i = 0; i < N; ++i)
                {
                    const int cell = juce::jmin (tk.cells - 1, (int) (i / cellLen)), t = takeOf (cell), d = i - (int) (cell * cellLen);
                    float v = at (t, i);
                    if (cell > 0 && d < xf)   // 3 ms crossfade where a lane changes take
                        if (const int tp = takeOf (cell - 1); tp != t) { const float w = (float) d / (float) xf; v = at (tp, i) * (1.f - w) + v * w; }
                    o[i] = v;
                }
            }
        }
        comps.push_back (std::move (c));
    }
    decks[(size_t) deck]->setLoopComps (std::move (comps));
}

const MeltdeckProcessor::LoopTakes* MeltdeckProcessor::loopTakesAt (int deck, double start, double len)
{
    syncLoopTakes (deck);
    for (auto& lt : loopTakes[deck]) if (std::abs (lt.start - start) < 64.0 && std::abs (lt.takes.len - len) < 0.02 * len) return &lt;
    return nullptr;
}

bool MeltdeckProcessor::setLoopTakes (int deck, double start, double len, const bd::Takes* t)
{
    syncLoopTakes (deck);
    auto s = decks[(size_t) deck]->getSampleForGui();
    if (s == nullptr || len < 64.0 || (t != nullptr && (! t->on() || ! loopStemsReady (deck)))) return false;
    auto& list = loopTakes[deck];
    list.erase (std::remove_if (list.begin(), list.end(), [&] (const LoopTakes& lt) { return std::abs (lt.start - start) < 64.0 && std::abs (lt.takes.len - len) < 0.02 * len; }), list.end());
    if (t != nullptr)
    {
        LoopTakes lt { start, *t };
        if (lt.takes.starts.size() > (size_t) bd::Takes::maxTakes) lt.takes.starts.resize ((size_t) bd::Takes::maxTakes);
        lt.takes.len = len; lt.takes.starts[0] = start;
        if (list.size() >= 16) list.erase (list.begin());   // (the oldest goes)
        list.push_back (std::move (lt));
    }
    juce::StringArray items;
    for (auto& lt : list) items.add (juce::String (lt.start, 1) + ":" + bd::takesToString (lt.takes));
    loopTakesProp[deck] = items.isEmpty() ? juce::String() : s->file.getFullPathName() + "|" + items.joinIntoString (";");
    apvts.state.setProperty ("loopTakes" + juce::String (deck), loopTakesProp[deck], nullptr);
    loopTakesBuilt[deck] = false;
    syncLoopTakes (deck);
    return true;
}

bool MeltdeckProcessor::sliceToGrid (int deck, int row, int hit)
{
    auto k = kits[(size_t) deck].getKitForGui();
    auto& d = *decks[(size_t) deck];
    if (k == nullptr || row < 0 || row >= bd::numRows || hit < 0 || hit >= (int) k->rows[row].size() || d.getSampleForGui() != k->src) return false;
    const auto& h = k->rows[row][(size_t) hit];
    if (h.takes.on()) return false;   // (its cells already sit on the takes)
    const double q = sliceQuantStep();
    const double b0 = std::round (d.gridBeatAt (h.start) * q) / q;
    const double b1 = juce::jmax (b0 + 1.0 / q, std::round (d.gridBeatAt (h.start + h.len) * q) / q);
    const double a = juce::jmax (0.0, d.gridPosAt (b0)), e = juce::jmin ((double) k->src->length(), d.gridPosAt (b1));
    if (e - a < 64.0) return false;
    if (std::abs (a - h.start) < 1.0 && std::abs (e - h.start - h.len) < 1.0) return true;
    return setSliceEdit (deck, row, hit, a, e - a, h.bandC, h.bandW);
}

void MeltdeckProcessor::saveSliceEdits (int deck, const bd::KitData& kd)
{
    const auto* nk = &kd;
    // the session keeps it: "row:hit:cut:start:len:cutLen:bandC:bandW[:vox:drums:bass:music]" items for this file
    juce::StringArray items;
    for (int r = 0; r < bd::numRows; ++r)
        for (int i = 0; i < (int) nk->rows[r].size(); ++i)
            if (const auto& x = nk->rows[r][(size_t) i]; x.edited())
            {
                const double c0 = x.cutStart >= 0.0 ? x.cutStart : x.start;
                items.add (juce::String (r) + ":" + juce::String (i) + ":" + juce::String (c0, 1) + ":" + juce::String (x.start, 1) + ":" + juce::String (x.len, 1)
                           + ":" + juce::String (x.cutLen, 1) + ":" + juce::String (x.bandC, 1) + ":" + juce::String (x.bandW, 3)
                           + (x.mixed() || x.takes.on() ? ":" + juce::String (x.stemMix[0], 3) + ":" + juce::String (x.stemMix[1], 3) + ":" + juce::String (x.stemMix[2], 3) + ":" + juce::String (x.stemMix[3], 3) : juce::String())
                           + (x.takes.on() ? ":" + bd::takesToString (x.takes) : juce::String()));
            }
    // saved edits that no slice of this cut matched stay in the session (a later cut may match them again)
    for (auto& u : unmatchedEdits[deck])
        if (! items.contains (u)) items.add (u);
    apvts.state.setProperty (sliceEditsKey (deck), items.isEmpty() ? juce::String() : nk->src->file.getFullPathName() + "|" + items.joinIntoString (";"), nullptr);
}

void MeltdeckProcessor::applySliceEdits (int deck, bd::KitData& k) const
{
    const auto v = apvts.state.getProperty (sliceEditsKey (deck)).toString();
    unmatchedEdits[deck].clear();
    if (v.isEmpty() || k.src == nullptr || v.upToFirstOccurrenceOf ("|", false, false) != k.src->file.getFullPathName()) return;
    for (auto& it : juce::StringArray::fromTokens (v.fromFirstOccurrenceOf ("|", false, false), ";", {}))
    {
        auto f = juce::StringArray::fromTokens (it, ":", {});
        if (f.size() < 4) continue;
        const int r = f[0].getIntValue(), i = f[1].getIntValue();
        if (r < 0 || r >= bd::numRows || i < 0 || i >= (int) k.rows[r].size()) { unmatchedEdits[deck].add (it); continue; }
        auto& h = k.rows[r][(size_t) i];
        if (std::abs (h.start - f[2].getDoubleValue()) > 1.0) { unmatchedEdits[deck].add (it); continue; }   // a different breakdown (RESCAN, new grid): kept, not applied
        const double cut = h.start, cutLen = h.len, end = h.start + h.len;
        if (f.size() >= 8)
        {
            const double st = juce::jmax (0.0, f[3].getDoubleValue()), ln = juce::jmax (16.0, f[4].getDoubleValue());
            h.start = st; h.len = ln;
            h.cutStart = std::abs (st - cut) < 0.5 ? -1.0 : cut;
            h.cutLen = std::abs (ln - cutLen) < 0.5 ? -1.0 : cutLen;
            h.bandC = (float) f[6].getDoubleValue(); h.bandW = (float) juce::jlimit (0.05, 6.0, f[7].getDoubleValue());
            if (f.size() >= 12 && k.canMix())
            {
                if (f[8].getDoubleValue() >= 0.0)
                    for (int s2 = 0; s2 < bd::KitData::numMixStems; ++s2) h.stemMix[s2] = (float) juce::jlimit (0.0, 2.0, f[8 + s2].getDoubleValue());
                if (f.size() >= 13) bd::takesFromString (f[12], h.takes);
                k.buildMix (h);
            }
        }
        else
        {
            const double pos = juce::jlimit (0.0, end - 16.0, f[3].getDoubleValue());   // (older sessions: the start only)
            h.cutStart = cut; h.len = end - pos; h.start = pos;
        }
    }
}

juce::File MeltdeckProcessor::getSliceBankFolder() const
{
    if (const auto t = juce::SystemStats::getEnvironmentVariable ("SIIQ_BANK_DIR", {}); t.isNotEmpty()) return juce::File (t);   // (tests)
    return siiqHome().getChildFile ("Slice Bank");
}

juce::String MeltdeckProcessor::bankSongName (int deck) const
{
    auto s = decks[(size_t) deck]->getSampleForGui();
    if (s == nullptr) return "Deck " + juce::String (deck + 1);
    auto t = s->info.title.trim();
    if (t.isEmpty()) t = s->file.getFileNameWithoutExtension().trim();
    if (t.isEmpty()) t = s->name.trim();
    t = juce::File::createLegalFileName (t).trim();
    return t.isEmpty() ? "Untitled" : t;
}

juce::File MeltdeckProcessor::sliceBankFile (int deck, int row, int hit, bool favourite) const
{
    auto k = kits[(size_t) deck].getKitForGui();
    if (k == nullptr || row < 0 || row >= bd::numRows || hit < 0 || hit >= (int) k->rows[row].size()) return {};
    const auto cat = bd::rowTitle (row), song = bankSongName (deck);
    auto dir = getSliceBankFolder();
    if (favourite) dir = dir.getChildFile ("Favourites");
    const auto nm = song + " - " + cat + " " + juce::String (hit + 1).paddedLeft ('0', 2) + " [" + k->rows[row][(size_t) hit].name + "]";
    return dir.getChildFile (cat).getChildFile (song).getChildFile (juce::File::createLegalFileName (nm) + ".wav");
}

juce::File MeltdeckProcessor::saveSliceToBank (int deck, int row, int hit, bool favourite)
{
    auto k = kits[(size_t) deck].getKitForGui();
    if (k == nullptr) return {};
    juce::AudioBuffer<float> buf;
    if (! bd::renderSlice (*k, row, hit, kits[(size_t) deck].bands.load(), buf, kits[(size_t) deck].rs[row].bandRange.load())) return {};
    juce::File last;
    for (int pass = 0; pass < (favourite ? 2 : 1); ++pass)   // a favourite is in the bank too
    {
        auto f = sliceBankFile (deck, row, hit, pass == 1);
        if (! f.getParentDirectory().createDirectory()) return {};
        f.deleteFile();
        auto os = f.createOutputStream();
        if (os == nullptr) return {};
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), k->src->sampleRate, 2, 24, {}, 0));
        if (w == nullptr) return {};
        os.release();
        w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
        last = f;
    }
    return last;
}

int MeltdeckProcessor::saveRankToBank (int deck, int row)
{
    auto k = kits[(size_t) deck].getKitForGui();
    if (k == nullptr || row < 0 || row >= bd::numRows) return 0;
    int n = 0;
    for (int h = 0; h < (int) k->rows[row].size(); ++h) n += saveSliceToBank (deck, row, h, false) != juce::File() ? 1 : 0;
    return n;
}

void MeltdeckProcessor::restoreLastRecordings()
{
    // after a restart: the newest TAKE folder and the newest REC file in Recordings, so the drag-outs still work
    auto dir = getRecordingsFolder();
    if (! dir.isDirectory()) return;
    if (lastTakeFolder == juce::File())
    {
        juce::File best; juce::Time bt;
        for (auto& d : dir.findChildFiles (juce::File::findDirectories, false, "Take_*"))
            if (d.getChildFile ("Master.wav").existsAsFile() && d.getLastModificationTime() > bt) { best = d; bt = d.getLastModificationTime(); }
        if (best != juce::File())
        {
            lastTakeFolder = best;
            lastTakeFiles.clear();
            for (auto& f : best.findChildFiles (juce::File::findFiles, false, "*.wav")) lastTakeFiles.add (f.getFileName());
        }
    }
    if (lastRecordedFile.isEmpty())
    {
        juce::File best; juce::Time bt;
        for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "SIIIIQ_*.wav;STEMSIIQ_*.wav"))
            if (f.getLastModificationTime() > bt) { best = f; bt = f.getLastModificationTime(); }
        if (best != juce::File()) lastRecordedFile = best.getFullPathName();
    }
}

juce::File MeltdeckProcessor::lastTakeFile (int stream) const
{
    const juce::String want = stream == 0 ? "Master" : "Deck " + juce::String (stream);
    for (auto& name : lastTakeFiles)
    {
        auto f = lastTakeFolder.getChildFile (name);
        if (f.existsAsFile() && f.getFileNameWithoutExtension() == want) return f;
    }
    return {};
}

//==============================================================================
// Sessions
juce::File MeltdeckProcessor::sessionsFolder()
{
    return siiqHome().getChildFile ("Sessions");
}

namespace
{
juce::String lastSavedHash, lastBackupHash;
double lastBackupAt = 0.0;

// write through a temporary file and swap it in only when the copy reads back whole
bool writeSafely (const juce::XmlElement& xml, const juce::File& f)
{
    f.getParentDirectory().createDirectory();
    juce::TemporaryFile tf (f);
    if (! xml.writeTo (tf.getFile())) return false;
    auto check = juce::XmlDocument::parse (tf.getFile());
    if (check == nullptr || ! check->hasTagName (xml.getTagName())) return false;
    return tf.overwriteTargetFileWithTemporary();
}
}

juce::File MeltdeckProcessor::runningMarker() { return sessionsFolder().getChildFile (".running"); }
juce::File MeltdeckProcessor::backupsFolder() { return backupsRootOverride != juce::File() ? backupsRootOverride : sessionsFolder().getChildFile ("Backups"); }

bool MeltdeckProcessor::saveSession (const juce::File& f)
{
    juce::MemoryBlock mb;
    getStateInformation (mb);
    auto xml = getXmlFromBinary (mb.getData(), (int) mb.getSize());
    if (xml == nullptr) return false;
    if (! writeSafely (*xml, f)) return false;
    if (f == autosaveFile) lastSavedHash = juce::String (xml->toString().hashCode64());
    lastSaveTime = juce::Time::getCurrentTime();
    return true;
}

bool MeltdeckProcessor::loadSession (const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return false;
    autosave (true);
    backup ("before open");
    for (int d = 0; d < Params::numDecks; ++d) freshDeck (d);   // decks the session leaves empty stay empty
    juce::MemoryBlock mb;
    copyXmlToBinary (*xml, mb);
    setStateInformation (mb.getData(), (int) mb.getSize());
    autosaveFile = f;   // keep saving into the session you opened
    lastSavedHash.clear();
    return true;
}

bool MeltdeckProcessor::autosave (bool force)
{
    bool any = false;
    for (auto& d : decks) any |= d->getSampleForGui() != nullptr;
    if (! any) return false;   // nothing worth keeping yet
    juce::MemoryBlock mb;
    getStateInformation (mb);
    auto xml = getXmlFromBinary (mb.getData(), (int) mb.getSize());
    if (xml == nullptr) return false;
    const auto hash = juce::String (xml->toString().hashCode64());
    if (autosaveFile == juce::File())
        autosaveFile = sessionsFolder().getNonexistentChildFile ("Session " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M"), ".siiq", false);
    if (! force && hash == lastSavedHash && autosaveFile.existsAsFile()) return true;   // no change since the last save
    if (! writeSafely (*xml, autosaveFile)) return false;
    lastSavedHash = hash;
    lastSaveTime = juce::Time::getCurrentTime();
    return true;
}

bool MeltdeckProcessor::backup (const juce::String& why, bool rateLimited)
{
    bool any = false;
    for (auto& d : decks) any |= d->getSampleForGui() != nullptr;
    if (! any) return false;
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (rateLimited && lastBackupAt > 0.0 && now - lastBackupAt < 20.0) return false;
    juce::MemoryBlock mb;
    getStateInformation (mb);
    auto xml = getXmlFromBinary (mb.getData(), (int) mb.getSize());
    if (xml == nullptr) return false;
    const auto hash = juce::String (xml->toString().hashCode64());
    if (hash == lastBackupHash) return true;   // the newest backup is already this
    const auto name = autosaveFile != juce::File() ? autosaveFile.getFileNameWithoutExtension() : juce::String ("Unsaved");
    auto dir = backupsFolder().getChildFile (juce::File::createLegalFileName (name));
    auto f = dir.getNonexistentChildFile (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + " " + why, ".siiq", false);
    if (! writeSafely (*xml, f)) return false;
    lastBackupHash = hash;
    lastBackupAt = now;
    // keep the newest 40 of this session
    auto all = dir.findChildFiles (juce::File::findFiles, false, "*.siiq");
    std::sort (all.begin(), all.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    for (int i = 40; i < all.size(); ++i) all.getReference (i).deleteFile();
    return true;
}

bool MeltdeckProcessor::saveNow()
{
    if (autosaveFile == juce::File())
        autosaveFile = sessionsFolder().getNonexistentChildFile ("Session " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M"), ".siiq", false);
    return saveSession (autosaveFile);
}

void MeltdeckProcessor::freshDeck (int deck)
{
    unloadDeck (deck);
    kits[(size_t) deck].resetAll();
    restoredKitFile[deck].clear();
    savedCut[deck].clear();
    savedHits[deck].clear();
    oldCutFile[deck].clear();
    decks[(size_t) deck]->clearSeq (true, true);
    const auto prefix = Params::d (deck, "");
    for (auto* prm : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm); rp != nullptr && rp->getParameterID().startsWith (prefix))
            rp->setValueNotifyingHost (rp->getDefaultValue());
}

bool MeltdeckProcessor::grabMasterBars (int bars, juce::AudioBuffer<float>& out, double& rate, int* gotBars)
{
    const int len = mHist.getNumSamples();
    if (len <= 0 || mHistSr <= 0.0) return false;
    int w = 0, fill = 0; double beat = 0.0, bpm = 120.0;
    for (int tries = 0; tries < 50; ++tries)   // a consistent set (the audio thread may be writing)
    {
        const int s0 = mHistSeq.load();
        if (s0 & 1) continue;
        w = mHistW.load(); fill = mHistFill.load(); beat = mHistBeat.load(); bpm = mHistBpm.load();
        if (mHistSeq.load() == s0) break;
    }
    const double bpb = Params::barBeatsFor ((int) apvts.getRawParameterValue ("timeSig")->load());
    const double spBeat = mHistSr * 60.0 / juce::jmax (20.0, bpm);
    // end on the last downbeat; the oldest 2 s stay out (the audio thread writes over them next)
    const double back = (beat - std::floor (beat / bpb + 1.0e-9) * bpb) * spBeat;
    const double room = fill - back - mHistSr * 2.0;
    int nb = bars;
    while (nb > 1 && nb * bpb * spBeat > room) nb /= 2;
    const int count = (int) std::llround (nb * bpb * spBeat);
    if (count <= 0 || count > room) return false;
    const int start = (int) (((juce::int64) w - (juce::int64) std::llround (back) - count) % len + len) % len;
    out.setSize (2, count);
    const int first = juce::jmin (count, len - start);
    for (int c = 0; c < 2; ++c)
    {
        out.copyFrom (c, 0, mHist, c, start, first);
        if (first < count) out.copyFrom (c, first, mHist, c, 0, count - first);
    }
    rate = mHistSr;
    if (gotBars != nullptr) *gotBars = nb;
    return out.getMagnitude (0, count) > 1.0e-4f;   // silence is not worth a file
}

//==============================================================================
// FX RACK chains. The device in each slot is kept in the state as "rk<bus>_<slot>" = type (absent = empty).
void MeltdeckProcessor::rackSet (int b, int q, int type, bool resetKnobs)
{
    if (b < 0 || b >= rk::numBuses || q < 0 || q >= rk::numSlots) return;
    type = type >= 0 && type < rk::numTypes ? type : -1;
    if (type >= 0 && resetKnobs)
    {
        const auto& ti = rk::types[type];
        for (int k = 0; k < rk::numKnobs; ++k) setRackParam (b, q, ("k" + juce::String (k + 1)).toRawUTF8(), ti.def[k]);
        setRackParam (b, q, "mix", ti.mix);
        setRackParam (b, q, "on", 1.f);
    }
    rack.set (b, q, type);
    const juce::Identifier key ("rk" + juce::String (b) + "_" + juce::String (q));
    if (type >= 0) apvts.state.setProperty (key, type, nullptr); else apvts.state.removeProperty (key, nullptr);
}

void MeltdeckProcessor::rackMove (int b, int from, int to)
{
    if (b < 0 || b >= rk::numBuses || from == to || from < 0 || to < 0 || from >= rk::numSlots || to >= rk::numSlots) return;
    // the slot parameters follow their devices: read every slot's values, rotate them like the slots, write them back
    const char* names[] { "on", "mix", "k1", "k2", "k3", "k4" };
    std::array<std::array<float, 6>, rk::numSlots> v {};
    std::array<int, rk::numSlots> t {};
    for (int q = 0; q < rk::numSlots; ++q) { for (int i = 0; i < 6; ++i) v[(size_t) q][(size_t) i] = rackParam (b, q, names[i]); t[(size_t) q] = rack.typeAt (b, q); }
    auto rot = [&] (auto& a) { if (from < to) std::rotate (a.begin() + from, a.begin() + from + 1, a.begin() + to + 1); else std::rotate (a.begin() + to, a.begin() + from, a.begin() + from + 1); };
    rot (v); rot (t);
    rack.move (b, from, to);
    for (int q = 0; q < rk::numSlots; ++q)
    {
        for (int i = 0; i < 6; ++i) setRackParam (b, q, names[i], v[(size_t) q][(size_t) i]);
        const juce::Identifier key ("rk" + juce::String (b) + "_" + juce::String (q));
        if (t[(size_t) q] >= 0) apvts.state.setProperty (key, t[(size_t) q], nullptr); else apvts.state.removeProperty (key, nullptr);
    }
}

void MeltdeckProcessor::rackCopyBus (int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= rk::numBuses || to >= rk::numBuses) return;
    const char* names[] { "on", "mix", "k1", "k2", "k3", "k4" };
    for (int q = 0; q < rk::numSlots; ++q)
    {
        const int t = rack.typeAt (from, q);
        if (t != rack.typeAt (to, q)) rackSet (to, q, t, false);
        for (auto* nm : names) setRackParam (to, q, nm, rackParam (from, q, nm));
    }
}

void MeltdeckProcessor::rackClear (int b)
{
    for (int q = 0; q < rk::numSlots; ++q) rackSet (b, q, -1);
}

void MeltdeckProcessor::rackSyncFromState()
{
    for (int b = 0; b < rk::numBuses; ++b)
        for (int q = 0; q < rk::numSlots; ++q)
        {
            const juce::Identifier key ("rk" + juce::String (b) + "_" + juce::String (q));
            const int t = apvts.state.hasProperty (key) ? (int) apvts.state.getProperty (key) : -1;
            if (t != rack.typeAt (b, q)) rack.set (b, q, t >= 0 && t < rk::numTypes ? t : -1);
        }
}

//==============================================================================
// MACROS
juce::ValueTree MeltdeckProcessor::macroNode (int deck, int m, bool create)
{
    auto root = apvts.state.getChildWithName ("MACROS");
    if (! root.isValid())
    {
        if (! create) return {};
        root = juce::ValueTree ("MACROS");
        apvts.state.appendChild (root, nullptr);
    }
    for (auto c : root)
        if ((int) c.getProperty ("deck") == deck && (int) c.getProperty ("m") == m) return c;
    if (! create) return {};
    juce::ValueTree c ("MACRO");
    c.setProperty ("deck", deck, nullptr); c.setProperty ("m", m, nullptr);
    root.appendChild (c, nullptr);
    return c;
}

MeltdeckProcessor::MacroDef MeltdeckProcessor::macroDef (int deck, int m)
{
    MacroDef d;
    d.name = "MACRO " + juce::String (m + 1);
    auto n = macroNode (deck, m, false);
    if (! n.isValid()) return d;
    if (n.getProperty ("name").toString().isNotEmpty()) d.name = n.getProperty ("name").toString();
    d.toggle = (bool) n.getProperty ("toggle", false);
    d.off = (bool) n.getProperty ("off", false);
    d.fx = n.getProperty ("fx").toString();
    for (auto l : n)
    {
        if (l.hasType ("LINK")) d.links.push_back ({ l.getProperty ("pid").toString(), (float) l.getProperty ("lo", 0.f), (float) l.getProperty ("hi", 1.f) });
        if (l.hasType ("SW")) d.sw.push_back ({ l.getProperty ("pid").toString(), (float) l.getProperty ("lo", 0.f), (float) l.getProperty ("hi", 1.f) });
    }
    return d;
}

void MeltdeckProcessor::macroAddSwitch (int deck, int m, const juce::String& pid, float lo, float hi)
{
    if (apvts.getParameter (pid) == nullptr) return;
    auto n = macroNode (deck, m, true);
    for (auto l : n) if (l.hasType ("SW") && l.getProperty ("pid").toString() == pid) return;
    juce::ValueTree l ("SW");
    l.setProperty ("pid", pid, nullptr); l.setProperty ("lo", lo, nullptr); l.setProperty ("hi", hi, nullptr);
    n.appendChild (l, nullptr);
}

void MeltdeckProcessor::macroClearLinks (int deck, int m)
{
    auto n = macroNode (deck, m, false);
    if (! n.isValid()) return;
    for (int i = n.getNumChildren(); --i >= 0;)
        if (n.getChild (i).hasType ("LINK") || n.getChild (i).hasType ("SW")) n.removeChild (i, nullptr);
    n.removeProperty ("off", nullptr);
}

void MeltdeckProcessor::macroSetFx (int deck, int m, const juce::String& fx) { macroNode (deck, m, true).setProperty ("fx", fx, nullptr); }

bool MeltdeckProcessor::macroHasKey (int deck, int m)
{
    const auto d = macroDef (deck, m);
    return ! d.sw.empty() || ! d.links.empty();
}

bool MeltdeckProcessor::macroIsOn (int deck, int m)
{
    const auto d = macroDef (deck, m);
    if (! d.sw.empty())
    {
        auto* tp = apvts.getParameter (d.sw[0].pid);
        return tp != nullptr && std::abs (tp->getValue() - d.sw[0].hi) < std::abs (tp->getValue() - d.sw[0].lo);
    }
    return ! d.links.empty() && ! d.off;
}

void MeltdeckProcessor::macroPress (int deck, int m)
{
    const auto d = macroDef (deck, m);
    const bool on = macroIsOn (deck, m);
    auto set = [this] (const juce::String& pid, float v)
    {
        if (auto* tp = apvts.getParameter (pid)) { tp->beginChangeGesture(); tp->setValueNotifyingHost (juce::jlimit (0.f, 1.f, v)); tp->endChangeGesture(); }
    };
    if (! d.sw.empty())
    {
        for (auto& l : d.sw) set (l.pid, on ? l.lo : l.hi);
        return;
    }
    if (d.links.empty()) return;
    macroNode (deck, m, true).setProperty ("off", on, nullptr);
    if (on) { for (auto& l : d.links) if (auto* tp = apvts.getParameter (l.pid)) set (l.pid, tp->getDefaultValue()); }   // bypass: back to default
    else macroLast[deck][m] = -1.f;   // on again: the knob's place is pushed to its targets at the next tick
}

void MeltdeckProcessor::macroAddLink (int deck, int m, const juce::String& pid, float lo, float hi)
{
    if (apvts.getParameter (pid) == nullptr || pid == Params::macroID (deck, m)) return;
    auto n = macroNode (deck, m, true);
    for (auto l : n) if (l.hasType ("LINK") && l.getProperty ("pid").toString() == pid) return;   // already linked
    const bool first = n.getNumChildren() == 0;
    juce::ValueTree l ("LINK");
    l.setProperty ("pid", pid, nullptr); l.setProperty ("lo", lo, nullptr); l.setProperty ("hi", hi, nullptr);
    n.appendChild (l, nullptr);
    if (first)
    {
        // the macro takes its place from its first target, so linking never makes a jump
        if (auto* tp = apvts.getParameter (pid); tp != nullptr && std::abs (hi - lo) > 1.0e-4f)
            if (auto* mp = apvts.getParameter (Params::macroID (deck, m)))
            {
                const float v = juce::jlimit (0.f, 1.f, (tp->getValue() - lo) / (hi - lo));
                mp->setValueNotifyingHost (v);
                macroLast[deck][m] = v;
            }
    }
}

void MeltdeckProcessor::macroRemoveLink (int deck, int m, int index)
{
    auto n = macroNode (deck, m, false);
    int k = 0;
    if (n.isValid())
        for (int i = 0; i < n.getNumChildren(); ++i)
            if (n.getChild (i).hasType ("LINK") && k++ == index) { n.removeChild (i, nullptr); return; }
}

void MeltdeckProcessor::macroSetRange (int deck, int m, int index, float lo, float hi)
{
    auto n = macroNode (deck, m, false);
    int k = 0;
    if (n.isValid())
        for (auto l : n)
            if (l.hasType ("LINK") && k++ == index)
            { l.setProperty ("lo", juce::jlimit (0.f, 1.f, lo), nullptr); l.setProperty ("hi", juce::jlimit (0.f, 1.f, hi), nullptr); return; }
}

void MeltdeckProcessor::macroSetName (int deck, int m, const juce::String& name) { macroNode (deck, m, true).setProperty ("name", name.trim().substring (0, 16), nullptr); }
void MeltdeckProcessor::macroSetToggle (int deck, int m, bool t) { macroNode (deck, m, true).setProperty ("toggle", t, nullptr); }

void MeltdeckProcessor::macroClear (int deck, int m)
{
    auto n = macroNode (deck, m, false);
    if (n.isValid()) n.getParent().removeChild (n, nullptr);
}

void MeltdeckProcessor::macroDefaults (int deck)
{
    for (int m = 0; m < Params::numMacros; ++m) macroClear (deck, m);
    // 1-8: one macro per effect, its knob plus its ON / OFF key (REPEAT ... TIME, MASH, FILTER); 9-16 free. EDIT changes any of them
    struct Def { const char* name; const char* fx; const char* knob; const char* sw; };
    const Def defs[] { { "REPEAT", "repeat", "repLen", "repeat" }, { "STUTTER", "stutter", "stutRate", "stutter" }, { "CHOP", "chop", "chopRate", "chop" },
                       { "GLITCH", "glitch", "glitchAmt", "glitch" }, { "TIME", "tdist", "tdDepth", "tdist" }, { "TIME MODE", "tdist", "tdMode", "tdist" },
                       { "MASH", "mash", "mash", "" }, { "FILTER", "filter", "filter", "" } };
    int m = 0;
    for (auto& d : defs)
    {
        macroSetName (deck, m, d.name);
        macroSetFx (deck, m, d.fx);
        macroAddLink (deck, m, Params::d (deck, d.knob));
        if (*d.sw) macroAddSwitch (deck, m, Params::d (deck, d.sw));
        ++m;
    }
}

void MeltdeckProcessor::macroMigrate()
{
    // a deck whose macros are still the old defaults (12 macros, the effects' on / off in boxes of their own) gets the new ones;
    // a deck whose macros were changed keeps them as they are
    const char* old[][2] { { "REPEAT", "repeat" }, { "REPEAT LEN", "repLen" }, { "STUTTER", "stutter" }, { "STUT RATE", "stutRate" },
                           { "CHOP", "chop" }, { "CHOP STEP", "chopRate" }, { "GLITCH", "glitch" }, { "CHANCE", "glitchAmt" },
                           { "TIME", "tdist" }, { "TIME DEPTH", "tdDepth" }, { "TIME MODE", "tdMode" }, { "MASH", "mash" } };
    for (int dk = 0; dk < Params::numDecks; ++dk)
    {
        bool same = true;
        for (int m = 0; m < Params::numMacros && same; ++m)
        {
            const auto d = macroDef (dk, m);
            if (m >= 12) { same = d.links.empty() && d.sw.empty() && d.name == "MACRO " + juce::String (m + 1); continue; }
            same = d.name == old[m][0] && d.sw.empty() && d.links.size() == 1 && d.links[0].pid == Params::d (dk, old[m][1])
                   && d.links[0].lo == 0.f && d.links[0].hi == 1.f;
        }
        if (same) macroDefaults (dk);
    }
}

juce::String MeltdeckProcessor::linkLabel (const juce::String& pid) const
{
    if (pid.startsWith ("rk"))
    {
        const int b = pid.substring (2).getIntValue();
        const int q = pid.fromFirstOccurrenceOf ("_", false, false).getIntValue();
        const auto what = pid.fromLastOccurrenceOf ("_", false, false);
        const int t = b >= 0 && b < rk::numBuses && q >= 0 && q < rk::numSlots ? rack.typeAt (b, q) : -1;
        const juce::String dev = t >= 0 ? juce::String (rk::types[t].name) : "SLOT " + juce::String (q + 1);
        const juce::String knob = what == "on" ? juce::String ("ON") : what == "mix" ? juce::String ("MIX")
                                : (t >= 0 && what.startsWith ("k") ? juce::String (rk::types[t].knob[juce::jlimit (0, 3, what.substring (1).getIntValue() - 1)]) : what.toUpperCase());
        return rk::busName (b) + " " + dev + " " + knob;
    }
    if (auto* p = apvts.getParameter (pid))
    {
        auto nm = p->getName (60);
        if (nm.startsWith ("Deck ")) nm = nm.fromFirstOccurrenceOf (" ", false, false).fromFirstOccurrenceOf (" ", false, false);   // (the deck is known)
        return nm.toUpperCase();
    }
    return pid;
}

void MeltdeckProcessor::macroTick()
{
    auto root = apvts.state.getChildWithName ("MACROS");
    const bool first = ! macroInit;
    macroInit = true;
    if (! root.isValid()) return;
    for (auto n : root)
    {
        const int d = juce::jlimit (0, Params::numDecks - 1, (int) n.getProperty ("deck")), m = juce::jlimit (0, Params::numMacros - 1, (int) n.getProperty ("m"));
        auto* mp = apvts.getParameter (Params::macroID (d, m));
        if (mp == nullptr) continue;
        const float v = mp->getValue();
        const bool tog = (bool) n.getProperty ("toggle", false);
        float& last = macroLast[d][m];
        if ((bool) n.getProperty ("off", false)) { last = v; continue; }   // bypassed: the knob moves nothing
        juce::ValueTree l0;
        for (auto l : n) if (l.hasType ("LINK")) { l0 = l; break; }
        if (! l0.isValid()) { last = v; continue; }
        auto mapTo = [tog] (float x, float lo, float hi) { return tog ? (x > 0.5f ? hi : lo) : lo + (hi - lo) * x; };
        if (! first && std::abs (v - last) > 1.0e-4f)
        {
            // the macro moved: move every target
            last = v;
            for (auto l : n)
                if (l.hasType ("LINK"))
                    if (auto* tp = apvts.getParameter (l.getProperty ("pid").toString()))
                    {
                        const float t = juce::jlimit (0.f, 1.f, mapTo (v, (float) l.getProperty ("lo", 0.f), (float) l.getProperty ("hi", 1.f)));
                        if (std::abs (tp->getValue() - t) > 1.0e-4f) tp->setValueNotifyingHost (t);
                    }
            continue;
        }
        // the macro did not move: follow its first target (moved by hand, MIDI, a session) without touching the others
        auto* tp = apvts.getParameter (l0.getProperty ("pid").toString());
        if (tp == nullptr) { last = v; continue; }
        const float lo = (float) l0.getProperty ("lo", 0.f), hi = (float) l0.getProperty ("hi", 1.f), tv = tp->getValue();
        const int steps = tp->getNumSteps();
        const float tol = steps > 1 && steps < 1000 ? 0.5f / (float) (steps - 1) + 1.0e-4f : 0.002f;
        if (std::abs (mapTo (v, lo, hi) - tv) > tol)
        {
            float nv = v;
            if (tog) nv = std::abs (tv - hi) < std::abs (tv - lo) ? 1.f : 0.f;
            else if (std::abs (hi - lo) > 1.0e-4f) nv = juce::jlimit (0.f, 1.f, (tv - lo) / (hi - lo));
            if (std::abs (nv - v) > 1.0e-4f) mp->setValueNotifyingHost (nv);
            last = nv;
        }
        else last = v;
    }
}

// The FX row under the decks is gone. A session that had one of its units (or SQUASH) on gets the same effect as an
// FX RACK device, on the same bus (MAIN or the deck it was cabled to), with the same settings; the old unit goes off
void MeltdeckProcessor::migrateOldFx()
{
    auto P = [this] (const juce::String& id) { auto* v = apvts.getRawParameterValue (id); return v != nullptr ? v->load() : 0.f; };
    auto off = [this] (const juce::String& id) { if (auto* prm = apvts.getParameter (id)) prm->setValueNotifyingHost (0.f); };
    auto nearest = [] (const float* a, int n, float v) { int best = 0; for (int i = 1; i < n; ++i) if (std::abs (a[i] - v) < std::abs (a[best] - v)) best = i; return (best + 0.5f) / (float) n; };
    auto addTo = [this] (int b, int type, std::array<float, 4> k, float mix) -> bool
    {
        for (int q = 0; q < rk::numSlots; ++q)
            if (rack.typeAt (b, q) < 0)
            {
                rackSet (b, q, type);
                for (int i = 0; i < 4; ++i) setRackParam (b, q, ("k" + juce::String (i + 1)).toRawUTF8(), k[(size_t) i]);
                setRackParam (b, q, "mix", mix);
                return true;
            }
        return false;
    };
    const char* onIds[] { "pd_on", "ds_on", "gt_on", "ml_on", "fz_on", "pp_on", "rv_on" };
    bool moved = false;
    for (int f = 0; f < Params::numFx; ++f)
    {
        if (P (onIds[f]) < 0.5f) continue;
        for (int t = 0; t < Params::numFxTargets; ++t)
        {
            if (P (Params::targetID (f, t)) < 0.5f || (t > 0 && P (Params::targetID (f, 0)) > 0.5f)) continue;
            switch (f)
            {
                case 0: addTo (t, rk::pitch, { (P ("pd_semi") + 24.f) / 48.f, P ("pd_jit"), 0.f, 0.f }, P ("pd_mix")); break;
                case 1: addTo (t, rk::distort, { P ("ds_drive"), P ("ds_crush"), 0.f, 0.f }, P ("ds_mix")); break;
                case 2: addTo (t, rk::gate, { nearest (rk::gateRates, 7, P ("gt_rate")), (P ("gt_pat") + 0.5f) / 5.f, P ("gt_depth"), 0.f }, 1.f); break;
                case 3: addTo (t, rk::melt, { P ("ml_amt"), P ("ml_wob"), 0.f, 0.f }, P ("ml_mix")); break;
                case 4: addTo (t, rk::freeze, { P ("fz_size"), P ("fz_jit"), 0.f, 0.f }, P ("fz_mix")); break;
                case 5: addTo (t, rk::delay, { nearest (rk::delayTimes, 12, P ("pp_time")), P ("pp_fb") / 0.95f, 0.f, 0.f }, P ("pp_mix")); break;
                default: addTo (t, rk::reverb, { P ("rv_size"), P ("rv_damp"), 0.f, 0.f }, P ("rv_mix")); break;
            }
        }
        off (onIds[f]);
        moved = true;
    }
    if (P ("mb_on") > 0.5f)
    {
        addTo (0, rk::ott, { P ("mb_amt"), 0.4f, 0.5f, 0.6f }, 1.f);
        off ("mb_on");
        moved = true;
    }
    if (moved) DBG ("old FX row units moved into the FX RACK");
}

void MeltdeckProcessor::newSession()
{
    autosave (true);
    backup ("before new session");
    for (int d = 0; d < Params::numDecks; ++d) freshDeck (d);
    for (auto* prm : getParameters())   // everything else to default too (MIDI mappings stay: they're your controller)
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (prm))
            rp->setValueNotifyingHost (rp->getDefaultValue());
    for (auto& m : fxSeqMask) m.store (0);
    for (int b = 0; b < rk::numBuses; ++b) rackClear (b);
    for (int d = 0; d < Params::numDecks; ++d) macroDefaults (d);
    macroResync();
    autosaveFile = juce::File();   // the next autosave starts a new session file
    lastSavedHash.clear();
}

//==============================================================================
// Export
const char* MeltdeckProcessor::exportNames[] { "Kit loop · WAV", "Kit loop · MP3", "Kit pattern · MIDI", "Kit rows · WAV each",
                                               "Track loop · WAV", "Track loop · MP3", "Track stems loop · WAV", "Track stems whole · WAV" };

namespace
{
bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double rate)
{
    f.deleteFile();
    auto os = f.createOutputStream();
    if (os == nullptr) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), rate, (unsigned int) b.getNumChannels(), 24, {}, 0));
    if (w == nullptr) return false;
    os.release();
    return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}
int midiNoteOf (float hz) { return hz > 0.f ? juce::jlimit (0, 127, (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0))) : -1; }

// a WAV with a Broadcast-WAV time stamp (its place on a DAW timeline, in samples) and named cue markers
bool writeWavStamped (const juce::File& f, const juce::AudioBuffer<float>& b, double rate, juce::int64 timeRef,
                      const std::vector<std::pair<int, juce::String>>& cues, const juce::String& desc)
{
    f.deleteFile();
    auto os = f.createOutputStream();
    if (os == nullptr) return false;
    auto meta = juce::WavAudioFormat::createBWAVMetadata (desc.substring (0, 250), "SIIIIQ", {}, juce::Time::getCurrentTime(), timeRef, {});
    if (! cues.empty())
    {
        meta.set ("NumCuePoints", juce::String ((int) cues.size()));
        meta.set ("NumCueLabels", juce::String ((int) cues.size()));
        for (size_t i = 0; i < cues.size(); ++i)
        {
            const juce::String c = "Cue" + juce::String ((int) i), l = "CueLabel" + juce::String ((int) i), id = juce::String ((int) i + 1);
            meta.set (c + "Identifier", id);
            meta.set (c + "Offset", juce::String (juce::jmax (0, cues[i].first)));
            meta.set (l + "Identifier", id);
            meta.set (l + "Text", cues[i].second);
        }
    }
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), rate, (unsigned int) b.getNumChannels(), 24, meta, 0));
    if (w == nullptr) return false;
    os.release();
    return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

// where there is sound: the first and last sample above -60 dB (2 ms kept before the first, 10 ms after the last)
std::pair<int, int> activeRange (const juce::AudioBuffer<float>& b, double rate)
{
    constexpr float thr = 0.001f;
    const int n = b.getNumSamples();
    int first = n, last = -1;
    for (int c = 0; c < b.getNumChannels(); ++c)
    {
        const float* x = b.getReadPointer (c);
        for (int i = 0; i < first; ++i) if (std::abs (x[i]) > thr) { first = i; break; }
        for (int i = n - 1; i > last; --i) if (std::abs (x[i]) > thr) { last = i; break; }
    }
    if (last < first) return { 0, 0 };
    return { juce::jmax (0, first - (int) (0.002 * rate)), juce::jmin (n, last + 1 + (int) (0.01 * rate)) };
}
}

MeltdeckProcessor::KitOut MeltdeckProcessor::kitOutOptions (int deck) const
{
    const auto& st = apvts.state;
    const juce::String d (deck);
    KitOut o;
    o.pats = juce::jlimit (0, 2, (int) st.getProperty ("kitOutPats" + d, 0));
    o.wet = (bool) st.getProperty ("kitOutWet" + d, true);
    o.tail = (bool) st.getProperty ("kitOutTail" + d, false);
    o.trim = (bool) st.getProperty ("kitOutTrim" + d, false);
    o.whole = juce::jlimit (0, 2, (int) st.getProperty ("kitOutWhole" + d, 0));
    return o;
}

void MeltdeckProcessor::setKitOutOptions (int deck, const KitOut& o)
{
    const juce::String d (deck);
    apvts.state.setProperty ("kitOutPats" + d, o.pats, nullptr);
    apvts.state.setProperty ("kitOutWet" + d, o.wet, nullptr);
    apvts.state.setProperty ("kitOutTail" + d, o.tail, nullptr);
    apvts.state.setProperty ("kitOutTrim" + d, o.trim, nullptr);
    apvts.state.setProperty ("kitOutWhole" + d, o.whole, nullptr);
}

juce::StringArray MeltdeckProcessor::renderKitFiles (int deck, int rowMask, const juce::String& label)
{
    juce::StringArray out;
    auto& kit = kits[(size_t) deck];
    if (kit.getKitForGui() == nullptr) return out;
    const auto o = kitOutOptions (deck);
    if (o.whole > 0) return renderWholeTrack (deck, rowMask, label, o.whole == 2);
    const double rate = sr > 0.0 ? sr : 44100.0, bpm = juce::jmax (1.0, (double) uiBpm.load());
    const double spStep = 0.25 * 60.0 / bpm * rate;
    const int barSteps = juce::jmax (4, kit.barSteps.load());
    std::vector<int> pats;
    if (o.pats == 0) pats.push_back (kit.editPat.load());
    else
    {
        for (int q = 0; q < bd::numPats; ++q) if (kit.patternHasNotes (q)) pats.push_back (q);
        if (pats.empty()) pats.push_back (kit.editPat.load());
    }
    auto dir = getRecordingsFolder().getChildFile ("Breakdown");
    dir.createDirectory();
    auto s = decks[(size_t) deck]->getSampleForGui();
    const juce::String track = s != nullptr ? s->file.getFileNameWithoutExtension() : juce::String ("Deck " + juce::String (deck + 1));
    const juce::String sound = o.wet ? (o.tail ? "wet+tail" : "wet") : "dry";
    auto letter = [] (int q) { return juce::String::charToString ((juce::juce_wchar) ('A' + q)); };
    auto barsTxt = [] (int b) { return juce::String (b) + (b == 1 ? " bar" : " bars"); };
    // one file: patterns ps, placed at sample `at` on the A -> D timeline
    auto emit = [&] (const std::vector<int>& ps, const juce::String& name, juce::int64 at)
    {
        juce::AudioBuffer<float> buf;
        std::vector<int> starts;
        kit.renderSequence (rowMask, ps, bpm, rate, o.wet, o.tail, o.pats != 2, buf, &starts);
        std::vector<std::pair<int, juce::String>> cues;
        if (ps.size() > 1)
            for (size_t i = 0; i < ps.size(); ++i) cues.push_back ({ starts[i], "Pattern " + letter (ps[i]) });
        if (o.trim)
        {
            const auto [a, b] = activeRange (buf, rate);
            if (b <= a) return;   // silent: no file
            juce::AudioBuffer<float> cut (buf.getNumChannels(), b - a);
            for (int c = 0; c < buf.getNumChannels(); ++c) cut.copyFrom (c, 0, buf, c, a, b - a);
            buf = std::move (cut);
            at += a;
            for (auto& c : cues) c.first -= a;
            const int len = b - a;
            cues.erase (std::remove_if (cues.begin(), cues.end(), [len] (auto& c) { return c.first < 0 || c.first >= len; }), cues.end());
        }
        auto f = dir.getChildFile (juce::File::createLegalFileName (track + " - " + label + " " + name + " " + sound + " "
                                                                   + juce::String (juce::roundToInt (bpm)) + "bpm") + ".wav");
        const juce::String desc = track + " | " + label + " " + name + " | " + sound + " | " + juce::String (bpm, 2) + " bpm | starts "
                                + juce::String ((double) at / rate, 3) + " s into A-D";
        if (writeWavStamped (f, buf, rate, at, cues, desc)) out.add (f.getFullPathName());
    };
    if (o.pats == 2)
    {
        int stepAt = 0;
        for (int q : pats)
        {
            const int st = kit.patSteps (q);
            emit ({ q }, letter (q) + " " + barsTxt (st / barSteps) + " at bar " + juce::String (stepAt / barSteps + 1),
                  (juce::int64) std::llround (stepAt * spStep));
            stepAt += st;
        }
    }
    else
    {
        int steps = 0;
        juce::String name;
        for (int q : pats) { steps += kit.patSteps (q); name << letter (q); }
        if (pats.size() > 1) name = letter (pats.front()) + "-" + letter (pats.back()) + " chain (" + name + ")";
        emit (pats, name + " " + barsTxt (steps / barSteps), 0);
    }
    return out;
}

juce::String MeltdeckProcessor::renderDecksInTurn()
{
    const double rate = sr > 0.0 ? sr : 44100.0, bpm = juce::jmax (1.0, (double) uiBpm.load());
    const double spStep = 0.25 * 60.0 / bpm * rate;
    struct Part { juce::AudioBuffer<float> buf; juce::int64 at; };
    std::vector<Part> parts;
    std::vector<std::pair<int, juce::String>> cues;
    juce::int64 at = 0, end = 0;
    juce::String used;
    auto letter = [] (int q) { return juce::String::charToString ((juce::juce_wchar) ('A' + q)); };
    for (int d = 0; d < Params::numDecks; ++d)
    {
        auto& kit = kits[(size_t) d];
        if (kit.getKitForGui() == nullptr) continue;
        std::vector<int> pats;
        for (int q = 0; q < bd::numPats; ++q) if (kit.patternHasNotes (q)) pats.push_back (q);
        if (pats.empty()) continue;
        const auto o = kitOutOptions (d);
        Part pt;
        std::vector<int> starts;
        kit.renderSequence ((1 << bd::numRows) - 1, pats, bpm, rate, o.wet, true, false, pt.buf, &starts);
        if (pt.buf.getNumSamples() == 0) continue;
        pt.buf.applyGain (apvts.getRawParameterValue (Params::d (d, "kitVol"))->load());
        pt.at = at;
        for (size_t i = 0; i < pats.size() && i < starts.size(); ++i)
            cues.push_back ({ (int) (at + starts[i]), "Deck " + juce::String (d + 1) + " " + letter (pats[(size_t) i]) });
        int steps = 0;
        for (int q : pats) steps += kit.patSteps (q);
        end = juce::jmax (end, at + pt.buf.getNumSamples());
        at += (juce::int64) std::llround (steps * spStep);   // the next deck starts on the beat; this one's tail rings under it
        used << (used.isEmpty() ? "" : ",") << (d + 1);
        parts.push_back (std::move (pt));
    }
    if (parts.empty() || end <= 0) return {};
    juce::AudioBuffer<float> mix (2, (int) end);
    mix.clear();
    for (auto& pt : parts)
        for (int c = 0; c < 2; ++c)
            mix.addFrom (c, (int) pt.at, pt.buf, juce::jmin (c, pt.buf.getNumChannels() - 1), 0, pt.buf.getNumSamples());
    if (const float pk = mix.getMagnitude (0, mix.getNumSamples()); pk > 0.98f) mix.applyGain (0.98f / pk);
    auto dir = getRecordingsFolder().getChildFile ("Exports");
    dir.createDirectory();
    auto f = dir.getChildFile ("Master decks " + used + " A-D in turn " + juce::String (juce::roundToInt (bpm)) + " BPM "
                               + juce::Time::getCurrentTime().formatted ("%H-%M-%S") + ".wav");
    if (! writeWavStamped (f, mix, rate, 0, cues, "SIIIIQ | decks " + used + ", each deck's kit A-D, one after another | "
                                                    + juce::String (bpm, 2) + " bpm"))
        return {};
    return f.getFullPathName();
}

juce::StringArray MeltdeckProcessor::renderWholeTrack (int deck, int rowMask, const juce::String& label, bool separate)
{
    juce::StringArray out;
    auto& kit = kits[(size_t) deck];
    auto s = decks[(size_t) deck]->getSampleForGui();
    if (s == nullptr || s->buffer.getNumSamples() == 0) return out;
    const auto o = kitOutOptions (deck);
    const double rate = s->sampleRate > 0.0 ? s->sampleRate : 44100.0;
    const double bpm = juce::jmax (20.0, (double) apvts.getRawParameterValue (Params::d (deck, "sbpm"))->load());   // the track's tempo
    const int len = s->buffer.getNumSamples();
    const double anchor = decks[(size_t) deck]->gridAnchor.load();   // the first downbeat (file samples)
    const bool withTrack = rowMask == (1 << bd::numRows) - 1;         // a rank's handle gives that rank only
    juce::AudioBuffer<float> kitAll (2, len);
    kitAll.clear();
    bool anyKit = false;
    if (kit.getKitForGui() != nullptr)
        for (int g = 0; g < bd::numGroups; ++g)
        {
            int mask = 0;
            for (int r = 0; r < bd::numRows; ++r) if (bd::groupOf (r) == g) mask |= 1 << r;
            mask &= rowMask;
            if (mask == 0) continue;
            std::vector<int> pats;
            if (o.pats == 0) pats.push_back (kit.playG[g].load());
            else { for (int q = 0; q < bd::numPats; ++q) if (kit.patternHasNotes (q)) pats.push_back (q); if (pats.empty()) pats.push_back (kit.playG[g].load()); }
            int steps = 0;
            for (int q : pats) steps += kit.patSteps (q);
            const int loopLen = (int) std::llround (steps * 0.25 * 60.0 / bpm * rate);
            if (loopLen <= 0) continue;
            juce::AudioBuffer<float> loop;
            kit.renderSequence (mask, pats, bpm, rate, o.wet, false, true, loop);   // a clean loop (its end rings into its start)
            const int ll = juce::jmin (loopLen, loop.getNumSamples());
            // tile it over the whole track, bar 1 on the first downbeat (a part loop before it, too)
            long long start = (long long) std::llround (anchor);
            start -= ((start + loopLen - 1) / loopLen) * (long long) loopLen;
            for (long long at = start; at < len; at += loopLen)
                for (int c = 0; c < 2; ++c)
                {
                    const int from = (int) juce::jmax (0LL, -at), to = (int) juce::jmin ((long long) ll, len - at);
                    if (to > from) kitAll.addFrom (c, (int) (at + from), loop, c, from, to - from);
                }
            anyKit = true;
        }
    if (! anyKit && ! withTrack) return out;
    auto dir = getRecordingsFolder().getChildFile ("Breakdown");
    dir.createDirectory();
    const juce::String track = s->file.getFileNameWithoutExtension().isNotEmpty() ? s->file.getFileNameWithoutExtension() : "Deck " + juce::String (deck + 1);
    const juce::String sound = o.wet ? "wet" : "dry";
    const juce::String tag = juce::String (bpm, 2) + " bpm | kit bar 1 at " + juce::String (anchor / rate, 3) + " s";
    juce::AudioBuffer<float> trackBuf (2, len);
    for (int c = 0; c < 2; ++c) trackBuf.copyFrom (c, 0, s->buffer, juce::jmin (c, s->buffer.getNumChannels() - 1), 0, len);
    auto name = [&] (const juce::String& what) { return dir.getChildFile (juce::File::createLegalFileName (track + " - " + what + " whole track " + juce::String (juce::roundToInt (bpm)) + "bpm") + ".wav"); };
    if (! withTrack)
    {
        if (writeWavStamped (name (label + " " + sound), kitAll, rate, 0, {}, track + " | " + label + " looped over the whole track | " + tag)) out.add (name (label + " " + sound).getFullPathName());
        return out;
    }
    if (separate)
    {
        if (writeWavStamped (name ("Track"), trackBuf, rate, 0, {}, track + " | the track, not looped | " + tag)) out.add (name ("Track").getFullPathName());
        if (anyKit && writeWavStamped (name (label + " " + sound), kitAll, rate, 0, {}, track + " | " + label + " looped over the whole track | " + tag))
            out.add (name (label + " " + sound).getFullPathName());
        return out;
    }
    // one file: the track and the kit at the deck's LOOP VOL / KIT VOL balance (kept under 0 dBFS)
    const float lv = apvts.getRawParameterValue (Params::d (deck, "loopVol"))->load(), kv = apvts.getRawParameterValue (Params::d (deck, "kitVol"))->load();
    trackBuf.applyGain (lv);
    for (int c = 0; c < 2; ++c) trackBuf.addFrom (c, 0, kitAll, c, 0, len, kv);
    if (const float pk = trackBuf.getMagnitude (0, len); pk > 0.98f) trackBuf.applyGain (0.98f / pk);
    const auto f = name ("Track + " + label + " " + sound);
    if (writeWavStamped (f, trackBuf, rate, 0, {}, track + " | the track with the " + label + " looped over it | " + tag)) out.add (f.getFullPathName());
    return out;
}

juce::StringArray MeltdeckProcessor::exportDeck (int deck, ExportKind kind)
{
    juce::StringArray out;
    auto& kit = kits[(size_t) deck];
    auto s = decks[(size_t) deck]->getSampleForGui();
    const int p = kit.editPat.load();
    const int bars = kit.patSteps (p) / juce::jmax (4, kit.barSteps.load());
    const double bpm = uiBpm.load();
    const juce::String patName = juce::String::charToString ((juce::juce_wchar) ('A' + p));
    auto dir = getRecordingsFolder().getChildFile ("Breakdown");
    dir.createDirectory();
    const juce::String track = s != nullptr ? s->file.getFileNameWithoutExtension() : juce::String ("Deck " + juce::String (deck + 1));
    auto fileFor = [&] (const juce::String& label, const juce::String& ext)
    {
        return dir.getChildFile (juce::File::createLegalFileName (track + " - " + label) + ext);
    };
    auto toMp3 = [&] (const juce::File& wav)
    {
        TrackInfo tags; tags.title = wav.getFileNameWithoutExtension(); tags.artist = "SIIIIQ";
        auto mp3 = wav.withFileExtension ("mp3");
        if (encodeCompressed (wav, mp3, 320, tags, false)) { wav.deleteFile(); return mp3; }
        return wav;   // no encoder: hand over the WAV
    };

    switch (kind)
    {
        case ExportKind::kitWav:
        case ExportKind::kitMp3:
        {
            if (kit.getKitForGui() == nullptr) break;
            for (auto& path : renderKitFiles (deck, (1 << bd::numRows) - 1, "Kit"))
                out.add (kind == ExportKind::kitMp3 ? toMp3 (juce::File (path)).getFullPathName() : path);
            break;
        }
        case ExportKind::kitRows:
        {
            auto k = kit.getKitForGui();
            if (k == nullptr) break;
            for (int r = 0; r < bd::numRows; ++r)
            {
                bool any = false;
                const bool allPats = kitOutOptions (deck).pats != 0;
                for (int q = allPats ? 0 : p; q <= (allPats ? bd::numPats - 1 : p) && ! any; ++q)
                    for (int st = 0; st < kit.patSteps (q) && ! any; ++st) any = kit.hitAt (q, r, st) > 0;
                if (any && ! k->rows[r].empty())
                    out.addArray (renderKitFiles (deck, 1 << r, juce::String (bd::rowNames[r])));
            }
            break;
        }
        case ExportKind::kitMidi:
        {
            // one track per row: drums on channel 10 (General MIDI notes), pitched rows at their own note,
            // the rest (vox, fills, breaks ...) as slice triggers from C3 up (slice 1 = C3)
            auto k = kit.getKitForGui();
            if (k == nullptr) break;
            constexpr int ppq = 96, tick = ppq / 4;
            juce::MidiFile mf;
            mf.setTicksPerQuarterNote (ppq);
            {
                juce::MidiMessageSequence meta;
                meta.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / juce::jmax (1.0, bpm))), 0);
                meta.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
                meta.addEvent (juce::MidiMessage::textMetaEvent (3, "SIIIIQ " + track), 0);
                mf.addTrack (meta);
            }
            auto gmNote = [] (int r)
            {
                switch (r) { case bd::kick: return 36; case bd::snare: return 38; case bd::clap: return 39; case bd::hat: return 42;
                             case bd::cym: return 49; case bd::perc: return 47; default: return -1; }
            };
            const int steps = kit.patSteps (p);
            int chanFor = 1;
            for (int r = 0; r < bd::numRows; ++r)
            {
                juce::MidiMessageSequence seq;
                const bool drum = bd::isDrumRow (r), tonal = bd::isTonalRow (r);
                const int ch = drum ? 10 : juce::jlimit (1, 16, chanFor == 10 ? ++chanFor : chanFor);
                seq.addEvent (juce::MidiMessage::textMetaEvent (3, bd::rowNames[r]), 0);
                int notes = 0;
                for (int st = 0; st < steps; ++st)
                {
                    int h = kit.hitAt (p, r, st);
                    if (h <= 0 || k->rows[r].empty()) continue;
                    h = (h - 1) % (int) k->rows[r].size() + 1;   // (as it plays)
                    int note = drum ? gmNote (r) : tonal ? midiNoteOf (k->rows[r][(size_t) h - 1].hz) : 48 + (h - 1);
                    if (note < 0) note = 48 + (h - 1);
                    else if (tonal) note = juce::jlimit (0, 127, note + kit.semisAt (p, r, st));   // the step's own pitch
                    int len = 1;   // drums: one step; others: until the next step on the row (up to a bar)
                    if (! drum) while (st + len < steps && len < 16 && kit.hitAt (p, r, st + len) == 0) ++len;
                    const auto v = (juce::uint8) juce::jlimit (1, 127, kit.velAt (p, r, st));
                    seq.addEvent (juce::MidiMessage::noteOn (ch, note, v), st * tick);
                    seq.addEvent (juce::MidiMessage::noteOff (ch, note), (st + len) * tick - 1);
                    ++notes;
                }
                if (notes == 0) continue;
                if (! drum) ++chanFor;
                seq.updateMatchedPairs();
                mf.addTrack (seq);
            }
            auto f = fileFor ("Kit " + patName + " " + juce::String (bars) + " bars " + juce::String (juce::roundToInt (bpm)) + "bpm", ".mid");
            f.deleteFile();
            if (auto os = f.createOutputStream()) { mf.writeTo (*os); os->flush(); out.add (f.getFullPathName()); }
            break;
        }
        case ExportKind::trackWav:
        case ExportKind::trackMp3:
        case ExportKind::trackStems:
        {
            // the track itself: the pattern's length in bars, from the bar the playhead is in, cut on the track's grid
            if (s == nullptr) break;
            const auto g = decks[(size_t) deck]->gridFor (*s);
            const double startBeat = std::floor (g.beat (decks[(size_t) deck]->uiPos.load()) / 4.0) * 4.0;
            const int a = juce::jlimit (0, s->length(), (int) std::lround (g.pos (startBeat)));
            const int b = juce::jlimit (a, s->length(), (int) std::lround (g.pos (startBeat + 4.0 * bars)));
            if (b - a < 64) break;
            const int bar1 = (int) (startBeat / 4.0) + 1;
            const juce::String what = juce::String (bars) + " bars from bar " + juce::String (bar1);
            if (kind == ExportKind::trackStems)
            {
                if (! s->hasStems || s->stemProgress.load() < 0.999f) break;
                for (int k = 0; k < 4; ++k)
                {
                    const auto& src = s->stems[(size_t) k];
                    juce::AudioBuffer<float> cut (src.getNumChannels(), b - a);
                    for (int c = 0; c < src.getNumChannels(); ++c) cut.copyFrom (c, 0, src, c, a, b - a);
                    auto f = fileFor (juce::String (Params::stemNames[k]) + " " + what, ".wav");
                    if (writeWav (f, cut, s->sampleRate)) out.add (f.getFullPathName());
                }
                break;
            }
            juce::AudioBuffer<float> cut (s->buffer.getNumChannels(), b - a);
            for (int c = 0; c < s->buffer.getNumChannels(); ++c) cut.copyFrom (c, 0, s->buffer, c, a, b - a);
            auto f = fileFor ("Loop " + what, ".wav");
            if (writeWav (f, cut, s->sampleRate)) out.add ((kind == ExportKind::trackMp3 ? toMp3 (f) : f).getFullPathName());
            break;
        }
        case ExportKind::stemsWhole:
        {
            if (s == nullptr || ! s->hasStems || s->stemProgress.load() < 0.999f) break;
            for (int k = 0; k < 4; ++k)
            {
                auto f = fileFor (juce::String (Params::stemNames[k]) + " (whole)", ".wav");
                if (writeWav (f, s->stems[(size_t) k], s->sampleRate)) out.add (f.getFullPathName());
            }
            break;
        }
        case ExportKind::numKinds: break;
    }
    return out;
}

juce::StringArray MeltdeckProcessor::exportLoop (int deck, int bars, int fxMode)
{
    juce::StringArray out;
    auto& live = *decks[(size_t) deck];
    auto s = live.getSampleForGui();
    if (s == nullptr) return out;
    bars = juce::jlimit (1, 64, bars);
    const auto g = live.gridFor (*s);
    const double startBeat = std::floor (g.beat (live.uiPos.load()) / 4.0) * 4.0;
    const double a = juce::jlimit (0.0, (double) s->length() - 1.0, g.pos (startBeat));
    const double b = juce::jlimit (a, (double) s->length(), g.pos (startBeat + 4.0 * bars));
    const double rate = sr > 0.0 ? sr : 44100.0;
    const int outLen = (int) std::lround ((b - a) * rate / s->sampleRate);
    if (outLen < 64) return out;
    auto tmp = std::make_unique<Deck> (deck, apvts);
    juce::AudioBuffer<float> buf;
    tmp->bounceFrom (live, a, outLen, rate, fxMode, buf);
    static const char* fxName[] { "dry", "Repeat", "Stutter", "Chop", "Glitch", "Time" };
    const juce::String fx = fxMode < 0 ? "FX" : fxName[juce::jlimit (0, 5, fxMode)];
    auto dir = getRecordingsFolder().getChildFile ("Breakdown");
    dir.createDirectory();
    const double bpm = s->sampleRate * 60.0 / juce::jmax (1.0, g.spbAt (a));
    auto f = dir.getChildFile (juce::File::createLegalFileName (s->file.getFileNameWithoutExtension() + " - Loop " + juce::String (bars)
                               + (bars == 1 ? " bar" : " bars") + " from bar " + juce::String ((int) (startBeat / 4.0) + 1) + " " + fx + " "
                               + juce::String (juce::roundToInt (bpm)) + "bpm") + ".wav");
    if (writeWav (f, buf, rate)) out.add (f.getFullPathName());
    return out;
}

juce::AudioProcessorEditor* MeltdeckProcessor::createEditor() { return new MeltdeckEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MeltdeckProcessor(); }

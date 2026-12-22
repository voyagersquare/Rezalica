#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SamplerEngine.h"
#include <cmath>
#include <vector>

namespace rz
{
//==============================================================================
/** One note of the piano roll. Times are in steps (1 step = 1/16 note). */
struct PianoNote
{
    juce::uint32 id = 0;      // stable identity (used to match note-on / note-off)
    float start = 0.0f;       // steps
    float length = 1.0f;      // steps
    int row = 0;              // drum note: pad 0..63, melodic note: MIDI note 0..127
    juce::uint8 velocity = 100;
    juce::uint8 kind = 0;     // NoteClip::drum or NoteClip::melodic
};

/** The piano roll content of one pattern. Immutable once handed to the sequencer:
    the editor creates a new clip for every change (cheap, and safe for the audio thread). */
struct NoteClip : public juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<NoteClip>;
    enum Mode { drum = 0, melodic = 1 };

    int mode = drum;          // which part the piano roll shows / edits (both parts always play)
    int targetPad = 0;        // melodic notes play this pad's sample chromatically (C3 = original pitch)
    std::vector<PianoNote> notes;

    Ptr copy() const
    {
        Ptr c = new NoteClip();
        c->mode = mode;
        c->targetPad = targetPad;
        c->notes = notes;
        return c;
    }

    juce::ValueTree toValueTree() const
    {
        juce::ValueTree t ("CLIP");
        t.setProperty ("mode", mode, nullptr);
        t.setProperty ("target", targetPad, nullptr);
        juce::MemoryOutputStream mo;
        for (auto& n : notes)
        {
            mo.writeFloat (n.start);
            mo.writeFloat (n.length);
            mo.writeShort ((short) n.row);
            mo.writeByte ((char) n.velocity);
            mo.writeByte ((char) n.kind);
        }
        t.setProperty ("notes", mo.getMemoryBlock().toBase64Encoding(), nullptr);
        return t;
    }

    static Ptr fromValueTree (const juce::ValueTree& t, juce::uint32& nextId)
    {
        Ptr c = new NoteClip();
        c->mode = (int) t.getProperty ("mode", 0);
        c->targetPad = (int) t.getProperty ("target", 0);
        juce::MemoryBlock mb;
        mb.fromBase64Encoding (t.getProperty ("notes").toString());
        juce::MemoryInputStream mi (mb, false);
        while (mi.getNumBytesRemaining() >= 12)
        {
            PianoNote n;
            n.start = mi.readFloat();
            n.length = mi.readFloat();
            n.row = mi.readShort();
            n.velocity = (juce::uint8) mi.readByte();
            n.kind = (juce::uint8) mi.readByte();
            n.id = ++nextId;
            c->notes.push_back (n);
        }
        return c;
    }
};

//==============================================================================
/** Step sequencer (64 pads x up to 128 steps of 1/16) plus a piano roll per pattern.
    Both play together, following the host transport or their own clock. */
class Sequencer
{
public:
    static constexpr int numPatterns = 8;
    static constexpr int maxSteps = 128;
    static constexpr double stepLengthPpq = 0.25; // 1/16
    static constexpr int midiTagBase = 1 << 30;   // tags used for chromatic MIDI notes

    Sequencer()
    {
        for (auto& pat : steps)
            for (auto& row : pat)
                for (auto& s : row)
                    s = 0;
        for (auto& pat : nudges)
            for (auto& row : pat)
                for (auto& n : row)
                    n = 0;
        for (auto& l : length)
            l = 32; // 2 bars by default
        for (auto& sw : patternSwing) sw = 0.0f;
        for (auto& g : swingGrid) g = 0;
        patternColours.fill (0);
        resetSong();
        for (int i = 0; i < numPatterns; ++i)
        {
            clips[(size_t) i] = new NoteClip();
            clipPool.add (clips[(size_t) i]);
        }
    }

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        internalPpq = 0.0;
        lastPpqEnd = -1.0e9;
        numActive = 0;
        songEnded = false;
        wasPlayingSong = false;
    }

    // ---- step data (any thread) ----
    juce::uint8 getStep (int pattern, int pad, int step) const
    {
        return steps[(size_t) pattern][(size_t) pad][(size_t) step].load();
    }

    void setStep (int pattern, int pad, int step, juce::uint8 velocity)
    {
        steps[(size_t) pattern][(size_t) pad][(size_t) step] = velocity;
    }

    /** Copies the current pattern (steps, piano roll notes, nudges, length, swing) to the next one
        and makes that one current. Returns the new pattern. */
    int copyToNextPattern()
    {
        const int from = currentPattern.load();
        const int to = (from + 1) % numPatterns;
        setPatternData (to, getPatternData (from));
        setClip (to, getClip (from)->copy());
        setNudgeData (to, getNudgeData (from));
        length[(size_t) to] = length[(size_t) from].load();
        patternSwing[(size_t) to] = patternSwing[(size_t) from].load();
        swingGrid[(size_t) to] = swingGrid[(size_t) from].load();
        currentPattern = to;
        return to;
    }

    void clearPattern (int pattern)
    {
        for (auto& row : steps[(size_t) pattern])
            for (auto& s : row)
                s = 0;
        for (auto& row : nudges[(size_t) pattern])
            for (auto& n : row)
                n = 0;
    }

    /** Timing offset of a step in % of a step: -50 = half a step early ... +50 = half a step late. */
    int getNudge (int pattern, int pad, int step) const { return nudges[(size_t) pattern][(size_t) pad][(size_t) step].load(); }
    void setNudge (int pattern, int pad, int step, int percent)
    {
        nudges[(size_t) pattern][(size_t) pad][(size_t) step] = (juce::int8) juce::jlimit (-50, 50, percent);
    }

    juce::MemoryBlock getNudgeData (int pattern) const
    {
        juce::MemoryBlock mb ((size_t) (numPads * maxSteps));
        auto* d = static_cast<juce::int8*> (mb.getData());
        for (int p = 0; p < numPads; ++p)
            for (int s = 0; s < maxSteps; ++s)
                d[p * maxSteps + s] = (juce::int8) getNudge (pattern, p, s);
        return mb;
    }

    void setNudgeData (int pattern, const juce::MemoryBlock& mb)
    {
        for (auto& row : nudges[(size_t) pattern])
            for (auto& n : row)
                n = 0;
        if (mb.getSize() < (size_t) (numPads * maxSteps))
            return;
        auto* d = static_cast<const juce::int8*> (mb.getData());
        for (int p = 0; p < numPads; ++p)
            for (int s = 0; s < maxSteps; ++s)
                setNudge (pattern, p, s, d[p * maxSteps + s]);
    }

    juce::MemoryBlock getPatternData (int pattern) const
    {
        juce::MemoryBlock mb ((size_t) (numPads * maxSteps));
        auto* d = static_cast<juce::uint8*> (mb.getData());
        for (int p = 0; p < numPads; ++p)
            for (int s = 0; s < maxSteps; ++s)
                d[p * maxSteps + s] = getStep (pattern, p, s);
        return mb;
    }

    /** stride = steps per pad in the data (older versions stored 32). */
    void setPatternData (int pattern, const juce::MemoryBlock& mb, int stride = maxSteps)
    {
        clearPattern (pattern);
        stride = juce::jlimit (1, maxSteps, stride);
        const int padsInData = (int) (mb.getSize() / (size_t) stride);
        auto* d = static_cast<const juce::uint8*> (mb.getData());
        for (int p = 0; p < juce::jmin (numPads, padsInData); ++p)
            for (int s = 0; s < stride; ++s)
                setStep (pattern, p, s, d[p * stride + s]);
    }

    // ---- piano roll clips (message thread) ----
    NoteClip::Ptr getClip (int pattern) const
    {
        const juce::SpinLock::ScopedLockType sl (clipLock);
        return clips[(size_t) pattern];
    }

    void setClip (int pattern, NoteClip::Ptr c)
    {
        clipPool.add (c);
        {
            const juce::SpinLock::ScopedLockType sl (clipLock);
            clips[(size_t) pattern] = c;
            ++clipVersion;
        }
        // free clips nobody uses any more (only the pool holds them)
        for (int i = clipPool.size(); --i >= 0;)
            if (clipPool.getObjectPointerUnchecked (i)->getReferenceCount() == 1)
                clipPool.remove (i);
    }

    juce::uint32 newNoteId() noexcept { return ++nextNoteId; }
    juce::uint32& noteIdCounter() noexcept { return nextNoteId; }

    //==============================================================================
    /** Callbacks: stepHit (pad, velocity, offset), noteOn (clip mode, pad or note, velocity, offset, tag, targetPad,
        samples already played: > 0 when the note started before the play position),
        noteOff (clip mode, row, offset, tag, targetPad). */
    template <typename StepHit, typename NoteOn, typename NoteOff>
    void process (const juce::Optional<juce::AudioPlayHead::PositionInfo>& pos, int numSamples,
                  StepHit&& stepHit, NoteOn&& noteOn, NoteOff&& noteOff)
    {
        syncClips();

        const bool sync = syncToHost.load();
        double tempo = bpm.load();
        if (sync && pos.hasValue() && pos->getBpm().hasValue() && *pos->getBpm() > 0.0)
            tempo = *pos->getBpm();
        effectiveBpm = (float) tempo;

        const bool hostPlaying = sync && pos.hasValue() && pos->getIsPlaying() && pos->getPpqPosition().hasValue();
        const bool internal = internalPlay.load();

        const bool restart = restartRequested.exchange (false); // always consume the request
        justRestarted = false;
        if (internal && ! wasInternal && ! restart && resumeFromPause.exchange (false))
        {
            // PLAY after PAUSE: carry on from where it stopped
            lastPpqEnd = -1.0e9;
        }
        else if ((internal && ! wasInternal) || restart)
        {
            justRestarted = internal;
            playStartMs = juce::Time::getMillisecondCounterHiRes();
            // the song starts at its start marker; REC with count-in first plays 1-2 bars of clicks
            const bool playSongNow = songMode.load() && songLengthSteps() > 0;
            wasPlayingSong = playSongNow;
            songEnded = false;
            const double startAt = playSongNow ? songStartPpq() : 0.0;
            const int countBars = (! playSongNow && (recording.load() || pianoRecording.load())) ? juce::jlimit (0, 4, countInBars.load()) : 0;
            const bool fromCue = ! playSongNow;
            internalPpq = startAt + (fromCue ? cueSteps.load() * stepLengthPpq : 0.0) - countBars * 4.0;
            chasePending = fromCue;
            countInUntil = countBars > 0 ? startAt : -1.0e18;
            if (running && ! hostPlaying)
                releaseAllNotes (0, noteOff);
            lastPpqEnd = -1.0e9;
        }
        if (hostPlaying)
            countInUntil = -1.0e18;
        wasInternal = internal;

        // a click in the piano roll ruler while playing: jump there (pattern mode)
        if (const double loc = locateRequest.exchange (-1.0); loc >= 0.0 && internal && ! hostPlaying
            && ! (songMode.load() && (songLengthSteps() > 0 || wasPlayingSong)))
        {
            releaseAllNotes (0, noteOff);
            stopSound = 1;          // what sounded fades out (also one-shot samples)
            internalPpq = loc * stepLengthPpq;
            countInUntil = -1.0e18;
            lastPpqEnd = -1.0e9;
            chasePending = true;
            playStartMs = juce::Time::getMillisecondCounterHiRes();
        }

        ppqPerSample = tempo / 60.0 / sampleRate;

        double ppqStart;
        if (hostPlaying)
            ppqStart = *pos->getPpqPosition();
        else if (internal)
            ppqStart = internalPpq;
        else
        {
            if (running)
                releaseAllNotes (0, noteOff);
            running = false;
            currentStep = -1;
            numClicks = 0;
            countingIn = false;
            if (! paused.load())
            {
                songEnded = false;
                wasPlayingSong = false;
                songPosStep = -1;
                for (auto& sl : songPosSlots) sl = -1;
                songPosPpq = -1.0f;
                patternPosSteps = -1.0f;
            }
            return;
        }

        // ignore tiny overlaps caused by host rounding so steps don't fire twice
        if (ppqStart < lastPpqEnd && ppqStart > lastPpqEnd - 1.0e-3)
            ppqStart = lastPpqEnd;
        // the host jumped backwards (loop / relocate): end all piano roll notes
        if (running && ppqStart < lastPpqEnd - 1.0e-3)
            releaseAllNotes (0, noteOff);

        running = true;
        const double ppqEnd = ppqStart + numSamples * ppqPerSample;
        blockPpq = ppqStart;
        lastPpqEnd = ppqEnd;
        if (! hostPlaying)
            internalPpq = ppqEnd;

        // metronome: a click on every beat (and always during the count-in)
        numClicks = 0;
        countingIn = ppqStart < countInUntil;
        if (metronome.load() || ppqStart < countInUntil)
            for (double beat = std::ceil (ppqStart); beat < ppqEnd && numClicks < (int) clicks.size(); beat += 1.0)
                if (metronome.load() || beat < countInUntil - 1.0e-9)
                {
                    const long long bi = (long long) std::llround (beat);
                    clicks[(size_t) numClicks++] = { juce::jlimit (0, numSamples - 1, (int) ((beat - ppqStart) / ppqPerSample)), ((bi % 4) + 4) % 4 == 0 };
                }
        // nothing plays during the count-in
        const double playFrom = juce::jmax (ppqStart, countInUntil);

        auto toOffset = [&] (double t) { return juce::jlimit (0, numSamples - 1, (int) ((t - ppqStart) / ppqPerSample)); };

        // piano roll note-offs that fall into this block
        for (int i = 0; i < numActive;)
        {
            auto& a = active[(size_t) i];
            if (a.offPpq < ppqEnd)
            {
                noteOff (a.mode, a.row, toOffset (juce::jmax (ppqStart, a.offPpq)), (int) a.id, a.targetPad);
                active[(size_t) i] = active[(size_t) --numActive];
            }
            else
                ++i;
        }

        // plays one pattern (steps + piano roll) for the ppq range [a, b); the pattern starts at 'origin'.
        // wrap = loop the pattern forever (pattern mode), otherwise it plays once (song mode)
        auto renderRange = [&] (int pattern, double origin, bool wrap, double a, double b, int tagOffset, bool updateStep = true)
        {
            a = juce::jmax (a, playFrom);
            if (pattern < 0 || pattern >= numPatterns || b <= a)
                return;
            const int len = juce::jlimit (1, maxSteps, length[(size_t) pattern].load());

            // steps (each one may be nudged up to half a step early or late)
            for (long long k = (long long) std::floor ((a - origin) / stepLengthPpq) - 1;; ++k)
            {
                const double base = origin + (double) k * stepLengthPpq;
                if (base - stepLengthPpq * 0.5 >= b)
                    break;
                if (! wrap && k >= len)
                    break;
                if (! wrap && k < 0)
                    continue;

                const int stp = wrap ? (int) (((k % len) + len) % len) : (int) k;
                if (updateStep && base >= a && base < b)
                    currentStep = stp;

                const double onGrid = base + swingOffsetSteps (pattern, k) * stepLengthPpq;
                for (int pad = 0; pad < numPads; ++pad)
                    if (auto v = getStep (pattern, pad, stp))
                    {
                        const double t = onGrid + getNudge (pattern, pad, stp) * 0.01 * stepLengthPpq;
                        if (t >= a && t < b)
                            stepHit (pad, (float) v / 127.0f, toOffset (t));
                    }
            }

            // piano roll note-ons
            if (auto* clip = audioClips[(size_t) pattern].get(); clip != nullptr && ! clip->notes.empty())
            {
                const double loopPpq = len * stepLengthPpq;
                const long long firstLoop = wrap ? (long long) std::floor ((a - origin) / loopPpq) : 0;
                const long long lastLoop = wrap ? (long long) std::floor ((b - origin) / loopPpq) : 0;

                for (long long loop = firstLoop; loop <= lastLoop; ++loop)
                    for (auto& n : clip->notes)
                    {
                        if (n.start >= (float) len)
                            continue;
                        double t = origin + loop * loopPpq + n.start * stepLengthPpq;
                        const double frac = n.start - std::floor (n.start);
                        if (frac < 1.0e-4)
                            t += swingOffsetSteps (pattern, (long long) std::floor (n.start)) * stepLengthPpq; // notes on the grid swing too
                        if (t < a || t >= b)
                            continue;

                        const double maxLenSteps = wrap ? (double) len : juce::jmax (0.05, (double) len - (double) n.start);
                        const double lenPpq = juce::jmin ((double) n.length, maxLenSteps) * stepLengthPpq;
                        const double offPpq = wrap ? (t + lenPpq * 0.995) : juce::jmin (origin + loopPpq, t + lenPpq * 0.995);
                        const int offset = toOffset (t);
                        const int tag = (int) (n.id & 0xffffff) + tagOffset; // tracks playing the same pattern get their own tags
                        noteOn ((int) n.kind, n.row, (float) n.velocity / 127.0f, offset, tag, clip->targetPad, 0.0);

                        if (numActive < (int) active.size())
                            active[(size_t) numActive++] = { (juce::uint32) tag, offPpq, (int) n.kind, n.row, clip->targetPad };
                        else
                            noteOff ((int) n.kind, n.row, offset, tag, clip->targetPad);
                    }
            }
        };

        if (songMode.load() && (songLengthSteps() > 0 || wasPlayingSong))  // an empty song plays the selected pattern (unless cleared while playing)
        {
            // SONG: the song steps play the scene; every scene track plays its patterns one after another
            const double total = songTotalPpq();
            const bool loopSong = songLoop.load();

            if (total <= 0.0 || (! loopSong && ppqStart >= total))
            {
                if (! songEnded)
                {
                    releaseAllNotes (0, noteOff);
                    if (stopSound.load() != 2)
                        stopSound = 1; // fade out every sounding pad and stop instruments, just like STOP
                    songEnded = true;
                }
                if (! hostPlaying)
                {
                    internalPlay = false; // the song is over
                    wasPlayingSong = false;
                }
                running = false;
                numClicks = 0;
                countingIn = false;
                currentStep = -1;
                songPosStep = -1;
                for (auto& sl : songPosSlots) sl = -1;
                patternPosSteps = -1.0f;
                songPosPpq = -1.0f;
            }
            else
            {
                songEnded = false;
                wasPlayingSong = true;
                songPosPpq = (float) (loopSong ? std::fmod (juce::jmax (0.0, ppqStart), total) : ppqStart); // for the SCENE timer
                std::array<int, numTracks> posSlots;
                posSlots.fill (-1);
                int posStep = ppqStart < 0.0 ? songStartStep.load() : -1;
                bool patternSet = false;
                int stepTrack = -1;
                const long long c0 = loopSong ? (long long) std::floor (juce::jmax (0.0, ppqStart) / total) : 0;
                const long long c1 = loopSong ? (long long) std::floor ((ppqEnd - 1.0e-9) / total) : 0;
                for (long long c = juce::jmax (0LL, c0); c <= c1; ++c)
                {
                    const double cycle = (double) c * total;
                    visitSong (ppqStart - cycle, ppqEnd - cycle, [&] (const SongSegment& sg)
                    {
                        const double segAbs = cycle + sg.start;
                        const double a = juce::jmax (ppqStart, segAbs), b = juce::jmin (ppqEnd, segAbs + sg.length);
                        if (ppqStart >= segAbs && ppqStart < segAbs + sg.length)
                        {
                            posStep = sg.songStep;
                            if (sg.track >= 0)
                                posSlots[(size_t) sg.track] = sg.slot;
                            if (sg.pattern >= 0 && ! patternSet)
                            {
                                currentPattern = sg.pattern; // the pattern windows follow the song (first track)
                                patternPosSteps = (float) ((ppqStart - segAbs) / stepLengthPpq);
                                stepTrack = sg.track;
                                patternSet = true;
                            }
                        }
                        if (a < b)
                        {
                            const bool updateStep = sg.pattern >= 0 && (stepTrack < 0 || sg.track == stepTrack);
                            if (updateStep && stepTrack < 0)
                                stepTrack = sg.track;
                            renderRange (sg.pattern, segAbs, false, a, b, juce::jmax (0, sg.track) << 24, updateStep);
                        }
                    });
                }
                songPosStep = posStep;
                for (int t = 0; t < numTracks; ++t)
                    songPosSlots[(size_t) t] = posSlots[(size_t) t];
            }
        }
        else
        {
            const int pattern = currentPattern.load();
            const int len = juce::jlimit (1, maxSteps, length[(size_t) pattern].load());
            const double s = ppqStart / stepLengthPpq;
            if (chasePending && ppqStart >= countInUntil)
            {
                // started / jumped into the middle of piano roll notes: they play from that point
                chasePending = false;
                const double at = std::fmod (std::fmod (s, (double) len) + len, (double) len);
                if (auto* clip = audioClips[(size_t) pattern].get(); clip != nullptr)
                    for (auto& n : clip->notes)
                    {
                        const double end = juce::jmin ((double) n.start + (double) n.length, (double) len);
                        if ((double) n.start >= at - 1.0e-6 || end <= at + 1.0e-6)
                            continue;
                        const double into = (at - (double) n.start) * stepLengthPpq / ppqPerSample; // samples since its start
                        const int tag = (int) (n.id & 0xffffff);
                        noteOn ((int) n.kind, n.row, (float) n.velocity / 127.0f, 0, tag, clip->targetPad, into);
                        if (numActive < (int) active.size())
                            active[(size_t) numActive++] = { (juce::uint32) tag, ppqStart + (end - at) * stepLengthPpq * 0.995, (int) n.kind, n.row, clip->targetPad };
                    }
            }
            patternPosSteps = (float) std::fmod (std::fmod (s, (double) len) + len, (double) len);
            songPosStep = -1;
            for (auto& sl : songPosSlots) sl = -1;
            songPosPpq = -1.0f;
            renderRange (pattern, 0.0, true, ppqStart, ppqEnd, 0);
        }

        positionStampMs = juce::Time::getMillisecondCounterHiRes();
        stepsPerMs = (float) (tempo / 60000.0 / stepLengthPpq);

        // note-offs of notes that start and end inside this block
        for (int i = 0; i < numActive;)
        {
            auto& a = active[(size_t) i];
            if (a.offPpq < ppqEnd)
            {
                noteOff (a.mode, a.row, toOffset (juce::jmax (ppqStart, a.offPpq)), (int) a.id, a.targetPad);
                active[(size_t) i] = active[(size_t) --numActive];
            }
            else
                ++i;
        }
    }

    /** True when a pattern has no steps (within its length) and no piano roll notes. */
    bool isPatternEmpty (int pattern) const
    {
        if (pattern < 0 || pattern >= numPatterns) return true;
        const int len = juce::jlimit (1, maxSteps, length[(size_t) pattern].load());
        for (int pad = 0; pad < numPads; ++pad)
            for (int st = 0; st < len; ++st)
                if (getStep (pattern, pad, st) > 0) return false;
        const juce::SpinLock::ScopedTryLockType tl (clipLock);
        if (! tl.isLocked()) return false;
        auto c = clips[(size_t) pattern];
        return c == nullptr || c->notes.empty();
    }

    /** Writes a live pad hit into the current step pattern (when recording). */
    void recordHit (int pad, float velocity, int sampleOffset)
    {
        if (! recording.load() || ! running || wasPlayingSong)
            return;

        const int pattern = currentPattern.load();
        const int len = juce::jlimit (1, maxSteps, length[(size_t) pattern].load());
        const double ppq = blockPpq + sampleOffset * ppqPerSample;
        if (ppq < countInUntil - stepLengthPpq * 0.5)
            return; // still counting in
        const long long k = std::llround (ppq / stepLengthPpq);
        const int step = (int) (((k % len) + len) % len);
        setStep (pattern, pad, step, (juce::uint8) juce::jlimit (1, 127, (int) (velocity * 127.0f)));
    }

    // ---- live recording into the piano roll (audio thread -> fifo -> message thread) ----
    struct RecordedNote { int pattern; int row; float start; float length; juce::uint8 velocity; juce::uint8 kind; };

    /** row: pad (drum) or MIDI note (melodic, from chromatic MIDI). */
    void recordPianoNoteOn (int row, float velocity, int sampleOffset, bool melodic)
    {
        if (! pianoRecording.load() || ! running || wasPlayingSong || row < 0 || row > 127)
            return;
        if (blockPpq + sampleOffset * ppqPerSample < countInUntil - stepLengthPpq * 0.5)
            return; // still counting in
        toMelodicIfTarget (row, melodic);
        held[melodic ? 1 : 0][(size_t) row] = { true, blockPpq + sampleOffset * ppqPerSample, (juce::uint8) juce::jlimit (1, 127, (int) (velocity * 127.0f)) };
    }

    void recordPianoNoteOff (int row, int sampleOffset, bool melodic)
    {
        toMelodicIfTarget (row, melodic);
        if (row < 0 || row > 127 || ! held[melodic ? 1 : 0][(size_t) row].down)
            return;
        auto& h = held[melodic ? 1 : 0][(size_t) row];
        h.down = false;
        if (! running || wasPlayingSong)
            return;

        const int pattern = currentPattern.load();
        const int len = juce::jlimit (1, maxSteps, length[(size_t) pattern].load());
        const double loopSteps = len;
        const double startSteps = h.startPpq / stepLengthPpq;
        double lengthSteps = (blockPpq + sampleOffset * ppqPerSample - h.startPpq) / stepLengthPpq;
        lengthSteps = juce::jlimit (0.05, loopSteps, lengthSteps);
        const double inLoop = std::fmod (std::fmod (startSteps, loopSteps) + loopSteps, loopSteps);

        auto w = recordFifo.write (1);
        w.forEach ([&] (int i) { recorded[(size_t) i] = { pattern, row, (float) inLoop, (float) lengthSteps, h.velocity, (juce::uint8) (melodic ? 1 : 0) }; });
    }

    /** Message thread: collects notes recorded since the last call. */
    std::vector<RecordedNote> takeRecordedNotes()
    {
        std::vector<RecordedNote> out;
        auto r = recordFifo.read (recordFifo.getNumReady());
        r.forEach ([&] (int i) { out.push_back (recorded[(size_t) i]); });
        return out;
    }

    double getSamplesPerStep() const noexcept { return ppqPerSample > 0.0 ? stepLengthPpq / ppqPerSample : sampleRate * 0.125; }
    bool isRunning() const noexcept { return running; }
    /** Audio thread, after process(): where this block started (quarter notes) and its speed. */
    double getBlockPpq() const noexcept { return blockPpq; }
    double getPpqPerSampleNow() const noexcept { return ppqPerSample; }
    /** Audio thread, after process(): sample offset of the next beat in this block, -1 if none / stopped. */
    int nextBeatOffset (int numSamples) const noexcept
    {
        if (! running || ppqPerSample <= 0.0) return -1;
        const double beat = std::ceil (blockPpq - 1.0e-9);
        const int off = (int) std::llround ((beat - blockPpq) / ppqPerSample);
        return off >= 0 && off < numSamples ? off : -1;
    }
    /** Play position inside the current pattern, in steps (for the piano roll playhead), -1 when stopped. */
    /** Where the music is that you HEAR right now, in steps of the current pattern: the audio thread's
        position moved on by the time since that block, minus the delay to the speakers (plug-ins + sound card).
        Smooth (not only once per audio block) and in time with the metronome you hear. */
    double getPlayPositionSteps() const noexcept
    {
        if (! running)
            return -1.0;
        const double p = (double) patternPosSteps.load();
        if (p < 0.0)
            return p;
        const double now = juce::Time::getMillisecondCounterHiRes();
        const double latencyMs = (double) displayLatencySamples.load() / juce::jmax (1.0, sampleRate) * 1000.0;
        if (now - playStartMs.load() < latencyMs)
            return p; // the first notes are still on their way to the speakers
        const double elapsed = juce::jlimit (0.0, 200.0, now - positionStampMs.load()); // a stalled audio thread: don't run away
        double pos = p + (double) stepsPerMs.load() * (elapsed - latencyMs);
        const int len = juce::jlimit (1, maxSteps, length[(size_t) juce::jlimit (0, numPatterns - 1, currentPattern.load())].load());
        if (songPosPpq.load() >= 0.0f)
            return juce::jlimit (0.0, (double) len, pos); // SONG: the position inside this song step's pattern
        pos = std::fmod (pos, (double) len);
        return pos < 0.0 ? pos + len : pos;
    }
    std::atomic<int> displayLatencySamples { 0 };

    //==============================================================================
    // SONG: the scene has up to 4 tracks of 128 pattern slots (the tracks play at the same time,
    // the patterns of a track one after another); the song plays the scene on its active steps,
    // each track can be switched on / off per song step (one SONG row per track).
    static constexpr int numTracks = 4, slotsPerScene = 128, maxSongSteps = 64;
    struct SongSegment { double start = 0.0, length = 0.0; int pattern = -1, songStep = -1, slot = -1, track = -1; };

    int getSceneSlot (int track, int slot) const { return sceneSlots[(size_t) track][(size_t) slot].load(); }
    void setSceneSlot (int track, int slot, int pattern) { sceneSlots[(size_t) track][(size_t) slot] = (juce::int8) juce::jlimit (-1, numPatterns - 1, pattern); }
    /** 0 = the track plays on this song step, -1 = off. */
    int getSongStep (int step, int track = 0) const { return songSteps[(size_t) track][(size_t) step].load(); }
    void setSongStep (int step, int value, int track = 0) { songSteps[(size_t) track][(size_t) step] = (juce::int8) (value >= 0 ? 0 : -1); }
    /** Number of scene tracks in use (1..4); hidden tracks don't play. */
    int getNumTracks() const { return juce::jlimit (1, numTracks, usedTracks.load()); }

    bool isSongStepActive (int step) const
    {
        for (int t = 0; t < getNumTracks(); ++t)
            if (getSongStep (step, t) >= 0) return true;
        return false;
    }

    /** Length of a scene track in steps (its patterns one after another). */
    int trackLengthSteps (int track) const
    {
        int total = 0;
        for (int sl = 0; sl < slotsPerScene; ++sl)
            if (const int p = getSceneSlot (track, sl); p >= 0)
                total += juce::jlimit (1, maxSteps, length[(size_t) p].load());
        return total;
    }

    /** Length of the scene = its longest track (empty scene = 1 bar), in quarter notes. */
    double sceneLengthPpq() const
    {
        int longest = 0;
        for (int t = 0; t < getNumTracks(); ++t)
            longest = juce::jmax (longest, trackLengthSteps (t));
        return longest > 0 ? longest * stepLengthPpq : 4.0;
    }

    /** Number of song steps (up to the last one that is set). */
    int songLengthSteps() const
    {
        for (int st = maxSongSteps; --st >= 0;)
            if (isSongStepActive (st)) return st + 1;
        return 0;
    }

    double songStepLengthPpq (int step, double sceneLen) const { return isSongStepActive (step) ? sceneLen : 4.0; }

    double songTotalPpq() const
    {
        const double sceneLen = sceneLengthPpq();
        double pos = 0.0;
        for (int st = 0, last = songLengthSteps(); st < last; ++st)
            pos += songStepLengthPpq (st, sceneLen);
        return pos;
    }

    /** Where PLAY SONG starts: the start marker's song step (quarter notes). */
    double songStartPpq() const
    {
        const double sceneLen = sceneLengthPpq();
        const int last = songLengthSteps(), from = songStartStep.load();
        if (from <= 0 || from >= last) return 0.0;
        double pos = 0.0;
        for (int st = 0; st < from; ++st)
            pos += songStepLengthPpq (st, sceneLen);
        return pos;
    }

    /** Calls fn (SongSegment) for every pattern (and every bar of silence) that overlaps [a, b). Returns the song length. */
    template <typename Fn>
    double visitSong (double a, double b, Fn&& fn) const
    {
        const double sceneLen = sceneLengthPpq();
        const int last = songLengthSteps(), tracks = getNumTracks();
        double pos = 0.0;
        for (int st = 0; st < last; ++st)
        {
            const bool any = isSongStepActive (st);
            const double stepLen = any ? sceneLen : 4.0;
            if (pos < b && pos + stepLen > a)
            {
                if (! any)
                    fn (SongSegment { pos, 4.0, -1, st, -1, -1 }); // a bar of silence
                else
                    for (int t = 0; t < tracks; ++t)
                    {
                        if (getSongStep (st, t) < 0) continue;
                        double p = pos;
                        for (int sl = 0; sl < slotsPerScene && p < b; ++sl)
                            if (const int pat = getSceneSlot (t, sl); pat >= 0)
                            {
                                const double len = juce::jlimit (1, maxSteps, length[(size_t) pat].load()) * stepLengthPpq;
                                if (p + len > a)
                                    fn (SongSegment { p, len, pat, st, sl, t });
                                p += len;
                            }
                    }
            }
            pos += stepLen;
        }
        return pos;
    }

    /** The whole song as a list of segments (message thread). */
    int buildSong (std::vector<SongSegment>& out, double& total) const
    {
        out.clear();
        total = visitSong (-1.0e18, 1.0e18, [&] (const SongSegment& sg) { out.push_back (sg); });
        return (int) out.size();
    }

    juce::ValueTree songToValueTree() const
    {
        juce::ValueTree t ("SONG");
        t.setProperty ("mode", songMode.load(), nullptr);
        t.setProperty ("loop", songLoop.load(), nullptr);
        t.setProperty ("slots", slotsPerScene, nullptr);
        t.setProperty ("tracks", getNumTracks(), nullptr);
        t.setProperty ("start", songStartStep.load(), nullptr);
        for (int tr = 0; tr < numTracks; ++tr)
        {
            juce::StringArray sc, so;
            for (int sl = 0; sl < slotsPerScene; ++sl)
                sc.add (juce::String (getSceneSlot (tr, sl)));
            for (int st = 0; st < maxSongSteps; ++st)
                so.add (juce::String (getSongStep (st, tr)));
            const juce::String suffix = tr == 0 ? juce::String() : juce::String (tr);
            t.setProperty ("scenes" + suffix, sc.joinIntoString (","), nullptr);
            t.setProperty ("song" + suffix, so.joinIntoString (","), nullptr);
        }
        return t;
    }

    void songFromValueTree (const juce::ValueTree& t)
    {
        resetSong();
        if (! t.isValid()) return;
        songMode = (bool) t.getProperty ("mode", false);
        songLoop = (bool) t.getProperty ("loop", false);
        usedTracks = juce::jlimit (1, numTracks, (int) t.getProperty ("tracks", 1));
        songStartStep = juce::jlimit (0, maxSongSteps - 1, (int) t.getProperty ("start", 0));
        const int stride = (int) t.getProperty ("slots", 8); // older projects had 8 slots per scene
        for (int tr = 0; tr < numTracks; ++tr)
        {
            const juce::String suffix = tr == 0 ? juce::String() : juce::String (tr);
            auto sc = juce::StringArray::fromTokens (t.getProperty ("scenes" + suffix).toString(), ",", {});
            for (int i = 0; i < juce::jmin (sc.size(), stride, (int) slotsPerScene); ++i)
                setSceneSlot (tr, i, sc[i].getIntValue());
            auto so = juce::StringArray::fromTokens (t.getProperty ("song" + suffix).toString(), ",", {});
            for (int i = 0; i < juce::jmin (so.size(), (int) maxSongSteps); ++i)
                setSongStep (i, so[i].getIntValue(), tr); // older projects: any scene number = on
        }
    }

    void resetSong()
    {
        for (auto& sc : sceneSlots) for (auto& sl : sc) sl = -1;
        for (auto& tr : songSteps) for (auto& st : tr) st = -1;
        setSceneSlot (0, 0, 0); // the scene starts with pattern 1
        songMode = false;
        songLoop = false;
        usedTracks = 1;
        songStartStep = 0;
    }

    // ---- swing per pattern ----
    /** Swing in steps for step k of a pattern: 1/16 grid shifts every 2nd 16th by up to half a step,
        1/8 grid shifts every 2nd 8th by up to one step. */
    double swingOffsetSteps (int pattern, long long k) const
    {
        if (pattern < 0 || pattern >= numPatterns) return 0.0;
        const double amount = juce::jlimit (0.0f, 1.0f, patternSwing[(size_t) pattern].load());
        if (amount <= 0.0) return 0.0;
        if (swingGrid[(size_t) pattern].load() == 1)
            return ((k % 4) + 4) % 4 == 2 ? amount : 0.0;
        return (k & 1) != 0 ? amount * 0.5 : 0.0;
    }
    std::array<std::atomic<float>, numPatterns> patternSwing; // 0..1
    std::array<std::atomic<int>, numPatterns> swingGrid;      // 0 = 1/16, 1 = 1/8

    /** Pattern colours chosen in the SCENE window (0 = default colour). Message thread. */
    std::array<juce::uint32, numPatterns> patternColours;

    /** Pattern names (RENAME in the SCENE window); empty = "P1", "P2" ... (message thread). */
    std::array<juce::String, numPatterns> patternNames;
    juce::String getPatternLabel (int pattern) const
    {
        if (pattern < 0 || pattern >= numPatterns) return "-";
        return patternNames[(size_t) pattern].isNotEmpty() ? patternNames[(size_t) pattern] : "P" + juce::String (pattern + 1);
    }

    std::atomic<bool> songMode { false }, songLoop { false };
    std::atomic<bool> restartRequested { false }; // internal clock back to the start
    std::atomic<bool> paused { false }, resumeFromPause { false };

    // ---- transport (message thread) ----
    /** PLAY of the sampler: the selected pattern (step sequencer + piano roll) loops, independent of the song. */
    void playPattern()
    {
        if (paused.exchange (false) && ! songMode.load()) { resumeFromPause = true; internalPlay = true; return; } // resume after PAUSE
        resumeFromPause = false;
        songMode = false; restartRequested = true; internalPlay = true;
    }
    /** PLAY SONG of the SCENE window. */
    void playSong() { paused = false; resumeFromPause = false; songMode = true; restartRequested = true; internalPlay = true; }
    void stopPlayback() { paused = false; resumeFromPause = false; internalPlay = false; }

    /** The STOP key / space bar. Once: the sequencer stops and what sounds fades out with each pad's
        RELEASE. Twice quickly (like an MPC): everything is cut at once, effect tails too. */
    static constexpr juce::uint32 doubleStopMs = 450;
    void stopPressed()
    {
        const auto now = juce::Time::getMillisecondCounter();
        const bool second = now - lastStopMs < doubleStopMs;
        lastStopMs = now;
        stopPlayback();
        if (second)
        {
            stopSound = 2;
            ++hardStops;
        }
        else if (stopSound.load() != 2)
            stopSound = 1;
    }
    /** True right after a STOP: a second press of the space bar is then a hard stop, not PLAY. */
    bool justStopped() const { return juce::Time::getMillisecondCounter() - lastStopMs < doubleStopMs; }
    std::atomic<int> stopSound { 0 };   // 1 = release what sounds, 2 = cut it (the processor takes it)
    std::atomic<int> hardStops { 0 };   // counts double-STOPs (the editor then clears the effect tails)

    /** Piano roll ruler: where PLAY starts in the pattern (steps), and a jump while playing. */
    std::atomic<double> cueSteps { 0.0 };
    void locateTo (double steps)
    {
        steps = juce::jmax (0.0, steps);
        cueSteps = steps;
        if (internalPlay.load()) locateRequest = steps;
    }
    std::atomic<double> locateRequest { -1.0 };
    /** PAUSE: stops, the next PLAY carries on from the same place. */
    void pausePlayback()
    {
        if (! internalPlay.load()) return;
        paused = true;
        internalPlay = false;
        if (stopSound.load() != 2)
            stopSound = 1; // fade out sounding pads (including one-shots) on pause
    }
    /** PLAY after PAUSE (pattern or song, whichever was paused). */
    void resumePlayback()
    {
        if (! paused.exchange (false)) return;
        resumeFromPause = true;
        internalPlay = true;
    }
    bool isPaused() const { return paused.load(); }
    /** Space bar / PLAY button toggle for the sampler. */
    void togglePatternPlay()
    {
        if (internalPlay.load() || justStopped()) stopPressed(); // the second tap = hard stop
        else if (paused.load()) resumePlayback();
        else playPattern();
    }
    bool isPlayingSong() const { return internalPlay.load() && songMode.load() && songLengthSteps() > 0; }
    bool isPlayingPattern() const { return internalPlay.load() && ! isPlayingSong(); }
    std::atomic<int> songPosStep { -1 };
    std::array<std::atomic<int>, numTracks> songPosSlots { -1, -1, -1, -1 }; // slot playing on each track, -1 = none
    std::atomic<int> usedTracks { 1 };    // SCENE tracks shown / played
    std::atomic<int> songStartStep { 0 }; // start marker of PLAY SONG

    // ---- metronome (audio thread fills clicks[] in process()) ----
    std::atomic<bool> metronome { false };
    std::atomic<int> countInBars { 0 };   // bars of clicks before recording starts (0 = no count-in)
    std::atomic<float> metronomeLevel { 0.5f };
    struct Click { int offset; bool downbeat; };
    std::array<Click, 16> clicks {};
    int numClicks = 0;
    std::atomic<bool> countingIn { false };
    bool justRestarted = false; // audio thread: the internal clock started from the top in this block
    std::atomic<float> songPosPpq { -1.0f };   // position in the song (quarter notes), -1 when the song isn't playing

    std::atomic<int> currentPattern { 0 };
    std::atomic<int> currentStep { -1 };
    std::atomic<bool> internalPlay { false };
    std::atomic<bool> syncToHost { true };
    std::atomic<bool> recording { false };       // step sequencer REC
    std::atomic<bool> pianoRecording { false };  // piano roll REC
    std::atomic<float> bpm { 90.0f };
    std::atomic<float> effectiveBpm { 90.0f };
    std::array<std::atomic<int>, numPatterns> length;

private:
    struct ActiveNote { juce::uint32 id; double offPpq; int mode; int row; int targetPad; };
    struct Held { bool down = false; double startPpq = 0.0; juce::uint8 velocity = 100; };

    /** The piano roll shows the melodic part: a hit on its target pad (pad / computer key) is recorded
        as a melodic note at C3 (original pitch), so it appears in the melodic view. */
    void toMelodicIfTarget (int& row, bool& melodic) const
    {
        if (melodic) return;
        if (auto* clip = audioClips[(size_t) juce::jlimit (0, numPatterns - 1, currentPattern.load())].get())
            if (clip->mode == NoteClip::melodic && row == clip->targetPad)
            {
                row = 60;
                melodic = true;
            }
    }

    void syncClips()
    {
        const int v = clipVersion.load();
        if (v == lastClipVersion)
            return;
        const juce::SpinLock::ScopedTryLockType tl (clipLock);
        if (! tl.isLocked())
            return;
        for (size_t i = 0; i < clips.size(); ++i)
            audioClips[i] = clips[i];
        lastClipVersion = v;
    }

    template <typename NoteOff>
    void releaseAllNotes (int offset, NoteOff&& noteOff)
    {
        for (int i = 0; i < numActive; ++i)
            noteOff (active[(size_t) i].mode, active[(size_t) i].row, offset, (int) active[(size_t) i].id, active[(size_t) i].targetPad);
        numActive = 0;
    }

    std::array<std::array<std::array<std::atomic<juce::uint8>, maxSteps>, numPads>, numPatterns> steps;
    std::array<std::array<std::array<std::atomic<juce::int8>, maxSteps>, numPads>, numPatterns> nudges;
    std::array<std::array<std::atomic<juce::int8>, slotsPerScene>, numTracks> sceneSlots;
    std::array<std::array<std::atomic<juce::int8>, maxSongSteps>, numTracks> songSteps;
    std::atomic<float> patternPosSteps { -1.0f };
    std::atomic<double> positionStampMs { 0.0 }, playStartMs { 0.0 }; // when patternPosSteps was computed / playback started
    std::atomic<float> stepsPerMs { 0.0f };

    // piano roll clips: message thread side (guarded) and the audio thread's copy
    mutable juce::SpinLock clipLock;
    std::array<NoteClip::Ptr, numPatterns> clips;
    std::array<NoteClip::Ptr, numPatterns> audioClips;
    juce::ReferenceCountedArray<NoteClip> clipPool; // message thread: keeps clips alive so the audio thread never frees one
    std::atomic<int> clipVersion { 0 };
    int lastClipVersion = -1;
    juce::uint32 nextNoteId = 0;

    std::array<ActiveNote, 512> active {};
    int numActive = 0;

    std::array<std::array<Held, 128>, 2> held {};
    juce::AbstractFifo recordFifo { 512 };
    std::array<RecordedNote, 512> recorded {};

    double sampleRate = 44100.0;
    double internalPpq = 0.0, blockPpq = 0.0, ppqPerSample = 0.0, lastPpqEnd = -1.0e9;
    double countInUntil = -1.0e18; // ppq where the count-in ends
    bool chasePending = false;     // audio thread: start the notes that span the play position
    juce::uint32 lastStopMs = 0;   // message thread: for the double STOP
    bool running = false, wasInternal = false;
    bool songEnded = false, wasPlayingSong = false;
};
} // namespace rz

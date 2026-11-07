#pragma once
// Non-destructive note edits. The audio and the analysis never change; each note carries a few numbers, and the
// edited pitch curve is worked out from them:
//
//   centre'   = centre + shift, then pulled toward the scale's nearest centre by centerCorrection (0..1)
//   curve'(t) = centre' + driftPreserve * drift(t) + ornamentPreserve * ornament(t)
//
// where the curve inside a note = centre + drift (the slow part: scoops, slides, slow wandering) + ornament (the fast
// part: vibrato, trills). The split uses a moving average over `slowSeconds`.
//
// Between two touching (legato) notes there is a transition. It is rebuilt, not cross-faded: the singer's own slide
// (its shape as progress 0..1 from the first centre to the second, overshoot included) is stretched onto the new
// interval, so a note moved far still glides like a voice and never steps in the middle. Its length = the sung one x
// (new interval / sung interval) ^ 0.75 (a wider leap takes a bit longer, its steepest point stays near the sung one;
// with no sung slide a natural length for the interval), times the note's `transition`
// (F2: drag the transition handle). A transition never reaches past 45% of either note, so a note's body depends
// only on its own edit.
//
// Uncertain notes (low confidence) are never changed by the automatic macros; a person can still edit them by hand.
#include "mspitch/analysis/Notes.h"
#include "mspitch/analysis/Sibilants.h"
#include "mspitch/analysis/Breaths.h"
#include "mspitch/tuning/Scale.h"
#include <optional>
#include <string>
#include <vector>

namespace mspitch
{
    struct NoteEdit
    {
        int firstFrame = -1;                // which analysed note (its first frame is its key)
        double shiftCents = 0.0;            // F2 Pitch: the user's move
        double centerCorrection = 0.0;      // 0..1: pull toward the nearest scale centre (after the shift)
        double driftPreserve = 1.0;         // F4 Drift: 1 = keep the slow movement, 0 = flat
        double ornamentPreserve = 1.0;      // F3 Vibrato: 1 = keep, 0 = none, up to 2 = twice as deep
        double formantCents = 0.0;          // F5 (audio in stage 2b)
        double gainDb = 0.0;                // F6 (audio in stage 2b)
        double transition = 1.0;            // the transition INTO this note from a touching previous note: length x (0.25 .. 4)

        bool isIdentity() const;
    };

    // F8 Sibilant: one detected sibilant's own level (it is never pitch-shifted)
    struct SibilantEdit
    {
        int firstFrame = -1;                // which detected sibilant (its first frame is its key)
        double gainDb = 0.0;
    };

    struct EditParams
    {
        double slowSeconds = 0.2;           // the drift / ornament split (longer than one vibrato period)
        double transitionMinSide = 0.012;   // a transition half never shorter than this (seconds)
        double transitionMaxSung = 0.08;    // the sung slide is measured up to this far on each side of the boundary
        double transitionBase = 0.015;      // natural half length (no sung slide) = base + perSemitone * |new interval| / 100
        double transitionPerSemitone = 0.006;
        double transitionStretch = 0.75;    // sung half length x (new interval / sung interval) ^ this
        double transitionMaxShare = 0.45;   // a transition half takes at most this share of its note
        double uncertainBelow = 0.35;       // notes with a lower mean confidence are "uncertain"
    };

    struct EditedCurve
    {
        std::vector<double> cents;          // per F0 frame: the edited pitch (0 where unvoiced)
        std::vector<double> shift;          // per F0 frame: edited - original, cents (the pitch shifter's input)
        std::vector<double> formant;        // per F0 frame: formant shift, cents
        std::vector<double> gainDb;         // per F0 frame
    };

    // where the transition between notes[i] and notes[i + 1] lies (frames), for the editor's handle
    struct Transition
    {
        bool legato = false;                // false: a gap between the notes, nothing to join
        int boundary = -1, first = -1, last = -1;   // the frames the transition covers: [first, last]
        double seconds = 0.0;               // its length
        double factor = 1.0;                // the note's `transition`
    };

    class NoteEdits
    {
    public:
        std::vector<NoteEdit> edits;        // only notes that were touched
        std::vector<SibilantEdit> sibilants;    // only sibilants that were touched

        NoteEdit get (const Note& n) const;                 // the note's edit (identity if untouched)
        void set (const NoteEdit& e);                       // stores it (drops it again when it is identity)
        void clear() { edits.clear(); sibilants.clear(); breaths.clear(); }
        bool empty() const { return edits.empty() && sibilants.empty() && breaths.empty(); }

        double sibilantGain (const Sibilant& s) const;
        void setSibilantGain (const Sibilant& s, double gainDb);
        // the sibilants' levels into a rendered curve, and which frames the renderer must leave as they are
        // (the sibilants, `padSeconds` wider on each side)
        void applySibilants (EditedCurve& curve, const SibilantTrack& sib, double hopSeconds) const;

        // F7 Breath: each detected breath's own level. Never removed: -24 dB at most; the change fades in / out over
        // `rampSeconds` around the breath, so the edges stay soft
        std::vector<SibilantEdit> breaths;     // (same shape: the breath's first frame, its gain)
        static constexpr double breathFloorDb = -24.0, breathMaxDb = 6.0;
        double breathGain (const Breath& b) const;
        void setBreathGain (const Breath& b, double gainDb);
        void applyBreaths (EditedCurve& curve, const std::vector<Breath>& br, double hopSeconds, double rampSeconds = 0.015) const;
        static std::vector<bool> protectedFrames (const SibilantTrack& sib, size_t frames, double hopSeconds, double padSeconds = 0.005);

        // the centre after the edit (what the blob shows)
        double editedCentre (const Note& n, const Scale& scale) const;

        Transition transitionAt (const F0Track& track, const std::vector<Note>& notes, size_t i, const Scale& scale, const EditParams& p = {}) const;

        EditedCurve apply (const F0Track& track, const std::vector<Note>& notes, const Scale& scale, const EditParams& p = {}) const;

        // "Correct pitch": every certain note (or only `only`) gets this centre correction and drift; uncertain ones stay
        void correctPitch (const std::vector<Note>& notes, double centerCorrection, double driftPreserve,
                           const std::vector<int>& only = {}, const EditParams& p = {});

        std::string toJson() const;
        static std::optional<NoteEdits> fromJson (const std::string& json, std::string* error = nullptr);
    };

    // an undo / redo history of whole edit states (small: only touched notes are stored)
    class EditHistory
    {
    public:
        void push (const NoteEdits& before) { past.push_back (before); future.clear(); if (past.size() > 500) past.erase (past.begin()); }
        bool canUndo() const { return ! past.empty(); }
        bool canRedo() const { return ! future.empty(); }
        NoteEdits undo (const NoteEdits& now) { future.push_back (now); auto s = past.back(); past.pop_back(); return s; }
        NoteEdits redo (const NoteEdits& now) { past.push_back (now); auto s = future.back(); future.pop_back(); return s; }
    private:
        std::vector<NoteEdits> past, future;
    };
}

#pragma once

#include "ol/text.hpp"
#include "ol/types.hpp"

namespace ol {

/* One line of the note. */
struct NoteRow {
    char name[56];
    char buttons[72];
    bool below; /* belongs to the mod above it */
};

/* What shortcuts.txt says, for the mods that are there. */
struct Note {
    static constexpr int32_t mostRows = 40;

    uint32_t hold;  /* the buttons that show it, all of them together */
    int32_t middle; /* where its middle is, in percent of the screen from the top */
    int32_t size;   /* in percent */
    int32_t count;
    NoteRow rows[mostRows];
};

/*
 * Memory that the loader and the core both have. The core writes log lines, which the loader puts into a file. The
 * loader writes the note, also while the game runs.
 */
struct SharedBlock {
    static constexpr uint32_t expectedMagic = 0x4D53484F;
    static constexpr int32_t logLineCount = 8;
    static constexpr int32_t logLineSize = 256;

    uint32_t magic;
    volatile uint32_t logTail; /* count of lines written; the slot is index % logLineCount */
    char logLines[logLineCount][logLineSize];
    volatile uint32_t noteSequence; /* odd while the loader is writing */
    Note note;
    uint64_t previousRender;   /* what the game's drawing slot held before: the game's own routine or another mod's */
    volatile uint64_t laterRender; /* a mod that went in later and leads here itself, or 0; see goLast in the loader */
    volatile uint32_t padSeen; /* whether each hook has run */
    volatile uint32_t renderSeen;

    void log(const char *message);
    void setNote(const Note &next);
    /* Returns false while it is being written. */
    bool getNote(Note &out, uint32_t &sequence) const;
};

} // namespace ol

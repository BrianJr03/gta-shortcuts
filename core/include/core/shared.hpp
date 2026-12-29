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
    uint32_t openers; /* each of these opens a mod's menu together with the ones above, and the note goes away for it */
    int32_t middle; /* where its middle is, in percent of the screen from the top */
    int32_t size;   /* in percent */
    int32_t count;
    NoteRow rows[mostRows];
};

/* What GTA Sliders says about itself, for its menu. The loader asks it over the PS5's own network address. */
struct BodyState {
    static constexpr int32_t people = 2; /* Lucia, Jason */
    static constexpr int32_t mostGroups = 8;
    static constexpr int32_t mostControls = 40;
    static constexpr int32_t mostPresets = 56;

    struct Control {
        char name[28];
        int16_t group;
        int16_t least; /* percent; the most is 150 */
    };
    struct Preset {
        char name[28];
        int32_t who;
        int32_t id; /* what GTA Sliders calls it */
        int32_t isOwn; /* the person saved it */
        int16_t sliders[mostControls];
    };

    int32_t isOn;    /* it answers, and its menu is switched on */
    int32_t playing; /* who is played, or -1 */
    int32_t showsOwn;
    int32_t keeps; /* applies the sliders again by itself */
    int32_t groupCount;
    int32_t controlCount;
    int32_t presetCount;
    int32_t mostOwn; /* own presets for each of the two; 0 when this GTA Sliders has none */
    char groups[mostGroups][28];
    Control controls[mostControls];
    Preset presets[mostPresets];
    int16_t sliders[people][mostControls];
    int8_t have[people][mostControls]; /* 0: this body has no such control */
    char text[160];
};

enum class BodyAsk : uint32_t { None, Set, Preset, Reset, Reapply, ShowOwn, Keep, Save };

/* From the core to the loader. `asked` changes last, and only when the one before has its answer. */
struct BodyRequest {
    volatile uint32_t asked; /* counts them */
    BodyAsk what;
    int32_t numbers[3];
    volatile uint32_t answered; /* the loader's: by then it has given the new state */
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
    volatile uint32_t bodySequence; /* odd while the loader is writing */
    BodyState body;
    BodyRequest bodyRequest;
    uint64_t previousRender;   /* what the game's drawing slot held before: the game's own routine or another mod's */
    volatile uint64_t laterRender; /* a mod that went in later and leads here itself, or 0; see goLast in the loader */
    volatile uint32_t padSeen; /* whether each hook has run */
    volatile uint32_t renderSeen;

    void log(const char *message);
    void setNote(const Note &next);
    /* Returns false while it is being written. */
    bool getNote(Note &out, uint32_t &sequence) const;
    void setBody(const BodyState &next);
    bool getBody(BodyState &out, uint32_t &sequence) const;
};

} // namespace ol

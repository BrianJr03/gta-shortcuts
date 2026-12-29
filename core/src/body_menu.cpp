#include "core/body_menu.hpp"

#include "core/atomic.hpp"
#include "core/buttons.hpp"
#include "core/host.hpp"
#include "ol/log.hpp"

namespace ol {

namespace {

constexpr uint32_t openHeld = buttons::r1; /* then D-pad down */
constexpr uint32_t openPressed = buttons::padDown;
constexpr uint32_t menuButtons = buttons::padUp | buttons::padDown | buttons::padLeft | buttons::padRight | buttons::cross |
                                 buttons::circle | buttons::square | buttons::triangle | buttons::l1 | buttons::r1 |
                                 buttons::l2 | buttons::r2;
constexpr int32_t step = 5;
constexpr int32_t most = 150;
constexpr int32_t mainPage = -1;
constexpr const char *people[BodyState::people] = {"Lucia", "Jason"};

/* Between the thread that reads the controller and the one that draws. */
Atomic<bool> isOpen;
Atomic<bool> mayOpen;
Atomic<uint64_t> lastDrawn;
Atomic<uint32_t> lastHeld;
Atomic<uint32_t> pressedSince; /* buttons that went down since the last render */
Atomic<uint32_t> hidden;       /* from the game, until they are released */

/* Only for the render thread. */
BodyState state;
uint32_t stateSeen;
bool isChanged[BodyState::people][BodyState::mostControls]; /* sliders that the program doesn't know of yet */
struct Command {
    BodyAsk what;
    int32_t numbers[3];
};
Command command; /* waits for its turn after the sliders */
bool isAsking;
uint64_t askedAt;
bool wasOpen;
int32_t who;
int32_t group; /* or mainPage */
int32_t selected;
int32_t mainSelected;
int32_t preset[BodyState::people]; /* the one that is shown on the row, or -1 */
bool isSaving;                     /* the new preset goes on the row once the program has it */
bool isSure;                       /* Cross was pressed once on the reset */
uint64_t repeatAt;
uint32_t repeated;
BodyPage page;

/* The rows of the first page. The groups are between the last two of these. */
constexpr int32_t rowPerson = 0;
constexpr int32_t rowPreset = 1;
constexpr int32_t rowSave = 2; /* only when GTA Sliders can save presets */
int32_t firstGroup() {
    return state.mostOwn > 0 ? 3 : 2;
}
int32_t rowReapply() {
    return firstGroup() + state.groupCount;
}
int32_t rowOwn() {
    return rowReapply() + 1;
}
int32_t rowKeep() {
    return rowReapply() + 2;
}
int32_t rowReset() {
    return rowReapply() + 3;
}

bool isBusy() {
    if (isAsking || command.what != BodyAsk::None) {
        return true;
    }
    for (const auto &person : isChanged) {
        for (const bool changed : person) {
            if (changed) {
                return true;
            }
        }
    }
    return false;
}

void ask(BodyAsk what, int32_t a, int32_t b, int32_t c, uint64_t now) {
    BodyRequest &request = host()->shared->bodyRequest;
    request.what = what;
    request.numbers[0] = a;
    request.numbers[1] = b;
    request.numbers[2] = c;
    __atomic_store_n(&request.asked, request.asked + 1, __ATOMIC_RELEASE);
    isAsking = true;
    askedAt = now;
}

/* One at a time: the newest place of each slider first, then the command. */
void askNext(uint64_t now) {
    for (int32_t person = 0; person < BodyState::people; person++) {
        for (int32_t i = 0; i < state.controlCount; i++) {
            if (isChanged[person][i]) {
                isChanged[person][i] = false;
                ask(BodyAsk::Set, person, i, state.sliders[person][i], now);
                return;
            }
        }
    }
    if (command.what != BodyAsk::None) {
        ask(command.what, command.numbers[0], command.numbers[1], 0, now);
        command = {};
    }
}

/* The preset that the sliders are at, or -1. */
int32_t presetNow() {
    for (int32_t i = 0; i < state.presetCount; i++) {
        bool isSame = state.presets[i].who == who;
        for (int32_t k = 0; k < state.controlCount && isSame; k++) {
            isSame = state.presets[i].sliders[k] == state.sliders[who][k];
        }
        if (isSame) {
            return i;
        }
    }
    return -1;
}

void talk(uint64_t now) {
    constexpr uint64_t patience = 8'000'000;
    const SharedBlock &shared = *host()->shared;
    if (isAsking) {
        isAsking = __atomic_load_n(&shared.bodyRequest.answered, __ATOMIC_ACQUIRE) != shared.bodyRequest.asked &&
                   now - askedAt < patience;
    }
    if (!isAsking) {
        askNext(now);
    }
    /* An older state would move the sliders back. */
    if (!isBusy() && __atomic_load_n(&shared.bodySequence, __ATOMIC_ACQUIRE) != stateSeen) {
        static BodyState next;
        uint32_t sequence = 0;
        if (shared.getBody(next, sequence)) {
            __builtin_memcpy(&state, &next, sizeof state);
            stateSeen = sequence;
            for (int32_t &shown : preset) { /* own ones can be deleted on the page */
                shown = shown < state.presetCount ? shown : -1;
            }
            if (isSaving) {
                isSaving = false;
                preset[who] = presetNow();
            }
        }
    }
}

/* Why the sliders can't become a new preset, or nullptr. */
const char *whyNotSave() {
    bool isMoved = false;
    for (int32_t k = 0; k < state.controlCount; k++) {
        isMoved = isMoved || state.sliders[who][k] != 0;
    }
    if (!isMoved) {
        return "Move a slider first";
    }
    if (const int32_t now = presetNow(); now >= 0) {
        return state.presets[now].isOwn != 0 ? "Saved" : "Built in";
    }
    int32_t count = 0;
    for (int32_t i = 0; i < state.presetCount; i++) {
        count += state.presets[i].isOwn != 0 && state.presets[i].who == who ? 1 : 0;
    }
    return count >= state.mostOwn || state.presetCount >= BodyState::mostPresets ? "Full" : nullptr;
}

void choosePreset(int32_t direction) {
    int32_t next = preset[who];
    for (int32_t i = 0; i < state.presetCount; i++) {
        if (next < 0) {
            next = direction > 0 ? 0 : state.presetCount - 1;
        } else {
            next = (next + direction + state.presetCount) % state.presetCount;
        }
        if (state.presets[next].who == who) {
            preset[who] = next;
            return;
        }
    }
}

/* The control on a row of a group's page, or -1. */
int32_t controlOn(int32_t row) {
    for (int32_t i = 0; i < state.controlCount; i++) {
        if (state.controls[i].group == group && state.have[who][i] != 0 && row-- == 0) {
            return i;
        }
    }
    return -1;
}

int32_t rowCount() {
    if (group == mainPage) {
        return rowReset() + 1;
    }
    int32_t count = 0;
    while (count < BodyPage::mostRows && controlOn(count) >= 0) {
        count++;
    }
    return count;
}

void setSlider(int32_t control, int32_t value) {
    const int32_t least = state.controls[control].least;
    value = value < least ? least : value > most ? most : value;
    if (value != state.sliders[who][control]) {
        state.sliders[who][control] = static_cast<int16_t>(value);
        isChanged[who][control] = true;
        preset[who] = -1;
    }
}

void setCommand(BodyAsk what, int32_t a = 0, int32_t b = 0) {
    command = {.what = what, .numbers = {a, b, 0}};
}

void showPerson(int32_t next) {
    who = next;
    preset[who] = presetNow();
}

void changeRow(int32_t direction) {
    if (group != mainPage) {
        if (const int32_t control = controlOn(selected); control >= 0) {
            setSlider(control, state.sliders[who][control] + (direction * step));
        }
    } else if (selected == rowPerson) {
        showPerson(1 - who);
    } else if (selected == rowPreset) {
        choosePreset(direction);
    } else if (selected == rowKeep() && !isBusy()) {
        state.keeps = state.keeps != 0 ? 0 : 1;
        setCommand(BodyAsk::Keep, state.keeps);
    }
}

void pressCross() {
    if (group != mainPage) {
        return;
    }
    if (selected >= firstGroup() && selected < rowReapply()) {
        group = selected - firstGroup();
        mainSelected = selected;
        selected = 0;
    } else if (isBusy()) {
        return;
    } else if (selected == rowPreset && preset[who] >= 0) {
        for (int32_t i = 0; i < state.controlCount; i++) {
            state.sliders[who][i] = state.presets[preset[who]].sliders[i];
        }
        setCommand(BodyAsk::Preset, who, state.presets[preset[who]].id);
    } else if (state.mostOwn > 0 && selected == rowSave) {
        if (whyNotSave() == nullptr) {
            setCommand(BodyAsk::Save, who);
            isSaving = true;
        }
    } else if (selected == rowReapply()) {
        setCommand(BodyAsk::Reapply);
    } else if (selected == rowOwn()) {
        setCommand(BodyAsk::ShowOwn);
    } else if (selected == rowKeep()) {
        changeRow(1);
    } else if (selected == rowReset()) {
        if (!isSure) {
            isSure = true;
            return;
        }
        isSure = false;
        for (int16_t &slider : state.sliders[who]) {
            slider = 0;
        }
        preset[who] = -1;
        setCommand(BodyAsk::Reset, who);
    }
}

void move(int32_t direction) {
    const int32_t count = rowCount();
    if (count > 0) {
        selected = (selected + direction + count) % count;
    }
    isSure = false;
}

/* Whether a button that is held counts as pressed once more. */
bool repeats(uint32_t held, uint32_t which, uint32_t pressed, uint64_t first, uint64_t next, uint64_t now) {
    if ((pressed & which) != 0) {
        repeated = which;
        repeatAt = now + first;
        return true;
    }
    if (repeated == which && (held & which) != 0 && now >= repeatAt) {
        repeatAt = now + next;
        return true;
    }
    return false;
}

void useButtons(uint32_t held, uint32_t pressed, uint64_t now) {
    constexpr uint64_t slow = 400'000;
    constexpr uint64_t fast = 110'000;
    if ((held & repeated) == 0) {
        repeated = 0;
    }
    if (repeats(held, buttons::padUp, pressed, slow, fast, now)) {
        move(-1);
    }
    if (repeats(held, buttons::padDown, pressed, slow, fast, now)) {
        move(1);
    }
    /* A long press on D-pad left belongs to VI Emotes, which sees the buttons before this menu can hide them. So L2 and
     * R2 are for going far. */
    if ((pressed & buttons::padLeft) != 0 ||
        (group != mainPage && repeats(held, buttons::l2, pressed, slow, 60'000, now))) {
        changeRow(-1);
    }
    if ((pressed & buttons::padRight) != 0 ||
        (group != mainPage && repeats(held, buttons::r2, pressed, slow, 60'000, now))) {
        changeRow(1);
    }
    if ((pressed & buttons::square) != 0 && group != mainPage) {
        if (const int32_t control = controlOn(selected); control >= 0) {
            setSlider(control, 0);
        }
    }
    if ((pressed & buttons::cross) != 0) {
        pressCross();
    }
    if ((pressed & buttons::circle) != 0) {
        if (group == mainPage) {
            isOpen.store(false);
        } else {
            group = mainPage;
            selected = mainSelected;
        }
    }
}

BodyRow &addRow(const char *name) {
    BodyRow &row = page.rows[page.count++];
    row = {};
    copyText(row.name, name);
    return row;
}

void writeRows() {
    page.title = group == mainPage ? "GTA SLIDERS" : state.groups[group];
    page.hint = group == mainPage ? "D-pad: choose    Cross: use    Circle: close"
                                  : "Left / right: 5%    L2 / R2: hold    Square: 0%    Circle: back";
    page.text = state.text;
    page.count = 0;
    if (group != mainPage) {
        const int32_t count = rowCount();
        for (int32_t i = 0; i < count; i++) {
            const int32_t control = controlOn(i);
            const auto least = static_cast<float>(state.controls[control].least);
            const int32_t value = state.sliders[who][control];
            BodyRow &row = addRow(state.controls[control].name);
            TextWriter(row.value).append(value > 0 ? "+" : "", value, "%");
            row.isSlider = true;
            row.from = -least / (static_cast<float>(most) - least);
            row.to = (static_cast<float>(value) - least) / (static_cast<float>(most) - least);
        }
        return;
    }
    TextWriter(addRow("Character").value).append("<  ", people[who], "  >");
    BodyRow &chosen = addRow("Preset");
    if (preset[who] < 0) {
        copyText(chosen.value, "<  none  >");
    } else {
        TextWriter(chosen.value).append("<  ", state.presets[preset[who]].name, preset[who] == presetNow() ? "  >" : " ?  >");
    }
    if (state.mostOwn > 0) {
        const char *why = whyNotSave();
        copyText(addRow("Save as new preset").value, isSaving ? "Saving" : why != nullptr ? why : "");
    }
    for (int32_t i = 0; i < state.groupCount; i++) {
        addRow(state.groups[i]).opensPage = true;
    }
    addRow("Reapply now");
    copyText(addRow("Show own body").value, state.showsOwn != 0 ? "Shown" : "");
    copyText(addRow("Reapply by itself").value, state.keeps != 0 ? "On" : "Off");
    copyText(addRow("Reset all sliders").value, isSure ? "Press Cross again" : "");
    if (selected == rowPreset && preset[who] >= 0 && preset[who] != presetNow()) {
        page.hint = state.presets[preset[who]].isOwn != 0 ? "Cross: use your own preset    Circle: close"
                                                          : "Cross: use this preset    Circle: close";
    }
}

} // namespace

void resetBodyMenu() {
    isOpen.store(false);
    mayOpen.store(false);
    lastDrawn.store(0);
    lastHeld.store(0);
    pressedSince.store(0);
    hidden.store(0);
    __builtin_memset(&state, 0, sizeof state);
    __builtin_memset(isChanged, 0, sizeof isChanged);
    stateSeen = 0;
    command = {};
    isAsking = false;
    isSaving = false;
    wasOpen = false;
    who = 0;
    repeated = 0;
    page = {};
}

uint32_t padForBodyMenu(uint32_t held, uint64_t now) {
    /* When nothing is drawn, nobody could close it and the player would be stuck. */
    constexpr uint64_t longest = 1'000'000;
    const uint32_t pressed = held & ~lastHeld.exchange(held);
    pressedSince.fetchOr(pressed);
    if (now - lastDrawn.load() > longest) {
        isOpen.store(false);
    } else if ((held & openHeld) != 0 && (pressed & openPressed) != 0 && (isOpen.load() || mayOpen.load())) {
        isOpen.store(!isOpen.load());
    }
    hidden.store(isOpen.load() ? held & menuButtons : held & hidden.load());
    return hidden.load();
}

void updateBodyMenu(uint32_t held, bool isPlaying, uint64_t now) {
    talk(now);
    const bool isUsable = isPlaying && state.isOn != 0 && state.controlCount > 0;
    mayOpen.store(isUsable);
    if (!isUsable) {
        isOpen.store(false);
    }
    lastDrawn.store(now);
    const uint32_t pressed = pressedSince.exchange(0);
    if (!isOpen.load()) {
        wasOpen = false;
        return;
    }
    if (!wasOpen) {
        wasOpen = true;
        log("the body menu opens");
        group = mainPage;
        selected = 0;
        isSure = false;
        repeated = 0;
        for (int32_t i = 0; i < BodyState::people; i++) {
            showPerson(i);
        }
        who = state.playing == 1 ? 1 : 0;
    } else {
        useButtons(held, pressed, now);
    }
    const int32_t count = rowCount();
    if (selected >= count) {
        selected = count > 0 ? count - 1 : 0;
    }
    writeRows();
    page.selected = selected;
}

bool isBodyMenuOpen() {
    return isOpen.load();
}

const BodyPage &bodyPage() {
    return page;
}

} // namespace ol

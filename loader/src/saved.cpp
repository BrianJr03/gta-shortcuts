#include "ol_loader/saved.hpp"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <span>
#include <utility>

#include "ol_loader/list.hpp"

namespace ol::loader {

namespace {

constexpr char replayFile[] = "/data/replay-menu/settings.ini";
constexpr char openLeonidaMenuFile[] = "/data/openleonida/settings.ini";
/* VIModLoader keeps what a mod writes in one folder, with + for every / of the mod's own path. */
constexpr char keroseneFile[] = "/data/viceport/saves/mods+kerosene+settings.ini";
constexpr char superGtaFile[] = "/data/viceport/saves/scripts+.data+superman.json";
constexpr char emotesFile[] = "/data/viceport/saves/scripts+.data+vi_emotes.json";

constexpr std::string_view blanks = " \t\r\n";

std::string_view trimmed(std::string_view text) {
    const size_t start = text.find_first_not_of(blanks);
    return start == std::string_view::npos ? std::string_view()
                                           : text.substr(start, text.find_last_not_of(blanks) - start + 1);
}

/* The value behind "key=" in an ini file; the last one counts. */
std::optional<std::string_view> valueOf(std::string_view text, std::string_view key) {
    std::optional<std::string_view> found;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const std::string_view line = trimmed(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        const size_t equals = line.find('=');
        if (equals != std::string_view::npos && trimmed(line.substr(0, equals)) == key) {
            found = trimmed(line.substr(equals + 1));
        }
    }
    return found;
}

std::optional<int32_t> numberOf(std::optional<std::string_view> text) {
    int32_t number = 0;
    if (!text || text->empty()) {
        return std::nullopt;
    }
    const auto [end, error] = std::from_chars(text->data(), text->data() + text->size(), number);
    if (error != std::errc() || end != text->data() + text->size()) {
        return std::nullopt;
    }
    return number;
}

/* What follows "key": in a json file. The names looked for here are in it only once. */
std::string_view jsonValueOf(std::string_view text, std::string_view key) {
    const std::string quoted = '"' + std::string(key) + '"';
    for (size_t at = 0; (at = text.find(quoted, at)) != std::string_view::npos;) {
        at += quoted.size();
        const std::string_view rest = trimmed(text.substr(at));
        if (rest.starts_with(':')) {
            return trimmed(rest.substr(1));
        }
    }
    return {};
}

std::string both(std::string_view first, std::string_view second) {
    return std::string(first).append(" + ").append(second);
}

/* The menu of OpenLeonidaMenu, which GTA Replay has as well, saves places in these two lists. */
std::string openLeonidaButtons(const std::optional<std::string> &text) {
    static constexpr std::string_view left[] = {"D-pad right", "D-pad left", "D-pad up", "D-pad down", "L1", "L2", "L3"};
    static constexpr std::string_view right[] = {"R3", "R1", "R2", "Square", "Triangle"};
    if (!text) {
        return {};
    }
    const std::optional<int32_t> first = numberOf(valueOf(*text, "open_left"));
    const std::optional<int32_t> second = numberOf(valueOf(*text, "open_right"));
    if (!first || !second || *first < 0 || *first >= std::ssize(left) || *second < 0 || *second >= std::ssize(right)) {
        return {};
    }
    return both(left[*first], right[*second]);
}

std::string replayButtons(const std::optional<std::string> &text) {
    /* Until its own buttons have been set once, it takes L1 + R3 whatever the file says. */
    if (text && numberOf(valueOf(*text, "own_open_buttons")).value_or(0) == 0) {
        return {};
    }
    return openLeonidaButtons(text);
}

struct ButtonName {
    std::string_view saved;
    std::string_view shown;
};

std::string_view shownName(std::span<const ButtonName> names, std::string_view saved) {
    const auto found = std::ranges::find_if(names, [&](const ButtonName &name) {
        return std::ranges::equal(name.saved, saved, [](char a, char b) {
            const auto small = [](char letter) { return letter >= 'A' && letter <= 'Z' ? letter + ('a' - 'A') : letter; };
            return small(a) == small(b);
        });
    });
    return found == names.end() ? std::string_view() : found->shown;
}

std::string keroseneButtons(const std::optional<std::string> &text) {
    static constexpr ButtonName names[] = {
        {"LB", "L1"},   {"RB", "R1"},          {"LT", "L2"},           {"RT", "R2"},         {"LS", "L3"},
        {"RS", "R3"},   {"View", "Share"},     {"Menu", "Options"},    {"A", "Cross"},       {"B", "Circle"},
        {"X", "Square"}, {"Y", "Triangle"},    {"Up", "D-pad up"},     {"Down", "D-pad down"}, {"Left", "D-pad left"},
        {"Right", "D-pad right"},
    };
    const std::optional<std::string_view> value = text ? valueOf(*text, "menu_pad") : std::nullopt;
    if (!value) {
        return {};
    }
    if (*value == "auto" || *value == "none" || value->empty()) {
        return "R1 + D-pad left";
    }
    const size_t plus = value->find('+');
    const std::string_view first = shownName(names, trimmed(value->substr(0, plus)));
    if (plus == std::string_view::npos) {
        return std::string(first);
    }
    const std::string_view second = shownName(names, trimmed(value->substr(plus + 1)));
    return first.empty() || second.empty() ? std::string() : both(first, second);
}

std::string emotesButton(const std::optional<std::string> &text) {
    static constexpr ButtonName names[] = {
        {"DPAD_LEFT", "D-pad left"}, {"DPAD_RIGHT", "D-pad right"}, {"DPAD_UP", "D-pad up"}, {"DPAD_DOWN", "D-pad down"},
        {"LB", "L1"},     {"RB", "R1"},     {"LT", "L2"},     {"RT", "R2"},       {"LS", "L3"},       {"RS", "R3"},
        {"BACK", "Share"}, {"TOUCHPAD", "touchpad"}, {"A", "Cross"}, {"B", "Circle"}, {"X", "Square"}, {"Y", "Triangle"},
    };
    std::string_view value = text ? jsonValueOf(*text, "pad_button") : std::string_view();
    if (!value.starts_with('"')) {
        return {};
    }
    value.remove_prefix(1);
    const std::string_view name = shownName(names, value.substr(0, value.find('"')));
    return name.empty() ? std::string() : std::string("Hold ").append(name);
}

/* SuperGTA has a number for each button and pair of buttons. Empty when it is not one. */
std::string superGtaButtons(int32_t code) {
    static constexpr std::string_view names[] = {
        "",       "L1", "R1", "L2",       "R2",         "Cross",      "Circle",      "Square", "Triangle",
        "L3",     "R3", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Share",  "Touchpad",
    };
    if (code == 0) {
        return "none";
    }
    const bool isWide = code >= 256;
    const int32_t radix = isWide ? 32 : 16;
    const int32_t button = (isWide ? code - 256 : code) % radix;
    const int32_t with = (isWide ? code - 256 : code) / radix;
    if (code < 0 || button == 0 || button >= std::ssize(names) || with >= std::ssize(names)) {
        return {};
    }
    return with == 0 ? std::string(names[button]) : both(names[with], names[button]);
}

struct PowerRow {
    std::string_view row;
    std::string_view key;
    std::string_view second; /* of a row for two of them */
    int32_t usual;           /* only changed ones are saved */
    int32_t usualSecond;
    bool isHeld;
};

constexpr PowerRow powerRows[] = {
    {"", "menu", "", 43, 0, false},
    {"take off / land", "fly", "", 33, 0, false},
    {"up / down", "up", "down", 4, 3, false},
    {"faster", "fast", "", 41, 0, false},
    {"launch", "dive", "", 37, 0, true},
    {"punch / throw", "punch", "", 39, 0, false},
    {"grab / let go", "grab", "", 40, 0, false},
    {"heat vision", "heat", "", 36, 0, true},
};
static_assert(std::size(powerRows) == SavedButtons::mostPowers);

void readSuperGta(const std::optional<std::string> &text, SavedButtons &saved) {
    std::string_view all = text ? jsonValueOf(*text, "pad_binds") : std::string_view();
    if (!all.starts_with('{') || all.find('}') == std::string_view::npos) {
        return;
    }
    all = all.substr(0, all.find('}') + 1);
    const auto codeOf = [&](std::string_view key) {
        const std::string_view value = jsonValueOf(all, key);
        return numberOf(trimmed(value.substr(0, value.find_first_of(",}"))));
    };
    for (size_t i = 0; i < std::size(powerRows); i++) {
        const PowerRow &power = powerRows[i];
        const std::optional<int32_t> code = codeOf(power.key);
        const std::optional<int32_t> second = power.second.empty() ? std::nullopt : codeOf(power.second);
        if (!code && !second) {
            continue;
        }
        std::string buttons = superGtaButtons(code.value_or(power.usual));
        if (!power.second.empty()) {
            const std::string other = superGtaButtons(second.value_or(power.usualSecond));
            buttons = buttons.empty() || other.empty() ? std::string() : buttons.append(" / ").append(other);
        }
        if (power.isHeld && !buttons.empty() && buttons != "none") {
            buttons.insert(0, "Hold ");
        }
        saved.superGta[i] = {.row = power.row, .buttons = std::move(buttons)};
    }
}

void replace(NoteRow &row, const std::string &buttons) {
    if (!buttons.empty()) {
        row.buttons[0] = '\0';
        std::fill(std::begin(row.buttons), std::end(row.buttons), '\0');
        copyText(row.buttons, sizeof row.buttons, buttons.data(), buttons.size());
    }
}

} // namespace

bool operator==(const SavedButtons &a, const SavedButtons &b) {
    return a.replay == b.replay && a.openLeonidaMenu == b.openLeonidaMenu && a.kerosene == b.kerosene &&
           a.emotes == b.emotes &&
           std::ranges::equal(a.superGta, b.superGta, [](const SavedButtons::Power &x, const SavedButtons::Power &y) {
               return x.buttons == y.buttons;
           });
}

std::optional<int32_t> iniNumber(std::string_view text, std::string_view key) {
    return numberOf(valueOf(text, key));
}

SavedButtons readSaved(const ReadFile &read) {
    SavedButtons saved;
    saved.replay = replayButtons(read(replayFile));
    saved.openLeonidaMenu = openLeonidaButtons(read(openLeonidaMenuFile));
    saved.kerosene = keroseneButtons(read(keroseneFile));
    saved.emotes = emotesButton(read(emotesFile));
    readSuperGta(read(superGtaFile), saved);
    return saved;
}

void applySaved(Note &note, const SavedButtons &saved) {
    bool isSuperGta = false;
    note.openers = 0;
    for (NoteRow &row : std::span(note.rows, static_cast<size_t>(note.count))) {
        const std::string name = lower(row.name);
        if (row.below) {
            for (const SavedButtons::Power &power : saved.superGta) {
                if (isSuperGta && !power.row.empty() && power.row == name) {
                    replace(row, power.buttons);
                }
            }
            continue;
        }
        isSuperGta = name == "supergta";
        if (name == "gta replay" || name == "mission replay") {
            replace(row, saved.replay);
        } else if (name == "openleonidamenu") {
            replace(row, saved.openLeonidaMenu);
        } else if (name == "kerosene") {
            replace(row, saved.kerosene);
        } else if (name == "vi emotes") {
            replace(row, saved.emotes);
        } else if (isSuperGta) {
            replace(row, saved.superGta[0].buttons);
        }
        const uint32_t bits = buttonsOf(row.buttons);
        if ((bits & note.hold) == note.hold) {
            note.openers |= bits & ~note.hold;
        }
    }
}

} // namespace ol::loader

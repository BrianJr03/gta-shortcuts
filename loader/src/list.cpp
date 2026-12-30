#include "ol_loader/list.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <memory>
#include <optional>

#include <dirent.h>
#include <sys/stat.h>

#include "core/buttons.hpp"

namespace ol::loader {

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char letter) { return std::tolower(letter); });
    return out;
}

namespace {

constexpr std::string_view blanks = " \t\r";

std::string_view trimmed(std::string_view text) {
    const size_t start = text.find_first_not_of(blanks);
    return start == std::string_view::npos ? std::string_view()
                                           : text.substr(start, text.find_last_not_of(blanks) - start + 1);
}

/* Calls `take` with every part between two separators, without the blanks around it. */
template <typename Take> void split(std::string_view text, char separator, Take take) {
    while (true) {
        const size_t end = text.find(separator);
        take(trimmed(text.substr(0, end)));
        if (end == std::string_view::npos) {
            return;
        }
        text.remove_prefix(end + 1);
    }
}

/* 0 for a name that is not a button. */
uint32_t buttonOf(std::string name) {
    struct Button {
        std::string_view name;
        uint32_t bit;
    };
    static constexpr Button all[] = {
        {"l1", buttons::l1},           {"l2", buttons::l2},           {"l3", buttons::l3},
        {"r1", buttons::r1},           {"r2", buttons::r2},           {"r3", buttons::r3},
        {"cross", buttons::cross},     {"x", buttons::cross},         {"circle", buttons::circle},
        {"square", buttons::square},   {"triangle", buttons::triangle}, {"options", buttons::options},
        {"touchpad", buttons::touchpad}, {"dpadup", buttons::padUp},  {"dpaddown", buttons::padDown},
        {"dpadleft", buttons::padLeft}, {"dpadright", buttons::padRight},
    };
    std::erase_if(name, [](char letter) { return letter == ' ' || letter == '-'; });
    const auto *const found = std::ranges::find(all, std::string_view(name), &Button::name);
    return found == std::end(all) ? 0 : found->bit;
}

} // namespace

uint32_t buttonsOf(std::string_view text) {
    uint32_t bits = 0;
    bool isGood = true;
    split(text, '+', [&](std::string_view name) {
        const uint32_t bit = buttonOf(lower(name));
        isGood = isGood && bit != 0;
        bits |= bit;
    });
    return isGood ? bits : 0;
}

namespace {

std::optional<int32_t> numberOf(std::string_view text, int32_t least, int32_t most) {
    const std::string digits(text);
    char *end = nullptr;
    const long number = std::strtol(digits.c_str(), &end, 10);
    if (end == digits.c_str()) {
        return std::nullopt;
    }
    return static_cast<int32_t>(std::clamp<long>(number, least, most));
}

/* The value of a setting may have a remark behind it. */
std::string_view withoutRemark(std::string_view text) {
    return trimmed(text.substr(0, text.find('#')));
}

constexpr std::string_view portsSetting = "ports"; /* read by wantsPages */

/* Returns whether the line was a setting. */
bool readSetting(Note &note, const std::string &key, std::string_view value) {
    value = withoutRemark(value);
    if (key == "hold") {
        const uint32_t bits = buttonsOf(value);
        note.hold = bits != 0 ? bits : note.hold;
        return true;
    }
    if (key == "middle") {
        note.middle = numberOf(value, 0, 100).value_or(note.middle);
        return true;
    }
    if (key == "size") {
        note.size = numberOf(value, 40, 200).value_or(note.size);
        return true;
    }
    return key == portsSetting;
}

struct CloseFolder {
    void operator()(DIR *folder) const { closedir(folder); }
};

bool hasName(const std::string &folder, const std::string &start, int32_t depth) {
    const std::unique_ptr<DIR, CloseFolder> open(opendir(folder.c_str()));
    if (!open) {
        return false;
    }
    while (const dirent *entry = readdir(open.get())) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") {
            continue;
        }
        if (lower(name).starts_with(start)) {
            return true;
        }
        struct stat about = {};
        const std::string path = folder + '/' + name;
        if (depth > 1 && stat(path.c_str(), &about) == 0 && S_ISDIR(about.st_mode) && hasName(path, start, depth - 1)) {
            return true;
        }
    }
    return false;
}

} // namespace

Note readList(std::string_view text, const IsThere &isThere) {
    Note note = {.hold = buttons::l1, .middle = 47, .size = 100};
    int32_t modStart = 0; /* the first row of the mod that the next indented lines belong to */
    bool isLeftOut = false;
    if (text.starts_with("\xef\xbb\xbf")) {
        text.remove_prefix(3);
    }
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const std::string_view whole = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        const std::string_view line = trimmed(whole);
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const bool isBelow = whole.front() == ' ' || whole.front() == '\t';
        const size_t equals = line.find('=');
        const std::string_view name = trimmed(line.substr(0, equals));
        const std::string_view value =
            equals == std::string_view::npos ? std::string_view() : trimmed(line.substr(equals + 1));
        const std::string key = lower(name);
        if (equals != std::string_view::npos && readSetting(note, key, value)) {
            continue;
        }
        if (key == "only with") {
            bool isAnyThere = false;
            split(withoutRemark(value), ',', [&](std::string_view what) {
                isAnyThere = isAnyThere || (!what.empty() && isThere(what));
            });
            if (!isAnyThere) {
                isLeftOut = true;
                note.count = modStart;
            }
            continue;
        }
        if (!isBelow) {
            modStart = note.count;
            isLeftOut = false;
        }
        if (isLeftOut || name.empty() || note.count >= Note::mostRows) {
            continue;
        }
        NoteRow &row = note.rows[note.count++];
        row = {.below = isBelow};
        copyText(row.name, sizeof row.name, name.data(), name.size());
        copyText(row.buttons, sizeof row.buttons, value.data(), value.size());
    }
    /* What is behind the last row may be of a mod that was left out. */
    std::fill(std::begin(note.rows) + note.count, std::end(note.rows), NoteRow{});
    return note;
}

Note liveList(std::string_view text, bool isBodyMenuOn, const IsThere &isThere) {
    std::string whole(text);
    if (text.find(bodyMenuMark) == std::string_view::npos) {
        whole += "\nGTA Sliders = R1 + D-pad down\n  only with = ";
        whole += bodyMenuMark;
        whole += '\n';
    }
    return readList(whole, [&](std::string_view what) { return what == bodyMenuMark ? isBodyMenuOn : isThere(what); });
}

bool wantsPages(std::string_view text) {
    bool isWanted = true;
    split(text, '\n', [&](std::string_view line) {
        const size_t equals = line.find('=');
        if (equals != std::string_view::npos && lower(trimmed(line.substr(0, equals))) == portsSetting) {
            isWanted = lower(withoutRemark(line.substr(equals + 1))) != "off";
        }
    });
    return isWanted;
}

bool isOldDefault(std::string_view text) {
    struct List {
        size_t size;
        uint64_t fingerprint; /* FNV-1a */
    };
    constexpr List lists[] = {
        {.size = 1637, .fingerprint = 0xb47f3b3c1dae9962}, /* 1.0.0 and 1.1.0 */
        {.size = 1633, .fingerprint = 0xf67d07c2f6715f84}, /* 1.1.1 */
        {.size = 1773, .fingerprint = 0xb0f2008f5832b6cb}, /* 1.2.0 */
    };
    uint64_t hash = 0xcbf29ce484222325;
    for (const char letter : text) {
        hash = (hash ^ static_cast<uint8_t>(letter)) * 0x100000001b3;
    }
    return std::any_of(std::begin(lists), std::end(lists),
                       [&](const List &list) { return text.size() == list.size && hash == list.fingerprint; });
}

bool isOnConsole(std::string_view what, const std::string &modsFolder) {
    constexpr int32_t depth = 3;
    if (what.starts_with('/')) {
        struct stat about = {};
        return stat(std::string(what).c_str(), &about) == 0;
    }
    return hasName(modsFolder, lower(what), depth);
}

} // namespace ol::loader

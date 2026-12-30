/* Runs the real core, as it goes into the ELF, inside a made-up game: the real loader code maps it, writes the
 * trampolines and changes the three addresses, and then the "game" calls them. */

#include "default_list.hpp"
#include "fake_console.hpp"
#include "core/buttons.hpp"
#include "core/host.hpp"
#include "ol/gfx.hpp"
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "ol_loader/body.hpp"
#include "ol_loader/inject.hpp"
#include "ol_loader/list.hpp"
#include "ol_loader/pages.hpp"
#include "ol_loader/saved.hpp"
#include "ol_loader/slots.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <thread>

#include <sys/mman.h>

using namespace ol;
using namespace ol::loader;

namespace {

int failures;
int checks;
#define CHECK(what) check(what, #what, __LINE__)
void check(bool isGood, const char *text, int line) {
    checks++;
    if (!isGood) {
        failures++;
        std::printf("FAILED line %d: %s\n", line, text);
    }
}

int clearsNow; /* how often the note drew itself since the last frame */
int mostClears;
int depth; /* of the other mod: how often it is in its own drawing */
bool isNoteDrawing;
int mixUps; /* the other mod was asked to draw during the note, or the note during that one */
void engineDraws();

/* --- The game's drawing engine --------------------------------------------------------------- */

struct Thing {
    std::string kind;
    std::string html;
    std::map<std::string, double> numbers;
    bool isVisible = true;
    std::vector<uint64_t> children;
    std::vector<std::vector<double>> rounds; /* drawRoundRect */
};
std::map<uint64_t, Thing> things;
uint64_t lastThing = 0x100;
double letterWidth = 0.42; /* of the font size, about what the game's menu font has */
bool isMovieBroken = false;
std::map<const void *, uint64_t> links; /* the engine keeps the address of every value that it returns an object in */

void giveObject(gfx::Value *value, uint64_t object) {
    value->links[0] = 0;
    value->type = static_cast<gfx::Value::Type>(0x48);
    value->data = object;
    links[value] = object;
}
double numberIn(const gfx::Value &value) {
    double number = 0;
    std::memcpy(&number, &value.data, sizeof number);
    return number;
}
uint8_t invoke(void *, gfx::Value *result, const char *name, const gfx::Value *, uint32_t, uint64_t) {
    things[++lastThing].kind = name;
    giveObject(result, lastThing);
    return 0xe5; /* success is any non-zero byte */
}
uint8_t setMember(void *, uint64_t object, const char *name, gfx::Value *value, uint32_t, uint32_t) {
    Thing &thing = things.at(object);
    if (std::string_view(name) == "htmlText") {
        thing.html = reinterpret_cast<const char *>(value->data);
    } else if (std::string_view(name) == "visible") {
        thing.isVisible = value->data != 0;
    } else if (value->type == gfx::Value::Type::Number) {
        thing.numbers[name] = numberIn(*value);
    }
    return 0xe5;
}
uint8_t getVariable(void *, gfx::Value *out, const char *, uint32_t, uint32_t, uint32_t) {
    if (isMovieBroken) {
        return 0;
    }
    things[1].kind = "root";
    giveObject(out, 1);
    return 0xe5;
}
std::string plain(const std::string &html) {
    std::string out;
    bool isTag = false;
    for (const char letter : html) {
        isTag = isTag || letter == '<';
        if (!isTag) {
            out += letter;
        }
        isTag = isTag && letter != '>';
    }
    return out;
}
double sizeOf(const std::string &html) {
    const size_t at = html.find("size=\"");
    return at == std::string::npos ? 0 : std::atof(html.c_str() + at + 6);
}
double widthOf(const std::string &html) {
    return static_cast<double>(plain(html).size()) * sizeOf(html) * letterWidth;
}
uint8_t getMember(void *, uint64_t object, const char *name, gfx::Value *out, uint32_t, uint32_t) {
    if (std::string_view(name) == "graphics") {
        giveObject(out, object);
        return 0xe5;
    }
    const double number = std::string_view(name) == "textWidth" ? widthOf(things.at(object).html) : 0;
    out->type = gfx::Value::Type::Number;
    std::memcpy(&out->data, &number, sizeof number);
    return 0xe5;
}
uint8_t invokeMember(void *, uint64_t object, gfx::Value *, const char *member, gfx::Value *args, uint32_t count) {
    const std::string_view name = member;
    Thing &thing = things.at(object);
    if (name == "addChild") {
        thing.children.push_back(args[0].data);
    } else if (name == "clear") {
        thing.rounds.clear();
        clearsNow++;
        mixUps += depth > 0 ? 1 : 0;
        isNoteDrawing = true;
        engineDraws();
        isNoteDrawing = false;
    } else if (name == "drawRoundRect") {
        std::vector<double> &all = thing.rounds.emplace_back();
        for (uint32_t i = 0; i < count; i++) {
            all.push_back(numberIn(args[i]));
        }
    }
    return 0xe5;
}
void release(gfx::Value *value, uint64_t) {
    links.erase(value);
}

/* --- The game -------------------------------------------------------------------------------- */

uint64_t now = 5'000'000;
uint64_t readClock() {
    return now;
}

struct Sample {
    uint32_t buttons;
    uint8_t rest[0x74];
};
uint32_t heldNow;
int padResult;
int padReads;
int readPad(int handle, Sample *sample) {
    padReads += handle == 7 ? 1 : 0;
    std::memset(sample, 0x80, sizeof *sample);
    sample->buttons = heldNow;
    return padResult;
}
int acquires;
uint64_t acquire(void *holder, uint64_t second) {
    acquires += holder && second == 22 ? 1 : 0;
    return 0x1122334455667788;
}
int scriptRuns;
/* Another mod that draws in the HUD without looking whether somebody else is drawing, as Malice does. Everything that
 * is drawn leads to the slot again. */
uint64_t *drawingSlot;    /* set: the engine calls Acquire for what is drawn */
const void *drawingFor;   /* the holder of the HUD */
int drawingsOfOther;
uint64_t (*beforeDrawingMod)(void *, uint64_t);
void engineDraws() {
    if (drawingSlot && *drawingSlot && drawingFor && depth < 5) {
        const uint64_t result = reinterpret_cast<uint64_t (*)(void *, uint64_t)>(*drawingSlot)(const_cast<void *>(drawingFor), 22);
        CHECK(result == 0x1122334455667788);
    }
}
uint64_t drawingMod(void *holder, uint64_t second) {
    const uint64_t result = beforeDrawingMod(holder, second);
    if (holder == drawingFor && depth == 0) {
        depth++;
        mixUps += isNoteDrawing ? 1 : 0;
        drawingsOfOther++;
        engineDraws();
        depth--;
    }
    return result;
}
uint64_t runScript(void *script, uint32_t flag) {
    scriptRuns += script && flag == 3 ? 1 : 0;
    return 0x99;
}
int otherModCalls;
uint64_t (*beforeOtherMod)(void *, uint64_t);
uint64_t otherMod(void *holder, uint64_t second) {
    otherModCalls++;
    return beforeOtherMod(holder, second);
}

struct Movie {
    alignas(8) uint8_t holder[0x100] = {};
    alignas(8) uint8_t movie[0x80] = {};
    alignas(8) uint8_t definition[0x80] = {};
    alignas(8) uint8_t stage[0x100] = {};
    alignas(8) uint8_t root[0x100] = {};
    const void *rootSlot = root;
    uint64_t context = 0;

    static void put(uint8_t *object, size_t place, const void *pointer) {
        std::memcpy(object + place, &pointer, sizeof pointer);
    }
    explicit Movie(const char *path) {
        const uint32_t children = 12;
        put(holder, 0xc0, movie);
        put(movie, 0x18, &context);
        put(movie, 0x48, definition);
        put(movie, 0x58, stage);
        put(definition, 0x68, path);
        put(stage, 0xd8, &rootSlot);
        std::memcpy(root + 0xe0, &children, sizeof children);
    }
};
constexpr char hudPath[] = "MovieView \"memory:$8041e300000,824569,0:str:00048\"";
constexpr char mapPath[] = "MovieView \"memory:$80616580000,314637,0:str:00049\"";

class MadeUpGame {
  public:
    static constexpr size_t size = 0xe880000;

    explicit MadeUpGame(const char *version = "01.003.001", bool hidesCode = false)
        : image_(mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
                      -1, 0)) {
        console = {};
        console.version = version;
        console.hidesCode = hidesCode;
        console.clockFunction = readClock;
        console.base = reinterpret_cast<uint64_t>(image_);
        const Build &build = *findBuild("PPSA38500", version);
        game.process = Process(1);
        game.process.lookAtCode();
        game.title = "PPSA38500";
        game.build = &build;
        game.base = console.base;
        const uint64_t code = remote::wholePages(game.address(addresses::codeEnd) - game.base);
        console.memory = {{game.base, game.base + code, 4}, {game.base + code, game.base + size, 3}};
        routine(addresses::acquireRoutine, reinterpret_cast<void *>(acquire));
        routine(addresses::gfxInvoke, reinterpret_cast<void *>(invoke));
        routine(addresses::gfxSetMember, reinterpret_cast<void *>(setMember));
        routine(addresses::gfxGetMember, reinterpret_cast<void *>(getVariable));
        routine(addresses::gfxGetMemberObj, reinterpret_cast<void *>(getMember));
        routine(addresses::gfxInvokeMember, reinterpret_cast<void *>(invokeMember));
        routine(addresses::gfxRelease, reinterpret_cast<void *>(release));
        slot(addresses::acquireSlot) = game.address(addresses::acquireRoutine);
        slot(addresses::scriptSlot) = reinterpret_cast<uint64_t>(runScript);
        slot(addresses::padSlot) = reinterpret_cast<uint64_t>(readPad);
        slot(addresses::playerPed) = 1;
        things.clear();
        links.clear();
        isMovieBroken = false;
        heldNow = 0;
        padResult = 0;
        padReads = acquires = scriptRuns = otherModCalls = 0;
        drawingSlot = nullptr;
        drawingFor = nullptr;
        depth = mixUps = drawingsOfOther = clearsNow = mostClears = 0;
    }
    ~MadeUpGame() { munmap(image_, size); }
    MadeUpGame(const MadeUpGame &) = delete;
    MadeUpGame &operator=(const MadeUpGame &) = delete;

    uint64_t &slot(AddressId id) const { return *reinterpret_cast<uint64_t *>(game.address(id)); }

    bool load(const Note &note, Way way = Way::Kstuff) {
        core = loadCore(game, way);
        if (!core) {
            return false;
        }
        core->block->setNote(note);
        const uint64_t script = slot(addresses::scriptSlot);
        const std::optional<Slots> settled = readSlots(game);
        const bool isIn = settled && installHooks(game, *core, way, *settled);
        CHECK(slot(addresses::scriptSlot) == script); /* other mods refuse a stranger there */
        return isIn;
    }

    /* What the game does in one frame, through the changed addresses. */
    void frame(Movie &movie, uint32_t held, bool isPaused = false) const {
        heldNow = held;
        now += 16'667;
        Sample sample;
        const int result = reinterpret_cast<int (*)(int, Sample *)>(slot(addresses::padSlot))(7, &sample);
        CHECK(result == padResult);
        seen = sample.buttons;
        triggers = sample.rest[4]; /* after the four bytes of the sticks */
        CHECK(sample.rest[0] == 0x80 && sample.rest[3] == 0x80 && sample.rest[6] == 0x80 && sample.rest[5] == triggers);
        CHECK(isMenuTest || (seen == held && triggers == 0x80));
        *reinterpret_cast<uint32_t *>(this->game.address(addresses::timeFlags)) = isPaused ? 0x0108 : (held & buttons::l1) != 0 ? 0x04 : 0;
        clearsNow = 0;
        if (!isPaused) {
            const auto run = reinterpret_cast<uint64_t (*)(void *, uint32_t)>(slot(addresses::scriptSlot));
            CHECK(run(this->image_, 3) == 0x99);
        }
        const auto draw = reinterpret_cast<uint64_t (*)(void *, uint64_t)>(slot(addresses::acquireSlot));
        CHECK(draw(movie.holder, 22) == 0x1122334455667788);
        mostClears = std::max(mostClears, clearsNow);
    }
    void frames(Movie &movie, int count, uint32_t buttons, bool isPaused = false) const {
        for (int i = 0; i < count; i++) {
            frame(movie, buttons, isPaused);
        }
    }

    Game game;
    std::optional<LoadedCore> core;
    mutable uint32_t seen = 0; /* the buttons that got through to the game */
    mutable uint8_t triggers = 0;
    bool isMenuTest = false;

  private:
    void routine(AddressId id, void *function) const {
        auto *code = reinterpret_cast<uint8_t *>(game.address(id));
        code[0] = 0x48; /* mov rax, function; jmp rax */
        code[1] = 0xb8;
        std::memcpy(code + 2, &function, sizeof function);
        code[10] = 0xff;
        code[11] = 0xe0;
    }
    void *image_;
};

/* The note's panel: the only thing that the core puts into the movie's root. */
const Thing *panel() {
    const auto root = things.find(1);
    return root == things.end() || root->second.children.empty() ? nullptr : &things.at(root->second.children.back());
}
bool isShown() {
    return panel() && panel()->isVisible;
}
std::vector<const Thing *> shownTexts() {
    std::vector<const Thing *> out;
    for (const uint64_t child : panel()->children) {
        const Thing &thing = things.at(child);
        if (thing.kind == "flash.text.TextField" && thing.isVisible) {
            out.push_back(&thing);
        }
    }
    return out;
}
bool shows(const std::string &text) {
    for (const Thing *thing : shownTexts()) {
        if (plain(thing->html) == text) {
            return true;
        }
    }
    return false;
}

/* The place of the panel: x, y, width, height. */
std::vector<double> panelBox() {
    for (const uint64_t child : panel()->children) {
        if (!things.at(child).rounds.empty()) {
            return things.at(child).rounds.front();
        }
    }
    return {0, 0, 0, 0};
}

/* A name must end before its buttons start, and both must be in the panel. */
bool fits() {
    const std::vector<double> box = panelBox();
    const std::vector<const Thing *> texts = shownTexts();
    bool isGood = box[0] >= 0 && box[1] >= 0 && box[0] + box[2] <= 3840 && box[1] + box[3] <= 2160;
    for (size_t i = 1; i + 1 < texts.size(); i += 2) { /* after the title: name, buttons, name, ... */
        auto at = [&](size_t j, const char *name) { return texts[j]->numbers.at(name); };
        const double nameEnd = at(i, "x") + widthOf(texts[i]->html);
        const double right = at(i + 1, "x") + at(i + 1, "width");
        isGood = isGood && nameEnd < right - widthOf(texts[i + 1]->html) && right <= box[0] + box[2] &&
                 at(i, "x") >= box[0] && at(i, "y") >= box[1] && at(i, "y") + sizeOf(texts[i]->html) <= box[1] + box[3];
    }
    return isGood;
}

/* For tests/preview.py: DUMP=file makes a list of what is drawn. */
void dump() {
    const char *path = std::getenv("DUMP");
    if (!path) {
        return;
    }
    std::ofstream out(path);
    for (const uint64_t child : panel()->children) {
        for (const std::vector<double> &box : things.at(child).rounds) {
            out << "box " << box[0] << ' ' << box[1] << ' ' << box[2] << ' ' << box[3] << " \n";
        }
    }
    for (const Thing *text : shownTexts()) {
        out << "text " << text->numbers.at("x") << ' ' << text->numbers.at("y") << ' ' << text->numbers.at("width") << ' '
            << sizeOf(text->html) << ' ' << text->html.substr(text->html.find("color=") + 8, 6) << ' '
            << (text->html.find("right") != std::string::npos) << ' ' << plain(text->html) << '\n';
    }
}

Note everything() {
    return readList(defaultList, [](std::string_view) { return true; });
}

/* The menu of GTA Sliders: the panel in the movie's root that is not the note. */
const Thing *menuPanel() {
    const auto root = things.find(1);
    if (root == things.end()) {
        return nullptr;
    }
    for (const uint64_t child : root->second.children) {
        const Thing &thing = things.at(child);
        for (const uint64_t part : thing.children) {
            if (thing.isVisible && things.at(part).html.find("GTA SHORTCUTS") != std::string::npos) {
                return nullptr; /* both at once: never */
            }
        }
        if (thing.isVisible) {
            return &thing;
        }
    }
    return nullptr;
}
std::vector<std::string> menuTexts() {
    std::vector<std::string> out;
    if (const Thing *menu = menuPanel()) {
        for (const uint64_t child : menu->children) {
            const Thing &thing = things.at(child);
            if (thing.kind == "flash.text.TextField" && thing.isVisible) {
                out.push_back(plain(thing.html));
            }
        }
    }
    return out;
}
/* What stands behind a name, or "?" when that is not shown. */
std::string valueOf(const std::string &name) {
    const std::vector<std::string> all = menuTexts();
    const auto found = std::find(all.begin(), all.end(), name);
    return found == all.end() ? "?" : found + 1 == all.end() ? "" : *(found + 1);
}
bool menuFits() {
    const Thing *menu = menuPanel();
    std::vector<double> box;
    bool isGood = menu != nullptr;
    for (const uint64_t child : menu ? menu->children : std::vector<uint64_t>()) {
        const Thing &thing = things.at(child);
        for (const std::vector<double> &round : thing.rounds) {
            box = box.empty() ? round : box;
            isGood = isGood && round[2] >= 0 && round[0] >= box[0] - 1 && round[1] >= box[1] && round[0] + round[2] <= box[0] + box[2] + 1 &&
                     round[1] + round[3] <= box[1] + box[3];
        }
        if (thing.kind == "flash.text.TextField" && thing.isVisible) {
            isGood = isGood && !box.empty() && widthOf(thing.html) <= thing.numbers.at("width") && thing.numbers.at("x") >= box[0] &&
                     thing.numbers.at("y") + (sizeOf(thing.html) * 1.4) <= box[1] + box[3];
        }
    }
    return isGood && box[0] >= 0 && box[1] >= 0 && box[0] + box[2] <= 3840 && box[1] + box[3] <= 2160;
}
void dumpMenu(const char *path) {
    std::ofstream out(path);
    for (const uint64_t child : menuPanel()->children) {
        const Thing &thing = things.at(child);
        for (const std::vector<double> &box : thing.rounds) {
            out << "box " << box[0] << ' ' << box[1] << ' ' << box[2] << ' ' << box[3] << '\n';
        }
        if (thing.kind == "flash.text.TextField" && thing.isVisible) {
            out << "text " << thing.numbers.at("x") << ' ' << thing.numbers.at("y") << ' ' << thing.numbers.at("width") << ' '
                << sizeOf(thing.html) << ' ' << thing.html.substr(thing.html.find("color=") + 8, 6) << ' '
                << (thing.html.find("right") != std::string::npos) << ' ' << plain(thing.html) << '\n';
        }
    }
}

constexpr int settle = 100; /* frames until the HUD and the player count as there */
constexpr int longEnough = 20;

/* --- Tests ----------------------------------------------------------------------------------- */

void theList() {
    std::set<std::string> asked;
    const Note none = readList(defaultList, [&](std::string_view what) {
        asked.emplace(what);
        return false;
    });
    CHECK(none.count == 0 && none.hold == buttons::l1 && none.middle == 47 && none.size == 100);
    CHECK(asked.contains("kerosene") && asked.contains("superman_") && asked.contains("/data/malice"));

    const Note all = everything();
    CHECK(all.count == 19);
    CHECK(std::string_view(all.rows[0].name) == "Kerosene" && std::string_view(all.rows[0].buttons) == "R1 + D-pad left");
    CHECK(!all.rows[1].below && all.rows[2].below && std::string_view(all.rows[2].name) == "Take off / land");

    const auto some = [](const char *text) {
        return readList(text, [](std::string_view what) { return what == "there"; });
    };
    Note note = some("\xef\xbb\xbf# hi\r\nhold = L1 + Square # both\r\nMIDDLE=200\r\nsize = x\r\n\r\nA = 1\r\n  only with = no\r\n"
                     "  a = 2\r\nB = X = Y\r\n\tonly with = no, there\r\n\tb = 3\r\nC\r\n = nothing\r\n");
    CHECK(note.hold == (buttons::l1 | buttons::square) && note.middle == 100 && note.size == 100);
    CHECK(note.count == 3);
    CHECK(std::string_view(note.rows[0].name) == "B" && std::string_view(note.rows[0].buttons) == "X = Y");
    CHECK(std::string_view(note.rows[1].name) == "b" && note.rows[1].below);
    CHECK(std::string_view(note.rows[2].name) == "C" && note.rows[2].buttons[0] == '\0');
    CHECK(some("hold = L1 + Banana").hold == buttons::l1);
    CHECK(some("A = 1\n  a = 2\n  only with = no\n  b = 3\nB = 4").count == 1); /* the condition may come later */
    CHECK(some("").count == 0 && some("\n\n#").count == 0);
    std::string many;
    for (int i = 0; i < 100; i++) {
        many += std::string(300, 'n') + " = " + std::string(300, 'b') + "\n";
    }
    CHECK(some(many.c_str()).count == Note::mostRows);
}

/* The entry for GTA Sliders comes and goes with it, whatever files are there. */
void theLiveList() {
    const auto live = [](std::string_view text, bool isOn) {
        return liveList(text, isOn, [](std::string_view what) {
            CHECK(what != bodyMenuMark);
            return true;
        });
    };
    const auto count = [](const Note &note, std::string_view name) {
        return std::count_if(note.rows, note.rows + note.count,
                             [&](const NoteRow &row) { return std::string_view(row.name) == name; });
    };
    CHECK(live(defaultList, false).count == 18 && count(live(defaultList, false), "GTA Sliders") == 0);
    CHECK(live(defaultList, true).count == 19 && count(live(defaultList, true), "GTA Sliders") == 1);
    CHECK(live("Mine = L3", false).count == 1);
    const Note mine = live("Mine = L3", true); /* a list of one's own, from before GTA Sliders */
    CHECK(mine.count == 2 && count(mine, "GTA Sliders") == 1);
    CHECK(std::string_view(mine.rows[1].buttons) == "R1 + D-pad down");
    CHECK(live("Mine = L3\n  only with = x", true).count == 2);
    CHECK(count(live("Bodies = R1\n  only with = /data/body-sliders/menu-on", true), "Bodies") == 1);
    CHECK(live("Bodies = R1\n  only with = /data/body-sliders/menu-on", true).count == 1);
    CHECK(live("# /data/body-sliders/menu-on", true).count == 0); /* left out on purpose */
}

/* What the mods have in their own files. */
void theSavedButtons() {
    std::map<std::string, std::string> files;
    const auto noteOf = [&](const char *list) {
        Note note = readList(list, [](auto) { return true; });
        applySaved(note, readSaved([&](const char *path) {
            const auto file = files.find(path);
            return file == files.end() ? std::nullopt : std::optional(file->second);
        }));
        return note;
    };
    const auto buttons = [&](std::string_view name) {
        const Note note = noteOf(defaultList);
        for (const NoteRow &row : note.rows) {
            if (name == row.name) {
                return std::string(row.buttons);
            }
        }
        return std::string("not there");
    };
    const Note plainNote = everything();
    const Note none = noteOf(defaultList);
    CHECK(std::memcmp(plainNote.rows, none.rows, sizeof none.rows) == 0); /* without files the list counts */
    CHECK(none.openers == buttons::r3);

    std::string &replay = files["/data/replay-menu/settings.ini"];
    replay = "open_left=4\nopen_right=3\nsearch_r3=1\nown_open_buttons=1\n";
    CHECK(buttons("GTA Replay") == "L1 + Square");
    CHECK(noteOf(defaultList).openers == buttons::square);
    CHECK(std::string_view(noteOf("Mission Replay = L1 + R3").rows[0].buttons) == "L1 + Square");
    CHECK(std::string_view(noteOf("My replay = L1 + R3").rows[0].buttons) == "L1 + R3");
    CHECK(noteOf("hold = L2\nGTA Replay = L1").openers == 0);
    replay = "# a remark\r\n open_left = 0 \r\nopen_right=4\r\nown_open_buttons=1";
    CHECK(buttons("GTA Replay") == "D-pad right + Triangle" && noteOf(defaultList).openers == 0);
    for (const char *bad : {"", "open_left=4", "open_left=4\nopen_right=5\nown_open_buttons=1", "open_left=-1\nopen_right=1\nown_open_buttons=1",
                            "open_left=4x\nopen_right=1\nown_open_buttons=1", "open_left=0\nopen_right=0\nown_open_buttons=0"}) {
        replay = bad;
        CHECK(buttons("GTA Replay") == "L1 + R3");
    }
    files["/data/openleonida/settings.ini"] = "open_left=6\nopen_right=1\n";
    CHECK(buttons("OpenLeonidaMenu") == "L3 + R1" && buttons("GTA Replay") == "L1 + R3");

    std::string &kerosene = files["/data/viceport/saves/mods+kerosene+settings.ini"];
    for (const auto &[value, shown] : std::map<std::string, std::string>{{"auto", "R1 + D-pad left"}, {"LB+Down", "L1 + D-pad down"},
             {"RS", "R3"}, {"rb+view", "R1 + Share"}, {"What+Down", "R1 + D-pad left"}}) {
        kerosene = "# menu_pad: two buttons\nmenu_key=F4\nmenu_pad=" + value + "\nclean_pad=none\n";
        CHECK(buttons("Kerosene") == shown);
    }

    std::string &emotes = files["/data/viceport/saves/scripts+.data+vi_emotes.json"];
    emotes = R"({"settings":{"music":true,"pad_button":"RS","pad_page_mode":"BUMPERS","version":11}})";
    CHECK(buttons("VI Emotes") == "Hold R3");
    emotes = R"({"settings":{"pad_button")";
    CHECK(buttons("VI Emotes") == "Hold D-pad left");

    std::string &powers = files["/data/viceport/saves/scripts+.data+superman.json"];
    powers = R"({"a":1,"pad_binds":{"down":9,"heat":0,"dive":19,"menu":27,"grab":304},"z":{"fly":5}})";
    CHECK(buttons("SuperGTA") == "L1 + D-pad up" && buttons("Up / down") == "R2 / L3" && buttons("Heat vision") == "none");
    CHECK(buttons("Launch") == "Hold L1 + L2" && buttons("Grab / let go") == "L1 + Touchpad");
    CHECK(buttons("Take off / land") == "R1 + L1" && buttons("Punch / throw") == "R1 + Square");
    CHECK((noteOf(defaultList).openers & buttons::padUp) != 0);
    for (const char *usual : {R"({"pad_binds":{}})", R"({"pad_binds":[]})", R"({"pad_binds":{"menu":43)", R"({"pad_binds":{"menu":9999}})", ""}) {
        powers = usual;
        CHECK(buttons("SuperGTA") == "R1 + D-pad up" && buttons("Launch") == "Hold R1 + Cross");
    }
}

/* The note goes away for a menu that opens with L1 and another button. */
void theOpenersOfMenus() {
    MadeUpGame game;
    Movie hud(hudPath);
    Note note = readList("GTA Replay = L1 + Square\nA = R1 + L3\n  b = L1 + R1", [](auto) { return true; });
    applySaved(note, {});
    CHECK(note.openers == buttons::square);
    CHECK(game.load(note));
    game.frames(hud, settle, 0);
    game.frames(hud, longEnough, buttons::l1);
    CHECK(isShown() && shows("L1 + Square"));
    game.frame(hud, buttons::l1 | buttons::r1);
    CHECK(isShown());
    game.frame(hud, buttons::l1 | buttons::square);
    CHECK(!isShown());
    game.frames(hud, longEnough, buttons::l1);
    CHECK(!isShown());
    game.frame(hud, 0);
    game.frames(hud, 3, buttons::square);
    game.frames(hud, longEnough, buttons::l1 | buttons::square);
    CHECK(!isShown());
    game.frame(hud, 0);
    game.frames(hud, longEnough, buttons::l1);
    CHECK(isShown());
}

void theListOfBefore() {
    std::ifstream file("tests/list-1.1.0.txt", std::ios::binary);
    std::string old((std::istreambuf_iterator<char>(file)), {});
    std::ifstream file2("tests/list-1.1.1.txt", std::ios::binary);
    CHECK(isOldDefault(std::string((std::istreambuf_iterator<char>(file2)), {})));
    std::ifstream file3("tests/list-1.2.0.txt", std::ios::binary);
    CHECK(isOldDefault(std::string((std::istreambuf_iterator<char>(file3)), {})));
    CHECK(isOldDefault(old) && !isOldDefault(defaultList) && !isOldDefault(""));
    old[old.find("L1 + R3")] = 'R';
    CHECK(!isOldDefault(old));
    CHECK(!isOldDefault(old + "\n"));
    const Note note = everything();
    bool hasNewName = false;
    for (const NoteRow &row : note.rows) {
        hasNewName |= std::string_view(row.name) == "GTA Replay" && std::string_view(row.buttons) == "L1 + R3";
        CHECK(std::string_view(row.name) != "Mission Replay");
    }
    CHECK(hasNewName);
}

void whatIsOnTheConsole() {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "mod-shortcuts-test";
    fs::remove_all(folder);
    fs::create_directories(folder / "GTAVI-MODS/VI-Emotes");
    fs::create_directories(folder / "GTAVI-MODS/Super/plugins");
    std::ofstream(folder / "GTAVI-MODS/Kerosene.asi") << "x";
    std::ofstream(folder / "GTAVI-MODS/Super/plugins/superman_mod.asi") << "x";
    const std::string mods = folder / "GTAVI-MODS";
    CHECK(isOnConsole("kerosene", mods) && isOnConsole("KEROSENE.asi", mods));
    CHECK(isOnConsole("vi-emotes", mods) && isOnConsole("superman_", mods));
    CHECK(!isOnConsole("homestead", mods) && !isOnConsole("mod", mods));
    CHECK(isOnConsole(mods, mods) && !isOnConsole("/data/nothing-here", mods));
    CHECK(!isOnConsole("kerosene", folder / "none"));
    fs::remove_all(folder);
}

void whenItShows(const char *version, bool hidesCode, Way way) {
    MadeUpGame game(version, hidesCode);
    Movie hud(hudPath);
    Movie map(mapPath);
    CHECK(game.load(everything(), way));
    CHECK(console.log.find("in place") != std::string::npos);

    game.frames(map, settle, buttons::l1);
    CHECK(panel() == nullptr); /* only the HUD gets it */
    game.frames(hud, settle, 0);
    CHECK(panel() == nullptr); /* nothing is made before it is asked for */

    game.frames(hud, 6, buttons::l1); /* a tap, 0.1 s */
    CHECK(!isShown());
    game.frames(hud, 5, 0);
    game.frames(hud, longEnough, buttons::l1);
    CHECK(isShown() && shows("GTA SHORTCUTS") && shows("Kerosene") && shows("R1 + D-pad left") && shows("Heat vision"));
    CHECK(fits());
    game.frames(hud, 5, buttons::l1 | buttons::r1); /* the wheel's other page */
    CHECK(isShown());
    game.frame(hud, 0);
    CHECK(!isShown());

    game.frames(hud, longEnough, buttons::l1);
    game.frame(hud, buttons::l1 | buttons::r3); /* Mission Replay's menu */
    CHECK(!isShown());
    game.frames(hud, longEnough, buttons::l1);
    CHECK(!isShown());
    game.frame(hud, 0);
    for (const uint32_t first : {buttons::r1, buttons::r3, buttons::padLeft}) { /* another mod's shortcut */
        game.frames(hud, 3, first);
        game.frames(hud, longEnough, first | buttons::l1);
        CHECK(!isShown());
        game.frames(hud, 3, 0);
    }

    game.frames(hud, longEnough, buttons::l1);
    game.frames(hud, 25, buttons::l1, true); /* paused */
    CHECK(!isShown());
    game.frames(hud, 3, 0);

    game.slot(addresses::loading) = 1;
    game.frames(hud, longEnough, buttons::l1);
    CHECK(!isShown());
    game.slot(addresses::loading) = 0;
    game.frames(hud, settle, 0);
    game.frames(hud, longEnough, buttons::l1);
    CHECK(isShown());

    padResult = -5; /* a controller that is gone: the sample means nothing */
    game.frames(hud, 3, 0);
    CHECK(isShown());
    padResult = 0;

    const auto *moved = &links;
    for (const auto &[value, object] : *moved) { /* the engine still points at these */
        uint64_t is = 0;
        std::memcpy(&is, static_cast<const uint8_t *>(value) + 0x20, sizeof is);
        CHECK(is == object);
    }
    CHECK(padReads > 0 && acquires > 0 && scriptRuns > 0 && mostClears == 1);
    CHECK(game.core->block->renderSeen && game.core->block->padSeen);
    CHECK(game.core->block->logTail >= 2 && game.core->block->logTail < 10);
}

void newListWhilePlaying() {
    MadeUpGame game;
    Movie hud(hudPath);
    CHECK(game.load(everything()));
    game.frames(hud, settle, 0);
    game.frames(hud, longEnough, buttons::l1);
    const Note next = readList("hold = Triangle\nmiddle = 30\nOnly <this> & that = Cross", [](auto) { return true; });
    game.core->block->setNote(next);
    game.frames(hud, 3, buttons::l1);
    CHECK(!isShown());
    game.frames(hud, longEnough, buttons::triangle);
    CHECK(isShown() && shows("Only &lt;this&gt; &amp; that") && shows("Cross") && !shows("Kerosene"));
    CHECK(shownTexts().size() == 3 && fits());
    game.core->block->setNote(readList("hold = Triangle", [](auto) { return true; }));
    game.frames(hud, longEnough, buttons::triangle);
    CHECK(!isShown()); /* nothing to say */
}

void longLists() {
    MadeUpGame game;
    Movie hud(hudPath);
    std::string text = "size = 200\n";
    for (int i = 0; i < 60; i++) {
        text += "A mod with a rather long name " + std::to_string(i) + " = Hold touchpad + Options + R1\n";
    }
    CHECK(game.load(readList(text, [](auto) { return true; })));
    game.frames(hud, settle, 0);
    game.frames(hud, 2 * longEnough, buttons::l1);
    CHECK(isShown() && shownTexts().size() == 1 + (2 * Note::mostRows) && fits());
    CHECK(panelBox()[3] <= 2160 * 0.581);
}

void anotherHud() {
    MadeUpGame game;
    auto hud = std::make_unique<Movie>(hudPath);
    auto next = std::make_unique<Movie>(hudPath);
    isMovieBroken = true;
    CHECK(game.load(everything()));
    game.frames(*hud, 200, buttons::l1); /* the game still sets up its HUD */
    CHECK(panel() == nullptr);
    isMovieBroken = false;
    game.frames(*hud, 100, buttons::l1);
    CHECK(isShown());
    things.clear(); /* a save is loaded: everything in the movie goes */
    links.clear();
    Movie::put(hud->holder, 0xc0, next->movie);
    game.frames(*hud, settle, 0);
    game.frames(*hud, longEnough, buttons::l1);
    CHECK(isShown() && shows("Kerosene"));
}

void besideOtherMods() {
    {
        MadeUpGame game; /* one was there first */
        Movie hud(hudPath);
        beforeOtherMod = reinterpret_cast<uint64_t (*)(void *, uint64_t)>(game.slot(addresses::acquireSlot));
        game.slot(addresses::acquireSlot) = reinterpret_cast<uint64_t>(otherMod);
        CHECK(game.load(everything()));
        CHECK(console.log.find("another mod has the render slot") != std::string::npos);
        game.frames(hud, settle, 0);
        game.frames(hud, longEnough, buttons::l1);
        CHECK(isShown() && otherModCalls == settle + longEnough && acquires == otherModCalls);
    }
    {
        MadeUpGame game; /* one comes later */
        Movie hud(hudPath);
        CHECK(game.load(everything()));
        beforeOtherMod = reinterpret_cast<uint64_t (*)(void *, uint64_t)>(game.slot(addresses::acquireSlot));
        game.slot(addresses::acquireSlot) = reinterpret_cast<uint64_t>(otherMod);
        game.frames(hud, settle, 0);
        game.frames(hud, longEnough, buttons::l1);
        CHECK(panel() == nullptr && otherModCalls == settle + longEnough);
        CHECK(goLast(game.game, *game.core, Way::Kstuff, *readSlots(game.game)));
        game.frames(hud, settle, 0);
        game.frames(hud, longEnough, buttons::l1);
        CHECK(isShown() && otherModCalls == 2 * (settle + longEnough) && acquires == otherModCalls);
    }
}

/* One that draws in the HUD as well. Neither may be asked to draw while the other one does. */
void besideAModThatDraws(bool isOtherFirst) {
    MadeUpGame game;
    Movie hud(hudPath);
    const auto addOther = [&] {
        beforeDrawingMod = reinterpret_cast<uint64_t (*)(void *, uint64_t)>(game.slot(addresses::acquireSlot));
        game.slot(addresses::acquireSlot) = reinterpret_cast<uint64_t>(drawingMod);
    };
    if (isOtherFirst) {
        addOther();
    }
    CHECK(game.load(everything()));
    if (!isOtherFirst) {
        addOther();
    }
    drawingSlot = &game.slot(addresses::acquireSlot);
    drawingFor = hud.holder;
    if (!isOtherFirst) {
        game.frames(hud, settle, 0);
        game.frames(hud, longEnough, buttons::l1);
        CHECK(panel() == nullptr && mixUps == 0 && drawingsOfOther == settle + longEnough); /* not while the other has the slot */
        drawingsOfOther = 0;
        CHECK(goLast(game.game, *game.core, Way::Kstuff, *readSlots(game.game)));
        CHECK(!goLast(game.game, *game.core, Way::Kstuff, *readSlots(game.game)));
    }
    game.frames(hud, settle, 0);
    game.frames(hud, longEnough, buttons::l1);
    CHECK(isShown() && shows("Kerosene") && fits());
    CHECK(mostClears == 1 && drawingsOfOther == settle + longEnough);
    CHECK(mixUps == 0);
    game.frame(hud, 0);
    CHECK(!isShown());
}

/* Mission Replay's own place is inside the game, and Malice erases what it has in the controller's slot for a moment. */
void othersInTheSlots() {
    MadeUpGame game;
    Movie hud(hudPath);
    std::memcpy(reinterpret_cast<void *>(game.game.base + 0x8ecb880), "\x48\xb8", 2);
    const uint64_t ofReplay = game.game.base + 0x8ecb880;
    const uint64_t script = game.slot(addresses::scriptSlot);
    std::memcpy(reinterpret_cast<void *>(ofReplay + 2), &script, sizeof script);
    std::memcpy(reinterpret_cast<void *>(ofReplay + 10), "\xff\xe0", 2);
    game.slot(addresses::scriptSlot) = ofReplay;
    CHECK(game.load(everything()));
    game.frames(hud, settle, 0);
    game.frames(hud, longEnough, buttons::l1);
    CHECK(isShown());

    MadeUpGame other;
    const std::optional<Slots> settled = readSlots(other.game);
    other.core = loadCore(other.game, Way::Stub);
    const uint64_t before = other.slot(addresses::padSlot);
    other.slot(addresses::padSlot) = other.game.base + 0xe6e2000;
    CHECK(settled && !installHooks(other.game, *other.core, Way::Stub, *settled));
    CHECK(other.slot(addresses::padSlot) == other.game.base + 0xe6e2000);
    CHECK(other.slot(addresses::acquireSlot) == settled->render && before == settled->pad);
}

/* The game may draw other movies on other threads at the same time. */
void severalThreads() {
    MadeUpGame game;
    Movie hud(hudPath);
    CHECK(game.load(everything()));
    std::atomic<bool> isOver = false;
    std::atomic<int> bad = 0;
    std::vector<std::thread> threads;
    for (int i = 0; i < 6; i++) {
        threads.emplace_back([&] {
            Movie map(mapPath);
            while (!isOver) {
                const auto draw = reinterpret_cast<uint64_t (*)(void *, uint64_t)>(game.slot(addresses::acquireSlot));
                bad += draw(map.holder, 21) == 0x1122334455667788 ? 0 : 1;
            }
        });
    }
    game.frames(hud, 10 * settle, 0);
    game.frames(hud, 10 * settle, buttons::l1);
    isOver = true;
    for (std::thread &thread : threads) {
        thread.join();
    }
    CHECK(bad == 0);
    game.frames(hud, 3 * longEnough, buttons::l1); /* nothing was left locked */
    CHECK(isShown());
}

void waitingForQuiet() {
    using namespace std::chrono_literals;
    const Slots first = {.render = 1, .pad = 2, .script = 3};
    Settling settling(20s);
    const auto isReadyAfter = [&](const std::optional<Slots> &slots, int steps, bool isPlaying = true) {
        bool isReady = false;
        for (int i = 0; i < steps; i++) {
            isReady = settling.update(isPlaying, slots, 100ms);
        }
        return isReady;
    };
    CHECK(!isReadyAfter(first, 500, false)); /* not in story mode */
    CHECK(!isReadyAfter(first, 199));
    CHECK(isReadyAfter(first, 2));
    Slots next = first;
    for (uint64_t Slots::*slot : {&Slots::render, &Slots::pad, &Slots::script}) {
        next.*slot += 10; /* another mod goes in */
        CHECK(!isReadyAfter(next, 200));
        CHECK(isReadyAfter(next, 1));
    }
    CHECK(!isReadyAfter(first, 1) && !isReadyAfter(next, 200)); /* there and back again */
    CHECK(!isReadyAfter(std::nullopt, 500));
}

void whenAHookFails() {
    for (int failing = 1; failing <= 2; failing++) {
        MadeUpGame game("01.003.001", true);
        const uint64_t before[] = {game.slot(addresses::acquireSlot), game.slot(addresses::padSlot),
                                   game.slot(addresses::scriptSlot)};
        console.failingSlotWrite = failing;
        CHECK(!game.load(everything()));
        CHECK(game.slot(addresses::acquireSlot) == before[0] && game.slot(addresses::padSlot) == before[1] &&
              game.slot(addresses::scriptSlot) == before[2]);
    }
    MadeUpGame game; /* of another version */
    game.slot(addresses::acquireSlot) = game.game.base + 0x1234;
    CHECK(!game.load(everything()));
    CHECK(game.slot(addresses::acquireSlot) == game.game.base + 0x1234);
}

std::string bodyText() {
    std::ifstream file("tests/body-menu.txt", std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

void whatBodySlidersSays() {
    const std::string text = bodyText();
    const std::optional<BodyState> state = readBody(text);
    CHECK(state && state->isOn == 0 && state->groupCount == 6 && state->controlCount == 36 && state->presetCount == 26);
    CHECK(std::string_view(state->controls[2].name) == "Breast Size" && state->controls[2].least == -100);
    CHECK(std::string_view(state->presets[25].name) == "Heavyset" && state->presets[25].who == 1);
    for (size_t cut = 0; cut + 1 < text.size(); cut += 13) {
        CHECK(!readBody(std::string_view(text).substr(0, cut)));
    }
    std::srand(3);
    for (int i = 0; i < 3000; i++) { /* no harm from anything else that answers on that port */
        std::string noise = text;
        for (int j = 0; j < 4; j++) {
            noise[static_cast<size_t>(std::rand()) % noise.size()] = static_cast<char>("\t\n 9-z"[std::rand() % 7]);
        }
        if (const std::optional<BodyState> read = readBody(noise)) {
            CHECK(read->groupCount <= 8 && read->controlCount <= 40 && read->presetCount <= BodyState::mostPresets && read->playing >= -1 && read->playing <= 1);
            for (int32_t k = 0; k < read->controlCount; k++) {
                CHECK(read->controls[k].group >= 0 && read->controls[k].group < read->groupCount);
            }
        }
    }
    CHECK(pathOf(BodyAsk::Set, {1, 19, -40}) == "/set/1/19/-40" && pathOf(BodyAsk::Preset, {0, 3, 0}) == "/preset/0/3");
    CHECK(pathOf(BodyAsk::Keep, {0, 0, 0}) == "/keep/off" && pathOf(BodyAsk::Reapply, {}) == "/reapply" && pathOf(BodyAsk::None, {}).empty());
}

/* Plays the game with the menu, with the loader's side in between: either the real one, or this one. */
class MenuPlayer {
  public:
    explicit MenuPlayer(MadeUpGame &game) : game_(game), link_(*game.core->block) { game.isMenuTest = true; }

    void frames(int count, uint32_t held, bool isPaused = false) {
        for (int i = 0; i < count; i++) {
            game_.frame(hud, held, isPaused);
            if (isReal) {
                link_.poll(now / 1000);
            } else if (isAnswering) {
                BodyRequest &request = game_.core->block->bodyRequest;
                if (request.asked != request.answered) {
                    asked.push_back(pathOf(request.what, {request.numbers[0], request.numbers[1], request.numbers[2]}));
                    request.answered = request.asked;
                }
            }
        }
    }
    void press(uint32_t button) {
        frames(3, button);
        frames(3, 0);
    }
    void open() {
        frames(3, buttons::r1);
        frames(3, buttons::r1 | buttons::padDown);
        frames(6, 0);
    }
    /* Goes down to a row and stays there. */
    bool select(int32_t row) {
        for (int32_t i = 0; i < row; i++) {
            press(buttons::padDown);
        }
        return true;
    }

    Movie hud{hudPath};
    std::vector<std::string> asked;
    bool isReal = false;
    bool isAnswering = true;

  private:
    MadeUpGame &game_;
    BodyLink link_;
};

BodyState bodyOn() {
    BodyState state = *readBody(bodyText());
    state.isOn = 1;
    state.keeps = 1;
    state.playing = 0;
    copyText(state.text, "Playing as Lucia. Your sliders are not on the body now. Press Reapply now.");
    return state;
}

/* Presets that the person saved. */
void theOwnPresets() {
    BodyState state = bodyOn();
    CHECK(state.mostOwn == 0);
    std::string text = bodyText();
    std::string sliders = "5";
    for (int i = 1; i < state.controlCount; i++) {
        sliders += " 0";
    }
    text.insert(text.find("sliders\t0"), "own-most\t2\nown\t0\t140\tBeach <day>\t" + sliders + "\nown\t1\t141\tHis\t" + sliders + "\n");
    state = *readBody(text);
    CHECK(state.mostOwn == 2 && state.presetCount == 28 && state.presets[26].id == 140 && state.presets[26].isOwn == 1);
    CHECK(state.presets[3].id == 3 && state.presets[3].isOwn == 0 && pathOf(BodyAsk::Save, {1, 0, 0}) == "/save/1/");
    state.isOn = 1;
    state.playing = 0;

    MadeUpGame game;
    CHECK(game.load(everything()));
    MenuPlayer player(game);
    game.core->block->setBody(state);
    player.frames(settle, 0);
    player.open();
    CHECK(menuFits() && valueOf("Save as new preset") == "Move a slider first" && valueOf("Reset all sliders").empty());
    player.press(buttons::padDown);
    player.press(buttons::padLeft); /* the last one is her own */
    CHECK(valueOf("Preset") == "&lt;  Beach &lt;day&gt; ?  &gt;");
    if (std::getenv("MENU")) {
        dumpMenu("build/menu-3.txt");
    }
    player.press(buttons::cross);
    CHECK(player.asked.back() == "/preset/0/140" && valueOf("Save as new preset") == "Saved");
    player.press(buttons::padDown);
    const size_t before = player.asked.size();
    player.press(buttons::cross);
    CHECK(player.asked.size() == before);

    /* other sliders */
    state.sliders[0][1] = 25;
    game.core->block->setBody(state);
    player.frames(3, 0);
    CHECK(valueOf("Save as new preset") == "Chest" /* no value: the next row */);
    player.press(buttons::cross);
    CHECK(player.asked.back() == "/save/0/" && valueOf("Save as new preset") == "Saving");
    BodyState::Preset &fresh = state.presets[state.presetCount++];
    fresh = {.name = "My preset 1", .who = 0, .id = 142, .isOwn = 1};
    std::copy(std::begin(state.sliders[0]), std::end(state.sliders[0]), fresh.sliders);
    game.core->block->setBody(state);
    player.frames(3, 0);
    CHECK(valueOf("Preset") == "&lt;  My preset 1  &gt;" && valueOf("Save as new preset") == "Saved" && menuFits());
    state.sliders[0][1] = 30;
    game.core->block->setBody(state);
    player.frames(3, 0);
    CHECK(valueOf("Save as new preset") == "Full");
    state.presetCount -= 2; /* deleted on the page while it is on the row */
    game.core->block->setBody(state);
    player.frames(3, 0);
    CHECK(valueOf("Preset") == "&lt;  none  &gt;" && valueOf("Save as new preset") == "Chest");

    /* the rows below still do their own thing */
    player.press(buttons::padDown);
    player.press(buttons::cross);
    CHECK(menuTexts().front() == "Chest");
    player.press(buttons::circle);
    player.select(6);
    player.press(buttons::cross);
    CHECK(player.asked.back() == "/reapply");
}

void theBodyMenu() {
    MadeUpGame game;
    CHECK(game.load(everything()));
    MenuPlayer player(game);
    player.frames(settle, 0);
    player.open(); /* GTA Sliders is not there */
    CHECK(!menuPanel() && game.seen == 0);
    player.frames(2, buttons::r1 | buttons::padDown);
    CHECK(game.seen == (buttons::r1 | buttons::padDown) && game.triggers == 0x80);
    player.frames(2, 0);

    game.core->block->setBody(bodyOn());
    player.frames(3, 0);
    player.frames(3, buttons::padDown); /* the other way round is not it */
    player.frames(3, buttons::r1 | buttons::padDown);
    CHECK(!menuPanel());
    player.frames(3, 0);
    player.frames(3, buttons::r1);
    CHECK(game.seen == buttons::r1);
    player.frames(1, buttons::r1 | buttons::padDown);
    CHECK((game.seen & buttons::padDown) == 0); /* the phone stays away, from the first moment */
    player.frames(5, 0);
    CHECK(menuPanel() && menuTexts().front() == "GTA SLIDERS" && menuFits());
    CHECK(valueOf("Character") == "&lt;  Lucia  &gt;" && valueOf("Preset") == "&lt;  none  &gt;" && valueOf("Reapply by itself") == "On");
    CHECK(valueOf("Hips and butt") == "&gt;");
    if (std::getenv("MENU")) {
        dumpMenu("build/menu-1.txt");
    }

    /* the game gets the sticks, L3, R3 and Options, and nothing else */
    player.frames(1, buttons::l2 | buttons::cross | buttons::l3 | buttons::options);
    CHECK(game.seen == (buttons::l3 | buttons::options) && game.triggers == 0);
    player.frames(3, 0);
    player.frames(longEnough, buttons::l1); /* no note over it */
    CHECK(menuPanel() && !shows("Kerosene"));
    player.frames(3, 0);
    CHECK(player.asked.empty());

    /* a slider */
    player.select(4);
    player.press(buttons::cross);
    CHECK(menuTexts().front() == "Hips and butt" && valueOf("Butt Size") == "0%" && menuFits());
    player.select(6);
    player.press(buttons::padRight);
    CHECK(valueOf("Butt Size") == "+5%" && player.asked.back() == "/set/0/19/5");
    player.frames(60, buttons::r2); /* a second */
    player.frames(3, 0);
    CHECK(valueOf("Butt Size") == "+60%" || valueOf("Butt Size") == "+55%" || valueOf("Butt Size") == "+65%");
    const std::string now60 = valueOf("Butt Size");
    CHECK(player.asked.back() == "/set/0/19/" + now60.substr(1, now60.size() - 2));
    CHECK(menuFits());
    if (std::getenv("MENU")) {
        dumpMenu("build/menu-2.txt");
    }
    player.frames(400, buttons::r2);
    CHECK(valueOf("Butt Size") == "+150%");
    player.frames(400, buttons::l2);
    CHECK(valueOf("Butt Size") == "-50%" && menuFits()); /* no input for less */
    player.frames(3, 0);
    player.press(buttons::square);
    CHECK(valueOf("Butt Size") == "0%" && player.asked.back() == "/set/0/19/0");

    /* an old state doesn't move it back while a request is on its way */
    player.isAnswering = false;
    player.press(buttons::padRight);
    game.core->block->setBody(bodyOn());
    player.frames(20, 0);
    CHECK(valueOf("Butt Size") == "+5%");
    player.isAnswering = true;
    player.frames(5, 0);
    CHECK(valueOf("Butt Size") == "0%"); /* what the program says counts in the end */

    /* back, presets */
    player.press(buttons::circle);
    CHECK(menuTexts().front() == "GTA SLIDERS");
    for (int i = 0; i < 3; i++) {
        player.press(buttons::padUp);
    }
    const size_t before = player.asked.size();
    player.press(buttons::padRight);
    CHECK(valueOf("Preset") == "&lt;  Curvy ?  &gt;" && player.asked.size() == before); /* not before Cross */
    player.press(buttons::padRight);
    player.press(buttons::cross);
    CHECK(valueOf("Preset") == "&lt;  Bombshell  &gt;" && player.asked.back() == "/preset/0/1" && menuFits());
    player.press(buttons::padLeft);
    player.press(buttons::padLeft);
    CHECK(valueOf("Preset") == "&lt;  Runway Model ?  &gt;"); /* only her own */
    player.press(buttons::padUp);
    player.press(buttons::padRight);
    CHECK(valueOf("Character") == "&lt;  Jason  &gt;" && valueOf("Preset") == "&lt;  none  &gt;");
    player.press(buttons::padDown);
    player.press(buttons::padRight);
    CHECK(valueOf("Preset") == "&lt;  Action Hero ?  &gt;");

    /* the rest of the first page: Reapply now is row 8 */
    player.select(7);
    player.press(buttons::cross);
    CHECK(player.asked.back() == "/reapply");
    player.press(buttons::padDown);
    player.press(buttons::cross);
    CHECK(player.asked.back() == "/own");
    player.press(buttons::padDown);
    player.press(buttons::cross);
    CHECK(player.asked.back() == "/keep/off" && valueOf("Reapply by itself") == "Off");
    player.press(buttons::padDown);
    player.press(buttons::cross);
    CHECK(player.asked.back() == "/keep/off" && valueOf("Reset all sliders") == "Press Cross again");
    player.press(buttons::cross);
    CHECK(player.asked.back() == "/reset/1");

    /* closing */
    player.press(buttons::circle);
    CHECK(!menuPanel());
    player.open();
    CHECK(menuPanel());
    player.open(); /* the same buttons close it */
    CHECK(!menuPanel());
    player.open();
    player.frames(3, buttons::cross, true); /* paused */
    CHECK(!menuPanel());
    player.frames(3, buttons::cross);
    CHECK(game.seen == 0); /* still held from the menu */
    player.frames(2, 0);
    player.frames(2, buttons::cross);
    CHECK(game.seen == buttons::cross);
    player.frames(2, 0);
    player.open();
    BodyState off = bodyOn();
    off.isOn = 0; /* the switch, or the program is gone */
    game.core->block->setBody(off);
    player.frames(3, 0);
    CHECK(!menuPanel());

    /* the HUD goes away while it is open: the buttons work again after a second */
    game.core->block->setBody(bodyOn());
    player.frames(3, 0);
    player.open();
    CHECK(menuPanel());
    Movie map(mapPath);
    game.frames(map, 30, buttons::cross);
    CHECK(game.seen == 0);
    game.frames(map, 40, buttons::cross);
    game.frames(map, 3, 0);
    game.frames(map, 3, buttons::cross);
    CHECK(game.seen == buttons::cross);
    CHECK(mostClears == 1);

    /* and the note is as it was */
    player.frames(settle, 0);
    game.isMenuTest = false;
    game.frames(player.hud, longEnough, buttons::l1);
    CHECK(shows("Kerosene") || things.at(1).children.size() == 2);
}

/* Another mod's drawing never gets into it, nor the other way round. */
void theBodyMenuBesideAModThatDraws() {
    MadeUpGame game;
    beforeDrawingMod = reinterpret_cast<uint64_t (*)(void *, uint64_t)>(game.slot(addresses::acquireSlot));
    game.slot(addresses::acquireSlot) = reinterpret_cast<uint64_t>(drawingMod);
    CHECK(game.load(everything()));
    MenuPlayer player(game);
    drawingSlot = &game.slot(addresses::acquireSlot);
    drawingFor = player.hud.holder;
    game.core->block->setBody(bodyOn());
    player.frames(settle, 0);
    player.open();
    player.frames(60, buttons::r2);
    CHECK(menuPanel() && drawingsOfOther > settle && mixUps == 0 && mostClears == 1);
}

/* With the real body-sliders program on this computer (its test program with "serve 9897"). */
void withTheRealProgram() {
    MadeUpGame game;
    CHECK(game.load(everything()));
    MenuPlayer player(game);
    player.isReal = true;
    player.frames(settle, 0);
    player.open();
    CHECK(menuPanel());
    player.select(3);
    player.press(buttons::cross);
    player.select(2);
    player.frames(60, buttons::r2);
    player.frames(100, 0);
    std::printf("Breast Size: %s\n", valueOf("Breast Size").c_str());
    CHECK(valueOf("Breast Size").starts_with("+") && menuFits());
    player.press(buttons::circle);
    player.press(buttons::padUp);
    player.press(buttons::padUp);
    player.press(buttons::padRight);
    player.press(buttons::cross);
    player.frames(150, 0);
    std::printf("Preset: %s\n", valueOf("Preset").c_str());
    for (const std::string &text : menuTexts()) {
        std::printf("  %s\n", text.c_str());
    }
    CHECK(valueOf("Preset") == "&lt;  Curvy  &gt;");
    player.press(buttons::padDown);
    player.press(buttons::padDown);
    player.press(buttons::cross); /* Chest */
    player.press(buttons::padRight);
    player.press(buttons::circle);
    player.press(buttons::padUp);
    player.press(buttons::cross);
    player.frames(150, 0);
    std::printf("Saved: %s, %s\n", valueOf("Preset").c_str(), valueOf("Save as new preset").c_str());
    CHECK(valueOf("Preset") == "&lt;  My preset 1  &gt;" && valueOf("Save as new preset") == "Saved");
    player.press(buttons::padUp);
    player.press(buttons::padLeft);
    player.press(buttons::cross);
    player.frames(150, 0);
    player.press(buttons::padRight);
    player.press(buttons::cross);
    player.frames(150, 0);
    CHECK(valueOf("Preset") == "&lt;  My preset 1  &gt;");
}

void whichGame() {
    {
        const MadeUpGame game("01.003.001", true);
        CHECK(checkGame().state == GameState::Ready);
        console.memory[0].end += remote::pageSize; /* other code than its files say */
        CHECK(checkGame().state == GameState::NotReady);
        console.version = "01.004.000";
        CHECK(checkGame().state == GameState::Unsupported);
    }
    const MadeUpGame game; /* its code can be read, and is not the game's */
    CHECK(checkGame().state == GameState::NotReady);
}

/* The ports are below the mods, and only those of what runs. */
void theWebPages() {
    const auto listOf = [](std::string_view text, const WebPages &pages) {
        Note note = readList(text, [](auto) { return true; });
        addPages(note, text, pages);
        return note;
    };
    const auto is = [](const NoteRow &row, std::string_view name, std::string_view value, bool isBelow) {
        return name == row.name && value == row.buttons && row.below == isBelow;
    };
    const WebPages all = {.address = "192.168.1.20", .sliders = 9897, .replay = 9896, .viceTuner = 6160};
    Note note = listOf("A = L1", all);
    CHECK(note.count == 5);
    CHECK(is(note.rows[1], "Web pages", "192.168.1.20", false));
    CHECK(is(note.rows[2], "GTA Sliders", "port 9897", true));
    CHECK(is(note.rows[3], "GTA Replay", "port 9896", true));
    CHECK(is(note.rows[4], "ViceTuner", "port 6160", true));
    note = listOf("A = L1", {.address = "", .viceTuner = 7000});
    CHECK(note.count == 3 && is(note.rows[1], "Web pages", "", false) && is(note.rows[2], "ViceTuner", "port 7000", true));
    CHECK(listOf("A = L1", {.address = "192.168.1.20"}).count == 1);
    CHECK(listOf("", all).count == 4);
    /* Switched off, and the setting is no mod. */
    CHECK(listOf("ports = off\nA = L1", all).count == 1);
    CHECK(listOf("A = L1\r\n Ports=OFF # no\r\n", all).count == 1);
    CHECK(listOf("ports = on\nA = L1", all).count == 5);
    CHECK(listOf("# ports = off\nA = L1", all).count == 5);
    /* A list that is full, or nearly. */
    for (int32_t rows = Note::mostRows - 5; rows <= Note::mostRows + 2; rows++) {
        std::string text;
        for (int32_t i = 0; i < rows; i++) {
            text += "A = L1\n";
        }
        const int32_t mods = std::min(rows, Note::mostRows);
        note = listOf(text, all);
        CHECK(note.count == (mods + 2 > Note::mostRows ? mods : std::min(mods + 4, Note::mostRows)));
    }
    /* The page of GTA Replay isn't taken for its buttons. */
    SavedButtons saved;
    saved.replay = "L1 + Square";
    note = readList("GTA Replay = L1 + R3", [](auto) { return true; });
    applySaved(note, saved);
    addPages(note, "", all);
    CHECK(is(note.rows[0], "GTA Replay", "L1 + Square", false) && is(note.rows[3], "GTA Replay", "port 9896", true));

    CHECK(viceTunerPort("") == 6160);
    CHECK(viceTunerPort("fps=60\nweb_port=8000\npreset=1\n") == 8000);
    CHECK(viceTunerPort("web_port=80\n") == 6160 && viceTunerPort("web_port=70000") == 6160 && viceTunerPort("web_port=x") == 6160);

    MadeUpGame game;
    Movie hud(hudPath);
    note = everything();
    addPages(note, defaultList, all);
    CHECK(game.load(note));
    game.frames(hud, settle, 0);
    game.frames(hud, longEnough, buttons::l1);
    CHECK(isShown() && shows("Web pages") && shows("192.168.1.20") && shows("port 9897") && shows("port 6160"));
    dump();
}

void whoListens() {
    const int door = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in here = {};
    here.sin_family = AF_INET;
    here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof here;
    CHECK(bind(door, reinterpret_cast<const sockaddr *>(&here), size) == 0);
    CHECK(getsockname(door, reinterpret_cast<sockaddr *>(&here), &size) == 0);
    const uint16_t port = ntohs(here.sin_port);
    CHECK(!isListening(port));
    CHECK(listen(door, 4) == 0);
    CHECK(isListening(port));
    const int visit = accept(door, nullptr, nullptr);
    char letter = 0;
    CHECK(visit >= 0 && recv(visit, &letter, 1, 0) <= 0); /* it leaves without a word */
    close(visit);
    CHECK(findPages("web_port=" + std::to_string(port)).viceTuner == port);
    close(door);
    CHECK(!isListening(port));
    CHECK(findPages("web_port=" + std::to_string(port)).viceTuner == 0);
}

} // namespace

int main() {
    theList();
    theListOfBefore();
    theLiveList();
    theSavedButtons();
    theOpenersOfMenus();
    whatIsOnTheConsole();
    theWebPages();
    whoListens();
    whenItShows("01.003.001", false, Way::Kstuff);
    whenItShows("01.003.001", false, Way::Stub);
    whenItShows("01.003.001", true, Way::Kstuff);
    whenItShows("01.002.001", true, Way::Kstuff);
    newListWhilePlaying();
    longLists();
    anotherHud();
    besideOtherMods();
    besideAModThatDraws(true);
    besideAModThatDraws(false);
    othersInTheSlots();
    severalThreads();
    waitingForQuiet();
    whatBodySlidersSays();
    theBodyMenu();
    theOwnPresets();
    theBodyMenuBesideAModThatDraws();
    if (std::getenv("BODY")) {
        withTheRealProgram();
    }
    whenAHookFails();
    whichGame();
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ps5/kernel.h>

#include "default_list.hpp"
#include "ol_loader/body.hpp"
#include "ol_loader/files.hpp"
#include "ol_loader/inject.hpp"
#include "ol_loader/list.hpp"
#include "ol_loader/log.hpp"
#include "ol_loader/pages.hpp"
#include "ol_loader/remote.hpp"
#include "ol_loader/saved.hpp"
#include "ol_loader/wait.hpp"
#include "ol_version.hpp"

using namespace ol;
using namespace ol::loader;

namespace {

/* Two of them would both change the game. The lock goes away with the process that holds it. */
bool isOnlyLoader() {
    mkdir(files::folder, 0777);
    const int file = open(files::lock, O_CREAT | O_RDWR, 0666);
    return file < 0 || flock(file, LOCK_EX | LOCK_NB) == 0;
}

/* The list of the console, which is made when it is not there. One that the person changed is never replaced. */
std::string loadText() {
    if (std::optional<std::string> text = readFile(files::list)) {
        if (!isOldDefault(*text)) {
            return *text;
        }
        log("list: the old first list was never changed, so it becomes the new one");
    }
    if (!replaceFile(files::list, defaultList)) {
        log("list: could not write ", files::list);
    }
    chmod(files::list, 0666);
    return defaultList;
}

SavedButtons loadSaved() {
    return readSaved([](const char *path) { return readFile(path); });
}

WebPages loadPages() {
    return findPages(readFile("/data/vicetuner/config.txt").value_or(""));
}

Note loadNote(const std::string &text, bool isBodyMenuOn, const SavedButtons &saved, const WebPages &pages) {
    Note note = liveList(text, isBodyMenuOn, [](std::string_view what) { return isOnConsole(what, files::mods); });
    applySaved(note, saved);
    addPages(note, text, pages);
    log("list: ", note.count, " lines on the note");
    if (!saved.replay.empty()) {
        log("list: GTA Replay is set to ", saved.replay);
    }
    return note;
}

/* It may still be starting. */
bool waitForKstuff(const Process &process, int seconds) {
    for (int i = 0; i <= seconds; i++) {
        if (remote::isAvailable(process.id())) {
            return true;
        }
        sleep(1);
    }
    return false;
}

/* Malice takes its time: it is started once the save is loaded, and may first have to start ps5debug. */
std::chrono::seconds quietNeeded() {
    using namespace std::chrono_literals;
    return isOnConsole("/data/malice", files::mods) ? 45s : 20s;
}

std::optional<LoadedCore> injectBy(Game &game, Way way, const Note &note, const Slots &settled) {
    log("inject: with ", way == Way::Kstuff ? "kstuff" : "a stub");
    const std::optional<LoadedCore> core = loadCore(game, way);
    if (!core) {
        return std::nullopt;
    }
    core->block->setNote(note);
    return installHooks(game, *core, way, settled) ? core : std::nullopt;
}

/* When the game's code is there to see, the stub goes first: other mods made with OpenLeonidaMenu use it as well. */
std::optional<LoadedCore> inject(Game &game, const Note &note, const Slots &settled) {
    const bool isHidden = game.process.hidesCode();
    if (!isHidden) {
        if (std::optional<LoadedCore> core = injectBy(game, Way::Stub, note, settled)) {
            return core;
        }
    }
    if (game.process.isGone() || readSlots(game) != settled) {
        return std::nullopt;
    }
    if (!waitForKstuff(game.process, isHidden ? 20 : 2)) {
        log("inject: kstuff does not answer");
        return std::nullopt;
    }
    return injectBy(game, Way::Kstuff, note, settled);
}

/* Until the game closes: saves what the core logs, gives it the list again when that changed, and does what the body menu
 * asks for. */
void stayWith(const Game &game, const LoadedCore &core, std::string text, SavedButtons saved, WebPages pages) {
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    using Line = std::array<char, SharedBlock::logLineSize>;
    constexpr uint32_t lineCount = SharedBlock::logLineCount;
    constexpr int secondsBetweenLooks = 3;
    constexpr int secondsBetweenKnocks = 10;
    constexpr int secondsToStart = 20;
    uint32_t logSeen = 0;
    Settling settling(quietNeeded());
    bool isLast = true; /* or could be */
    BodyLink body(*core.block);
    bool hadBody = false;
    const Clock::time_point start = Clock::now();
    int second = 0;
    while (!game.process.isGone()) {
        usleep(20'000);
        body.poll(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()));
        if (Clock::now() - start < (second + 1) * 1s) {
            continue;
        }
        second++;
        const std::optional<Slots> slots = readSlots(game);
        const bool isOvertaken = slots && slots->render != core.render;
        if (settling.update(isOvertaken && isLast, slots, std::chrono::seconds(1))) {
            isLast = goLast(game, core, core.way, *slots);
        }
        const uint32_t tail = core.block->logTail;
        for (uint32_t i = std::max(logSeen, tail > lineCount ? tail - lineCount : 0); i < tail; i++) {
            Line line = {};
            std::memcpy(line.data(), core.block->logLines[i % lineCount], line.size() - 1);
            log("game: ", line.data());
        }
        logSeen = tail;
        if (second == secondsToStart) {
            log("hooks: ", core.block->renderSeen ? "drawing ok" : "no drawing", ", ",
                core.block->padSeen ? "controller ok" : "no controller");
        }
        const bool isTimeToLook = second % secondsBetweenLooks == 0;
        std::string next = isTimeToLook ? loadText() : text;
        SavedButtons nextSaved = isTimeToLook ? loadSaved() : saved;
        WebPages nextPages = second % secondsBetweenKnocks == 0 ? loadPages() : pages;
        /* GTA Sliders is on the list only while its menu is on. */
        if (next != text || !(nextSaved == saved) || !(nextPages == pages) || body.isOn() != hadBody) {
            text = std::move(next);
            saved = std::move(nextSaved);
            pages = std::move(nextPages);
            hadBody = body.isOn();
            core.block->setNote(loadNote(text, hadBody, saved, pages));
        }
    }
    log("the game closed");
}

} // namespace

int main() {
    if (!isOnlyLoader()) {
        notify("It is already running. Hold L1 in the game.");
        return 0;
    }
    startNewLog();
    log(version::menuName, " ", version::menu, ", firmware ", Hex{kernel_get_fw_version()});
    loadText();
    notify("Running. It says so when it is in the game, 20 to 60 seconds after your save has loaded.");

    while (true) {
        Game game = waitForGame();
        constexpr int mostTries = 4;
        for (int tries = 1; tries <= mostTries; tries++) {
            const std::optional<Slots> settled = waitForQuiet(game, quietNeeded());
            if (!settled) {
                break;
            }
            const std::string text = loadText();
            const SavedButtons saved = loadSaved();
            const WebPages pages = loadPages();
            const Note note = loadNote(text, false, saved, pages); /* stayWith asks GTA Sliders */
            if (const std::optional<LoadedCore> core = inject(game, note, *settled)) {
                notify("Ready. Hold L1 to see your mods' buttons.");
                stayWith(game, *core, text, saved, pages);
                break;
            }
            if (game.process.isGone()) {
                break;
            }
            if (readSlots(game) == settled || tries == mostTries) { /* not because of another mod that was going in */
                notify("It could not get into the game. See ", files::log);
                break;
            }
        }
        while (!game.process.isGone()) {
            sleep(2);
        }
    }
}

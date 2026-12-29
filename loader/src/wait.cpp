#include "ol_loader/wait.hpp"

#include <chrono>
#include <thread>

#include "ol_loader/log.hpp"
#include "ol_version.hpp"
#include "ol_loader/story.hpp"

namespace ol::loader {

namespace {

using namespace std::chrono_literals;
using std::chrono::milliseconds;

/* Follows the game's frames, which stop while it loads. */
class FrameWatch {
  public:
    explicit FrameWatch(const Game &game) : game_(game), last_(read()) {}

    /* Whether there was a new frame within the last two seconds. */
    bool isRunning(milliseconds passed) {
        const std::optional<uint32_t> frame = read();
        if (frame && frame != last_) {
            last_ = frame;
            still_ = 0ms;
        } else {
            still_ += passed;
        }
        return still_ < stall;
    }

  private:
    static constexpr milliseconds stall = 2s;

    [[nodiscard]] std::optional<uint32_t> read() const {
        return game_.process.read<uint32_t>(game_.address(addresses::frameIndex));
    }

    const Game &game_;
    std::optional<uint32_t> last_;
    milliseconds still_ = stall;
};

/* What story mode is still waiting for, or nullptr. */
const char *findMissing(const Game &game, bool isRunning) {
    if (game.process.readPointer(game.address(addresses::playerPed)) == 0) {
        return "the player";
    }
    if (!isStoryHudLoaded(game)) {
        return "the HUD";
    }
    return isRunning ? nullptr : "frames to advance";
}

bool isPaused(const Game &game) {
    constexpr uint32_t pausedByte = 0xFF00;
    return (game.process.read<uint32_t>(game.address(addresses::timeFlags)).value_or(0) & pausedByte) != 0;
}

} // namespace

Game waitForGame() {
    constexpr milliseconds poll = 1s;
    constexpr milliseconds loadLimit = 90s;
    milliseconds loading = 0ms;
    std::string lastDetail;
    bool isRefused = false; /* until this game closes */
    for (;; std::this_thread::sleep_for(poll)) {
        const GameCheck check = checkGame();
        if (check.state != GameState::Ready && check.detail != lastDetail) {
            lastDetail = check.detail;
            log("wait: ", check.detail);
        }
        switch (check.state) {
        case GameState::Ready:
            log("probe: ", check.detail);
            return check.game;

        case GameState::Unsupported:
            if (!isRefused) {
                isRefused = true;
                notify("It doesn't know game version ", check.version, ". Nothing was changed.");
            }
            break;

        case GameState::Missing:
            loading = 0ms;
            isRefused = false;
            break;

        case GameState::NotReady:
            loading += poll;
            if (loading >= loadLimit && !isRefused) {
                isRefused = true;
                logMismatches(check.game);
                notify("It doesn't fit this game. Nothing was changed. See ", files::log);
            }
            break;
        }
    }
}

std::optional<Slots> waitForQuiet(const Game &game, std::chrono::seconds quiet) {
    constexpr milliseconds poll = 100ms;
    FrameWatch frames(game);
    Settling settling(quiet);
    std::optional<Slots> last;
    const char *lastMissing = "";
    while (true) {
        std::this_thread::sleep_for(poll);
        if (game.process.isGone()) {
            log("wait: the game closed; nothing was written");
            return std::nullopt;
        }
        const char *missing = findMissing(game, frames.isRunning(poll));
        if (missing != lastMissing) {
            log("wait: ", missing ? "not in story mode yet, waiting for " : "in story mode", missing ? missing : "");
            lastMissing = missing;
        }
        const std::optional<Slots> now = readSlots(game);
        if (now && now != last) {
            log("wait: slots: render ", Hex{now->render}, ", controller ", Hex{now->pad}, ", scripts ", Hex{now->script});
            last = now;
        }
        if (settling.update(!missing, now, poll) && !isPaused(game)) {
            log("wait: nothing changed for ", static_cast<int32_t>(quiet.count()), " seconds");
            return now;
        }
    }
}

} // namespace ol::loader

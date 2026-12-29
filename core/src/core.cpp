#include "core/atomic.hpp"
#include "core/hold.hpp"
#include "core/host.hpp"
#include "core/hud.hpp"
#include "core/body_menu.hpp"
#include "core/body_view.hpp"
#include "core/note_view.hpp"
#include "core/play.hpp"
#include "ol/game.hpp"
#include "ol/gfx.hpp"
#include "ol/log.hpp"
#include "ol/offsets.hpp"
#include "ol/text.hpp"

namespace ol {

namespace {

enum class Startup : uint8_t { Waiting, Running, Done };

Atomic<Startup> startup;
Atomic<uint32_t> heldButtons;
Gate drawGate;
Atomic<uint64_t> drawingThread;
Atomic<uint64_t> threadsInside[4]; /* that are in ol_core_render */

const Host *activeHost;

/* Only for the render thread. */
Hold hold;
Note note;
uint32_t noteSeen; /* the sequence of the copy above */
bool wasShown;
uint64_t lastDrawn;
bool wasPauseLogged;
int32_t timesLogged;

/* The hooks run on different threads. The first one that gets here starts the core. */
bool ensureStarted() {
    if (startup.load() == Startup::Done) {
        return true;
    }
    const Host *boot = __atomic_load_n(&ol_boot_host, __ATOMIC_ACQUIRE);
    if (!boot || !startup.replace(Startup::Waiting, Startup::Running)) {
        return false;
    }
    startCore(boot);
    return true;
}

void refreshNote() {
    if (__atomic_load_n(&activeHost->shared->noteSequence, __ATOMIC_ACQUIRE) == noteSeen) {
        return;
    }
    static Note next;
    uint32_t sequence = 0;
    if (activeHost->shared->getNote(next, sequence)) {
        __builtin_memcpy(&note, &next, sizeof note);
        noteSeen = sequence;
    }
}

/* In the pause menu L1 turns the pages. */
bool isPaused() {
    constexpr uint32_t pausedByte = 0xFF00;
    return (addresses::timeFlags.variable<uint32_t>() & pausedByte) != 0;
}

void logFlags(const char *what) {
    char line[80];
    TextWriter(line).append(what, ", time flags ", static_cast<int32_t>(addresses::timeFlags.variable<uint32_t>() & 0xFFFFU));
    log(line);
}

void dropViews() {
    dropNoteView();
    dropBodyView();
}

void renderFrame(const void *holder) {
    void *movie = holder ? selectHud(holder, dropViews) : nullptr;
    gfx::setMovie(movie);
    if (!movie) {
        return;
    }
    /* Once in a frame. Another mod's drawing gets here as well, when that mod went in after this one. */
    constexpr uint64_t shortestFrame = 4'000;
    const uint64_t now = clockMicroseconds();
    if (now - lastDrawn < shortestFrame) {
        return;
    }
    lastDrawn = now;
    refreshNote();
    updatePlay();
    updateBodyMenu(heldButtons.load(), isInPlay() && !isPaused(), now);
    renderBodyMenu(now);
    const bool isWanted = !isBodyMenuOpen() && hold.update(heldButtons.load(), note.hold, note.openers, now);
    const bool isShown = isWanted && isInPlay() && !isPaused();
    if (isShown && !wasShown && timesLogged < 3) {
        timesLogged++;
        logFlags("the note is shown");
    }
    if (isWanted && !isShown && !wasPauseLogged && isPaused()) {
        wasPauseLogged = true;
        logFlags("no note while paused");
    }
    wasShown = isShown;
    renderNote(note, isShown, now);
}

using Acquire = uint64_t(void *holder, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f);

/* The same for every call on one thread, and never 0: where its thread-local memory is. */
uint64_t currentThread() {
    uint64_t self = 0;
    __asm__("mov %%fs:0, %0" : "=r"(self));
    return self;
}

bool isFirstInSlot() {
    return addresses::acquireSlot.variable<uint64_t>() == reinterpret_cast<uint64_t>(&ol_core_render);
}

/* Says that this thread is in ol_core_render, until it goes out of scope. */
class Inside {
  public:
    explicit Inside(uint64_t thread) {
        for (const Atomic<uint64_t> &other : threadsInside) {
            if (other.load() == thread) {
                return;
            }
        }
        for (Atomic<uint64_t> &place : threadsInside) {
            if (place.replace(0, thread)) {
                place_ = &place;
                return;
            }
        }
    }
    ~Inside() {
        if (place_) {
            place_->store(0);
        }
    }
    Inside(const Inside &) = delete;
    Inside &operator=(const Inside &) = delete;

    /* False when this thread was in there already, or when there are too many. */
    [[nodiscard]] bool isFirst() const { return place_ != nullptr; }

  private:
    Atomic<uint64_t> *place_ = nullptr;
};

} // namespace

const Host *host() {
    return activeHost;
}

bool OffsetId::isKnown() const {
    return host() && index > 0 && index < offsetCount && host()->offsets[index] != unknownOffset;
}

uint64_t OffsetId::raw() const {
    return isKnown() ? host()->offsets[index] : 0;
}

uint64_t clockMicroseconds() {
    return host() && host()->clock ? host()->clock() : 0;
}

void log(const char *message) {
    if (host()) {
        host()->shared->log(message);
    }
}

void startCore(const Host *host) {
    activeHost = host;
    heldButtons.store(0);
    drawGate.reset();
    drawingThread.store(0);
    for (Atomic<uint64_t> &place : threadsInside) {
        place.store(0);
    }
    lastDrawn = 0;
    wasPauseLogged = false;
    hold = {};
    __builtin_memset(&note, 0, sizeof note);
    noteSeen = 0;
    wasShown = false;
    timesLogged = 0;
    resetHud();
    resetPlay();
    resetNoteView();
    resetBodyMenu();
    resetBodyView();
    startup.store(Startup::Done);
}

extern "C" {

const Host *ol_boot_host;

uint32_t ol_core_pad(uint32_t held) {
    if (!ensureStarted()) {
        return 0;
    }
    heldButtons.store(held);
    activeHost->shared->padSeen = 1;
    return padForBodyMenu(held, clockMicroseconds());
}

/*
 * Drawing makes the engine call Acquire again, on the same thread, and so this. Other mods draw from the same place, and
 * not all of them expect to be called while somebody else draws. So one mod draws at a time:
 * - while this one draws, only the game's own routine is called, and no other mod sees it;
 * - while another one draws, this one stays out of it;
 * - when another one has the slot, it would be asked to draw during ours. So nothing is drawn until the loader has put
 *   this one first again.
 */
uint64_t ol_core_render(void *holder, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    const Host *boot = __atomic_load_n(&ol_boot_host, __ATOMIC_ACQUIRE);
    auto *const previous = reinterpret_cast<Acquire *>(boot->shared->previousRender);
    if (!ensureStarted()) {
        return previous(holder, b, c, d, e, f);
    }
    activeHost->shared->renderSeen = 1;
    const uint64_t thread = currentThread();
    if (drawingThread.load() == thread) {
        return addresses::acquireRoutine.function<Acquire>()(holder, b, c, d, e, f);
    }
    const Inside inside(thread);
    const auto later = reinterpret_cast<Acquire *>(__atomic_load_n(&boot->shared->laterRender, __ATOMIC_ACQUIRE));
    const uint64_t result = (inside.isFirst() && later ? later : previous)(holder, b, c, d, e, f);
    if (inside.isFirst() && isFirstInSlot()) {
        if (const Gate::Pass pass = drawGate.enter()) {
            drawingThread.store(thread);
            renderFrame(holder);
            drawingThread.store(0);
        }
    }
    return result;
}
}

} // namespace ol

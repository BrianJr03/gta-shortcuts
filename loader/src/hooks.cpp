#include "ol_loader/inject.hpp"

#include <array>
#include <vector>

#include <unistd.h>

#include "ol_loader/log.hpp"
#include "ol_loader/stub.hpp"
#include "ol_loader/verify.hpp"

namespace ol::loader {

namespace {

/* A place in the game's data that holds the address of a routine. */
struct Slot {
    const char *name;
    uint64_t address;
    uint64_t routine; /* in it now */
    uint64_t next;    /* what goes in */
};

/* A slot must hold the game's own routine, or one of another mod, which the trampoline then calls. */
bool isExpected(const Game &game, const char *name, uint64_t routine, AddressId own) {
    if (routine == game.address(own)) {
        return true;
    }
    if (isExpectedIn(game, routine, own)) {
        log("hooks: another mod has the ", name, " slot at ", Hex{routine}, ", it stays in use");
        return true;
    }
    log("hooks: the ", name, " slot holds ", Hex{routine});
    return false;
}

/* Puts trampolines one after the other in the room for them. */
uint64_t add(MachineCode &all, uint64_t start, const MachineCode &trampoline) {
    constexpr size_t alignment = 16;
    all.resize((all.size() + alignment - 1) / alignment * alignment);
    const uint64_t address = start + all.size();
    all.insert(all.end(), trampoline.begin(), trampoline.end());
    return address;
}

bool change(const Game &game, Way way, uint64_t place, uint64_t before, uint64_t after) {
    const Process &process = game.process;
    if (way == Way::Kstuff && process.replaceAddress(place, before, after)) {
        return true;
    }
    return !process.hidesCode() && process.read<uint64_t>(place) == before && process.patch(place, bytesOf(after));
}

} // namespace

std::optional<Slots> readSlots(const Game &game) {
    const auto read = [&](AddressId place) { return game.process.read<uint64_t>(game.address(place)); };
    const std::optional<uint64_t> render = read(addresses::acquireSlot);
    const std::optional<uint64_t> pad = read(addresses::padSlot);
    const std::optional<uint64_t> script = read(addresses::scriptSlot);
    if (!render || !pad || !script) {
        return std::nullopt;
    }
    return Slots{.render = *render, .pad = *pad, .script = *script};
}

bool installHooks(const Game &game, const LoadedCore &core, Way way, const Slots &settled) {
    if (readSlots(game) != settled) {
        log("hooks: another mod is going in right now");
        return false;
    }
    if (!isExpected(game, "render", settled.render, addresses::acquireRoutine)) {
        return false;
    }
    if (!isImportLoaded(settled.pad, game.base, game.address(addresses::padStub))) {
        log("hooks: the controller slot is empty again");
        return false;
    }

    MachineCode code;
    const uint64_t start = core.trampolines;
    const std::array<Slot, 2> slots = {{
        {"render", game.address(addresses::acquireSlot), settled.render, core.render},
        {"controller", game.address(addresses::padSlot), settled.pad, add(code, start, padTrampoline(settled.pad, core.pad))},
    }};
    if (code.size() > LoadedCore::trampolinesSize || !game.process.writeVerified(start, code)) {
        log("hooks: could not write the trampolines");
        return false;
    }
    core.block->previousRender = settled.render;
    if (way == Way::Kstuff && !game.process.makeRunnable(start, core.codeSize)) {
        log("hooks: could not make the core run");
        return false;
    }
    for (size_t i = 0; i < slots.size(); i++) {
        const Slot &slot = slots[i];
        if (change(game, way, slot.address, slot.routine, slot.next)) {
            continue;
        }
        log("hooks: could not write the ", slot.name, " hook, undoing the others");
        while (i-- > 0) {
            static_cast<void>(change(game, way, slots[i].address, slots[i].next, slots[i].routine));
        }
        return false;
    }
    log("hooks: render and controller in place");
    return true;
}

bool goLast(const Game &game, const LoadedCore &core, Way way, const Slots &slots) {
    if (core.block->laterRender != 0 || !isExpected(game, "render", slots.render, addresses::acquireRoutine) ||
        slots.render == game.address(addresses::acquireRoutine)) {
        log("hooks: the render slot holds ", Hex{slots.render}, ", the note stays away");
        return false;
    }
    if (!change(game, way, game.address(addresses::acquireSlot), slots.render, core.render)) {
        log("hooks: could not go after the mod at ", Hex{slots.render});
        return false;
    }
    /* A call that is still on its way through that mod must not meet it a second time. */
    usleep(100'000);
    __atomic_store_n(&core.block->laterRender, slots.render, __ATOMIC_RELEASE);
    log("hooks: went after the mod at ", Hex{slots.render});
    return true;
}

} // namespace ol::loader

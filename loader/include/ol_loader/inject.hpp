#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "ol_loader/game.hpp"
#include "ol_loader/slots.hpp"
#include "ol_loader/shared_memory.hpp"

/* The steps that put the core into the game, in order. Each logs what it did or what went wrong. */

namespace ol::loader {

/* How the loader reaches the game. */
enum class Way : uint8_t {
    Kstuff, /* kstuff makes system calls inside the game: none of the game's code is touched, not even for a moment */
    Stub,   /* the game's own thread runs a small stub once, which is removed again */
};

/* Lets the game have the shared memory with a stub, and returns where. For Way::Kstuff there is remote::map. */
std::optional<uint64_t> mapNearCode(const Game &game, const SharedMemory &memory);

/* Where the parts of the core are in the game. */
struct LoadedCore {
    static constexpr size_t trampolinesSize = 0x400;

    uint64_t trampolines; /* room for them */
    uint64_t shared;      /* the SharedBlock */
    SharedBlock *block;   /* the same, here */
    uint64_t pad;         /* the functions for the hooks */
    uint64_t render;
    Way way;
    size_t codeSize; /* from the trampolines on, everything that is code */
};

/* Puts the core and its host table in shared memory, and lets the game have it. */
std::optional<LoadedCore> loadCore(Game &game, Way way);

/* Changes two addresses in the game's data, which lead to the core from then on. What was there is still called, also
 * when it belongs to another mod. They must still hold what they did in `settled`. If one fails, the other is undone. */
bool installHooks(const Game &game, const LoadedCore &core, Way way, const Slots &settled);

/* A mod that went in later has the drawing slot, and calls the core from there. This puts the core first again, which
 * then calls that mod. `slots` is what is there now. Works once. */
bool goLast(const Game &game, const LoadedCore &core, Way way, const Slots &slots);

} // namespace ol::loader

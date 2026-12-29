#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/* The machine code that the loader puts into the game, between the game's own calls and the core. */

namespace ol::loader {

using MachineCode = std::vector<uint8_t>;

/* Calls the routine that was there, and then the core. The game gets the result of that routine. */
MachineCode padTrampoline(uint64_t previous, uint64_t corePad);

/* Short enough for a register, as the game's code cannot be read, not even for a text in it. */
struct SharedMemoryName {
    char text[sizeof(uint64_t)];
};

/* Functions of the console's library, in the game. */
struct SharedMemoryCalls {
    uint64_t open;
    uint64_t map;
    uint64_t close;
};

/*
 * Runs in the game on the frame hook's call. It opens the shared memory of that name and maps it at `place`. Then it
 * stores the address at the start of the memory, where the loader sees it. The game may run this many times before the
 * hook is gone: once something is at that place, mapping fails and changes nothing. It goes on to lockAcquire with the
 * original argument, so the call behaves as before.
 */
MachineCode sharedMemoryStub(const SharedMemoryCalls &calls, const SharedMemoryName &name, uint64_t place,
                             uint32_t size, uint64_t lockAcquire);

} // namespace ol::loader

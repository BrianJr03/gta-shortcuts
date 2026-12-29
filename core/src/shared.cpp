#include "core/shared.hpp"

namespace ol {

/* The other side reads the block at any moment, so each counter changes only after what it counts. */

void SharedBlock::log(const char *message) {
    if (magic != expectedMagic) {
        return;
    }
    const uint32_t line = __atomic_fetch_add(&logTail, 1, __ATOMIC_ACQ_REL);
    TextWriter(logLines[line % logLineCount]).append(message);
}

void SharedBlock::setNote(const Note &next) {
    __atomic_fetch_add(&noteSequence, 1, __ATOMIC_SEQ_CST);
    __builtin_memcpy(&note, &next, sizeof note);
    __atomic_fetch_add(&noteSequence, 1, __ATOMIC_SEQ_CST);
}

bool SharedBlock::getNote(Note &out, uint32_t &sequence) const {
    const uint32_t before = __atomic_load_n(&noteSequence, __ATOMIC_ACQUIRE);
    if ((before & 1U) != 0) {
        return false;
    }
    __builtin_memcpy(&out, &note, sizeof out);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    sequence = before;
    return __atomic_load_n(&noteSequence, __ATOMIC_ACQUIRE) == before;
}

} // namespace ol

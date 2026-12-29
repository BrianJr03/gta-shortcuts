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

namespace {

template <typename T> void give(volatile uint32_t &counter, T &place, const T &next) {
    __atomic_fetch_add(&counter, 1, __ATOMIC_SEQ_CST);
    __builtin_memcpy(&place, &next, sizeof place);
    __atomic_fetch_add(&counter, 1, __ATOMIC_SEQ_CST);
}

template <typename T> bool take(const volatile uint32_t &counter, const T &place, T &out, uint32_t &sequence) {
    const uint32_t before = __atomic_load_n(&counter, __ATOMIC_ACQUIRE);
    if ((before & 1U) != 0) {
        return false;
    }
    __builtin_memcpy(&out, &place, sizeof out);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    sequence = before;
    return __atomic_load_n(&counter, __ATOMIC_ACQUIRE) == before;
}

} // namespace

void SharedBlock::setNote(const Note &next) {
    give(noteSequence, note, next);
}

bool SharedBlock::getNote(Note &out, uint32_t &sequence) const {
    return take(noteSequence, note, out, sequence);
}

void SharedBlock::setBody(const BodyState &next) {
    give(bodySequence, body, next);
}

bool SharedBlock::getBody(BodyState &out, uint32_t &sequence) const {
    return take(bodySequence, body, out, sequence);
}

} // namespace ol

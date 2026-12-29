#pragma once

#include "core/shared.hpp"
#include "ol/native.hpp"
#include "ol/types.hpp"

/* What the loader hands to the core, and the functions its hooks call. */

namespace ol {

/* Stands for an entry the running game version does not have. */
inline constexpr uint64_t unknownOffset = UINT64_MAX;

struct Host {
    uint64_t offsets[offsetCount]; /* live addresses and plain values, by OffsetId::index */
    uint64_t imageBase;
    uint64_t (*clock)(); /* microseconds */
    SharedBlock *shared;
};

/* The table given to startCore, or nullptr before it. */
const Host *host();

void startCore(const Host *host);

/* The loader finds these by name. None of them calls a native. */
extern "C" {

/* After the game read a controller. Returns the buttons that the game shall not see: those of the open menu. */
uint32_t ol_core_pad(uint32_t held);

/* In place of the render context's Acquire. Calls what was there before (SharedBlock::previousRender), then draws. */
uint64_t ol_core_render(void *holder, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f);

/* The loader writes the address of the host table here once everything is in place. */
extern const Host *ol_boot_host;
}

} // namespace ol

#include "ol_loader/inject.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

#include "core/host.hpp"
#include "core_image.hpp"
#include "ol_loader/log.hpp"
#include "ol_loader/relocations.hpp"
#include "ol_loader/verify.hpp"

namespace ol::loader {

namespace {

constexpr size_t aligned(size_t size) {
    constexpr size_t alignment = 64;
    return (size + alignment - 1) / alignment * alignment;
}

/* All code comes first, on pages of its own: it can be run but not written, and the rest the other way round. */
struct Layout {
    static constexpr size_t trampolines = 0;
    static constexpr size_t core = remote::wholePages(LoadedCore::trampolinesSize);
    static constexpr size_t host = core + aligned(image::memorySize);
    static constexpr size_t shared = host + aligned(sizeof(Host));
    static constexpr size_t size = remote::wholePages(shared + sizeof(SharedBlock));
};

/* Puts bytes at a place in the region. */
void put(const SharedMemory &memory, size_t place, Bytes bytes) {
    std::ranges::copy(bytes, memory.bytes().subspan(place).begin());
}

/* The core is linked at 0, and gets the addresses for its place in the game here. */
void putCore(const SharedMemory &memory, uint64_t region) {
    const std::span<uint8_t> core = memory.bytes().subspan(Layout::core, std::size(image::bytes));
    std::ranges::copy(image::bytes, core.begin());
    std::vector<uint64_t> places((image::relocationsEnd - image::relocationsStart) / sizeof(uint64_t));
    if (places.empty()) { /* it has no addresses to adjust */
        return;
    }
    std::memcpy(places.data(), image::bytes + image::relocationsStart, places.size() * sizeof(uint64_t));
    moveAddresses(core, places, region + Layout::core);
}

void putHost(const Game &game, const SharedMemory &memory, uint64_t region, uint64_t clock) {
    const auto host = std::make_unique<Host>();
    for (uint32_t i = 0; i < offsetCount; i++) {
        host->offsets[i] = game.build->entry(i, game.base);
    }
    /* These are addresses in the game, not here. */
    host->imageBase = game.base;
    host->clock = reinterpret_cast<uint64_t (*)()>(clock);
    host->shared = reinterpret_cast<SharedBlock *>(region + Layout::shared);
    put(memory, Layout::host, bytesOf(*host));

    const auto shared = std::make_unique<SharedBlock>();
    shared->magic = SharedBlock::expectedMagic;
    put(memory, Layout::shared, bytesOf(*shared));
}

} // namespace

std::optional<LoadedCore> loadCore(Game &game, Way way) {
    Process &process = game.process;
    const uint64_t clock = process.systemFunction("sceKernelGetProcessTime");
    if (clock == 0) {
        log("map: sceKernelGetProcessTime not found");
        return std::nullopt;
    }
    std::optional<SharedMemory> memory = SharedMemory::create(Layout::size);
    if (!memory) {
        return std::nullopt;
    }
    const std::optional<uint64_t> place =
        way == Way::Kstuff ? remote::map(process.id(), *memory) : mapNearCode(game, *memory);
    SharedMemory::removeName();
    if (!place) {
        log("map: could not share ", Hex{Layout::size}, " bytes with pid ", process.id());
        return std::nullopt;
    }
    const uint64_t region = *place;
    if (way == Way::Stub && !process.makeExecutable(region, Layout::size)) {
        log("map: could not make ", Hex{region}, " executable");
        return std::nullopt;
    }
    putCore(*memory, region);
    putHost(game, *memory, region, clock);
    put(*memory, Layout::core + image::bootHost, bytesOf(uint64_t{region + Layout::host}));
    auto *const block = reinterpret_cast<SharedBlock *>(memory->bytes().data() + Layout::shared);
    process.share(std::move(*memory), region);
    log("map: ", Hex{Layout::size}, " bytes at ", Hex{region});

    const uint64_t core = region + Layout::core;
    return LoadedCore{
        .trampolines = region + Layout::trampolines,
        .shared = region + Layout::shared,
        .block = block,
        .pad = core + image::pad,
        .render = core + image::render,
        .way = way,
        .codeSize = remote::wholePages(Layout::core + image::codeEnd),
    };
}

} // namespace ol::loader

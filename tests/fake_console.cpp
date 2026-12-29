#include "fake_console.hpp"

#include "ol_loader/inject.hpp"
#include "ol_loader/log.hpp"
#include "ol_loader/remote.hpp"

#include <cstdio>
#include <cstring>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

/* The console's part, on this computer: the "game" is this program. */

using namespace ol::loader;

FakeConsole console;

void Process::lookAtCode() {
    hidesCode_ = console.hidesCode;
}
bool Process::readBytes(uint64_t address, std::span<uint8_t> out) const {
    std::memcpy(out.data(), reinterpret_cast<const void *>(address), out.size());
    return true;
}
uint64_t Process::readPointer(uint64_t address) const {
    return read<uint64_t>(address).value_or(0);
}
bool Process::write(uint64_t address, Bytes bytes) const {
    /* The loader has the core's memory too, so it writes there and not into the game's view of it. */
    if (shared_ && address >= sharedPlace_ && address < sharedPlace_ + shared_->bytes().size()) {
        std::memcpy(shared_->bytes().data() + (address - sharedPlace_), bytes.data(), bytes.size());
        return true;
    }
    std::memcpy(reinterpret_cast<void *>(address), bytes.data(), bytes.size());
    return true;
}
bool Process::writeVerified(uint64_t address, Bytes bytes) const {
    return write(address, bytes);
}
bool Process::patch(uint64_t address, Bytes bytes) const {
    return !hidesCode_ && write(address, bytes);
}
bool Process::replaceAddress(uint64_t place, uint64_t before, uint64_t after) const {
    console.slotWrites++;
    return console.slotWrites != console.failingSlotWrite && read<uint64_t>(place) == before &&
           write(place, bytesOf(after));
}
bool Process::makeRunnable(uint64_t address, size_t size) const {
    return mprotect(reinterpret_cast<void *>(address), size, PROT_READ | PROT_EXEC) == 0;
}
bool Process::makeExecutable(uint64_t address, size_t size) const {
    return mprotect(reinterpret_cast<void *>(address), size, PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
}
uint64_t Process::systemFunction(const char * /*name*/) const {
    return reinterpret_cast<uint64_t>(console.clockFunction);
}
std::vector<MemoryRange> Process::memory() const {
    return console.memory;
}
uint64_t Process::base() const {
    return console.base;
}
bool ol::loader::gainDebuggerRights() {
    return true;
}
std::optional<RunningTitle> ol::loader::findRunningTitle(const char *const * /*titleIds*/) {
    return RunningTitle{.process = Process(1), .title = "PPSA38500"};
}
std::optional<std::string> ol::loader::installedVersion(const std::string & /*title*/) {
    return console.version;
}

namespace {

std::optional<uint64_t> mapAgain(const SharedMemory &memory) {
    const int file = shm_open(SharedMemory::name.text, O_RDWR, 0);
    if (file < 0) {
        return std::nullopt;
    }
    void *place = mmap(nullptr, memory.bytes().size(), PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
    close(file);
    return place == MAP_FAILED ? std::nullopt : std::optional(reinterpret_cast<uint64_t>(place));
}

} // namespace

std::optional<uint64_t> remote::map(pid_t /*process*/, const SharedMemory &memory) {
    return mapAgain(memory);
}
std::optional<uint64_t> ol::loader::mapNearCode(const Game & /*game*/, const SharedMemory &memory) {
    return mapAgain(memory);
}

void ol::loader::detail::logLine(const char *line) {
    console.log.append(line).append("\n");
}

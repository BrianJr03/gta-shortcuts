#pragma once

#include "ol_loader/process.hpp"

#include <string>
#include <vector>

struct FakeConsole {
    std::vector<ol::loader::MemoryRange> memory;
    std::string version = "01.003.001";
    uint64_t base = 0;
    bool hidesCode = false;
    int slotWrites = 0;
    int failingSlotWrite = 0; /* counts from 1 */
    uint64_t (*clockFunction)() = nullptr;
    std::string log;
};
extern FakeConsole console;

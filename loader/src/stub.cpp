#include "ol_loader/stub.hpp"

#include <bit>
#include <initializer_list>
#include <utility>

namespace ol::loader {

namespace {

/* Puts instructions one after the other. */
class CodeWriter {
  public:
    /* A jump whose distance is filled in later. */
    struct Jump {
        size_t end;
    };

    CodeWriter &bytes(std::initializer_list<uint8_t> bytes) {
        code_.insert(code_.end(), bytes);
        return *this;
    }

    CodeWriter &bytes(std::span<const uint8_t> bytes) {
        code_.insert(code_.end(), bytes.begin(), bytes.end());
        return *this;
    }

    /* The bytes of an instruction, followed by a number in it. */
    CodeWriter &with32(std::initializer_list<uint8_t> instruction, uint32_t number) {
        return bytes(instruction).number(number);
    }

    CodeWriter &with64(std::initializer_list<uint8_t> instruction, uint64_t number) {
        return bytes(instruction).number(number);
    }

    CodeWriter &loadRax(uint64_t number) { return with64({0x48, 0xb8}, number); }
    CodeWriter &call(uint64_t address) { return loadRax(address).bytes({0xff, 0xd0}); }

    Jump jumpIfNotZero() {
        bytes({0x75, 0x00});
        return {.end = code_.size()};
    }

    Jump jumpIfNegative() {
        bytes({0x78, 0x00});
        return {.end = code_.size()};
    }

    /* The jump goes to what is written next. */
    void land(Jump jump) { code_[jump.end - 1] = static_cast<uint8_t>(code_.size() - jump.end); }

    MachineCode take() { return std::move(code_); }

  private:
    template <typename T> CodeWriter &number(T number) {
        for (size_t i = 0; i < sizeof number; i++) {
            code_.push_back(static_cast<uint8_t>(number >> (8 * i)));
        }
        return *this;
    }

    MachineCode code_;
};

} // namespace

MachineCode padTrampoline(uint64_t previous, uint64_t corePad) {
    CodeWriter code;
    code.bytes({0x53});                   /* push rbx */
    code.bytes({0x41, 0x54});             /* push r12 */
    code.bytes({0x48, 0x83, 0xec, 0x08}); /* sub rsp, 8 (aligns the stack for the calls) */
    code.bytes({0x48, 0x89, 0xf3});       /* mov rbx, rsi (the controller's state) */
    code.call(previous);
    code.bytes({0x49, 0x89, 0xc4}); /* mov r12, rax (the result) */
    code.bytes({0x85, 0xc0});       /* test eax, eax */
    const CodeWriter::Jump failed = code.jumpIfNotZero();
    code.bytes({0x8b, 0x3b}); /* mov edi, [rbx] (the buttons) */
    code.call(corePad);
    code.bytes({0x89, 0xc1});                         /* mov ecx, eax */
    code.bytes({0xf7, 0xd1});                         /* not ecx */
    code.bytes({0x21, 0x0b});                         /* and [rbx], ecx (hides these buttons from the game) */
    code.bytes({0xa9, 0x00, 0x03, 0x00, 0x00});       /* test eax, 0x300 (L2, R2) */
    code.bytes({0x74, 0x06});                         /* je over the next instruction */
    code.bytes({0x66, 0xc7, 0x43, 0x08, 0x00, 0x00}); /* mov word [rbx+8], 0 (how far the two are pressed) */
    code.land(failed);
    code.bytes({0x4c, 0x89, 0xe0});       /* mov rax, r12 */
    code.bytes({0x48, 0x83, 0xc4, 0x08}); /* add rsp, 8 */
    code.bytes({0x41, 0x5c});             /* pop r12 */
    code.bytes({0x5b});                   /* pop rbx */
    code.bytes({0xc3});                   /* ret */
    return code.take();
}

MachineCode sharedMemoryStub(const SharedMemoryCalls &calls, const SharedMemoryName &name, uint64_t place,
                             uint32_t size, uint64_t lockAcquire) {
    constexpr uint32_t openReadWrite = 2;
    constexpr uint32_t mapReadWrite = 3;
    constexpr uint32_t sharedAtFreePlace = 0x91; /* MAP_SHARED | MAP_FIXED | MAP_NO_OVERWRITE */
    constexpr uint32_t errorsStart = 0xfffff000; /* mmap returns -1 to -4095 when it fails */
    CodeWriter code;
    code.bytes({0x53}); /* push rbx */
    code.bytes({0x57}); /* push rdi (the lock) */
    code.loadRax(std::bit_cast<uint64_t>(name));
    code.bytes({0x50});             /* push rax (this also aligns the stack for the calls) */
    code.bytes({0x48, 0x89, 0xe7}); /* mov rdi, rsp */
    code.with32({0xbe}, openReadWrite);
    code.bytes({0x31, 0xd2}); /* xor edx, edx */
    code.call(calls.open);
    code.bytes({0x85, 0xc0}); /* test eax, eax */
    const CodeWriter::Jump failed = code.jumpIfNegative();

    code.bytes({0x89, 0xc3});         /* mov ebx, eax (the file) */
    code.with64({0x48, 0xbf}, place); /* mov rdi, place */
    code.with32({0xbe}, size);
    code.with32({0xba}, mapReadWrite);
    code.with32({0xb9}, sharedAtFreePlace);
    code.bytes({0x41, 0x89, 0xd8}); /* mov r8d, ebx */
    code.bytes({0x45, 0x31, 0xc9}); /* xor r9d, r9d */
    code.call(calls.map);
    code.with32({0x48, 0x3d}, errorsStart); /* cmp rax, -4096 */
    code.bytes({0x73, 0x03});               /* jae over the next instruction */
    code.bytes({0x48, 0x89, 0x00});         /* mov [rax], rax */
    code.bytes({0x89, 0xdf});               /* mov edi, ebx */
    code.call(calls.close);

    code.land(failed);
    code.bytes({0x48, 0x83, 0xc4, 0x08}); /* add rsp, 8 */
    code.bytes({0x5f});                   /* pop rdi */
    code.bytes({0x5b});                   /* pop rbx */
    code.loadRax(lockAcquire);
    code.bytes({0xff, 0xe0}); /* jmp rax */
    return code.take();
}

} // namespace ol::loader

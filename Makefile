# make         "GTA Shortcuts.elf" (needs PS5_PAYLOAD_SDK; see README.md for the version)
# make test    runs the tests on the computer, against a made-up game
B        := build
VERSION  := $(shell cat VERSION)
PY       ?= python3
CXX_CORE ?= clang++
LD_CORE  ?= ld.lld
OBJCOPY  ?= llvm-objcopy
NM       ?= llvm-nm
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CXX_PS5  := $(PS5_PAYLOAD_SDK)/bin/prospero-clang++

WARN     := -Wall -Wextra -Wno-missing-field-initializers -Werror
INC      := -Iinclude -Icore/include -I$(B)/gen -DMS_VERSION='"$(VERSION)"'
CORE     := $(filter-out core/src/mem.cpp,$(wildcard core/src/*.cpp))
HEADERS  := $(shell find include core loader tests -name '*.hpp')
GEN      := $(B)/gen/ol_ids.hpp
CORE_FLAGS := --target=x86_64-unknown-none-elf -ffreestanding -nostdinc++ -fno-builtin -fno-math-errno -fno-stack-protector \
              -fno-jump-tables -fno-exceptions -fno-rtti -fno-threadsafe-statics -Wglobal-constructors -fPIE \
              -fvisibility=hidden -ffunction-sections -fdata-sections -Os -std=c++20 $(WARN) $(INC)
OBJ      := $(patsubst core/src/%.cpp,$(B)/core/%.o,$(CORE) core/src/mem.cpp)

PS5_OBJ  := $(patsubst %.cpp,$(B)/ps5/%.o,$(wildcard loader/src/*.cpp) core/src/text.cpp core/src/shared.cpp)

GTA\ Shortcuts.elf: $(PS5_OBJ)
	$(CXX_PS5) -Wl,--strip-debug -o "$@" $^

$(B)/ps5/%.o: %.cpp $(HEADERS) $(GEN) $(B)/gen/core_image.hpp $(B)/gen/default_list.hpp VERSION
	@mkdir -p $(@D)
	$(CXX_PS5) -std=c++20 -fno-exceptions -fno-rtti $(WARN) -O2 $(INC) -Iloader/include -ffile-prefix-map=$(CURDIR)/= -c $< -o $@

$(GEN): $(wildcard offsets/*.json) tools/gen_offsets.py
	@mkdir -p $(@D) $(B)/none
	$(PY) tools/gen_offsets.py --base offsets --menu $(B)/none --out $(@D)

$(B)/gen/default_list.hpp: shortcuts.txt
	@mkdir -p $(@D)
	(echo '#pragma once'; echo 'inline constexpr char defaultList[] = R"list('"$$(cat $<)"; echo ')list";') > $@

$(B)/core/%.o: core/src/%.cpp $(HEADERS) $(GEN)
	@mkdir -p $(@D)
	$(CXX_CORE) $(CORE_FLAGS) -c $< -o $@

$(B)/core.elf: $(OBJ) core/core.ld
	$(LD_CORE) -pie --no-dynamic-linker -z notext --pack-dyn-relocs=relr --build-id=none --gc-sections -T core/core.ld -o $@ $(OBJ)

$(B)/gen/core_image.hpp: $(B)/core.elf tools/embed_core.py
	$(OBJCOPY) -O binary $< $(B)/core.img
	$(NM) $< > $(B)/core.sym
	$(PY) tools/embed_core.py --image $(B)/core.img --symbols $(B)/core.sym --out $@

test: $(B)/tests
	$(B)/tests

$(B)/tests: tests/test.cpp tests/fake_console.cpp $(addprefix loader/src/,list.cpp saved.cpp pages.cpp body.cpp stub.cpp hooks.cpp verify.cpp game.cpp builds.cpp tables.cpp \
            map.cpp shared_memory.cpp relocations.cpp) core/src/text.cpp core/src/shared.cpp $(HEADERS) $(GEN) $(B)/gen/default_list.hpp $(B)/gen/core_image.hpp
	$(CXX_CORE) -std=c++20 -O1 -g -fsanitize=undefined -fno-sanitize=function -fsanitize-trap=all $(WARN) $(INC) \
	    -Iloader/include -Itests -o $@ $(filter %.cpp,$^) -lrt

clean:
	rm -rf $(B) "GTA Shortcuts.elf"

.PHONY: test clean

TC      := $(OO_PS4_TOOLCHAIN)
CC      := clang
CXX     := clang++
LD      := ld.lld
DEFS    := -DIMGUI_DISABLE_FILE_FUNCTIONS -DIMGUI_DISABLE_DEMO_WINDOWS -DIMGUI_DISABLE_DEBUG_TOOLS
CFLAGS  := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -isysroot $(TC) -isystem $(TC)/include
CXXFLAGS:= --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -fno-exceptions -fno-rtti -fno-threadsafe-statics -O2 -isysroot $(TC) -isystem $(TC)/include/c++/v1 -isystem $(TC)/include -Isource -Iimgui $(DEFS)
# Dear ImGui's core references libc symbols such as __assert_fail and localtime_r.
LDFLAGS := -m elf_x86_64 -pie --script $(TC)/link.x -e _init --eh-frame-hdr -L$(TC)/lib -lc -lkernel -lSceLibcInternal -lScePad
SRC     := source/main.cpp source/havik_ui.cpp source/havik_draw_data.cpp source/havik_input.cpp imgui/imgui.cpp imgui/imgui_draw.cpp imgui/imgui_tables.cpp imgui/imgui_widgets.cpp
OBJ     := $(addprefix build/,$(notdir $(SRC:.cpp=.o))) build/crtprx.o
vpath %.cpp source imgui

all: build/HAVIK.prx

build:
	mkdir -p build

build/%.o: %.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/crtprx.o: crt/crtprx.c | build
	$(CC) $(CFLAGS) -c $< -o $@

build/HAVIK.prx: $(OBJ)
	$(LD) $(OBJ) -o build/HAVIK.elf $(LDFLAGS)
	$(TC)/bin/linux/create-fself -in=build/HAVIK.elf -out=build/HAVIK.oelf --lib=build/HAVIK.prx --paid 0x3800000000000011

clean:
	rm -rf build

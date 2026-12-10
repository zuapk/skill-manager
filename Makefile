CXX     ?= g++
CC      ?= gcc
WINDRES ?= windres

TARGET      := SkillManager.exe
TEST_TARGET := build/run_tests.exe

CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter -DUNICODE -D_UNICODE \
            -DIMGUI_DISABLE_OBSOLETE_FUNCTIONS -Isrc -Ithird_party/imgui -Ithird_party/imgui/backends -Ithird_party/miniz
CFLAGS   := -O2 -DMINIZ_NO_STDIO -Ithird_party/miniz

LDFLAGS  := -mwindows -municode -static -static-libgcc -static-libstdc++ -s \
            -ld3d11 -ldxgi -ld3dcompiler -ldwmapi -lwinhttp -lole32 -luuid -lshell32 -lgdi32 -limm32

APP_CXX_SRCS := \
	src/main.cpp \
	src/app.cpp \
	src/path_safety.cpp \
	src/skill_ops.cpp \
	src/skill_scanner.cpp \
	src/github_import.cpp \
	src/ui_theme.cpp \
	third_party/imgui/imgui.cpp \
	third_party/imgui/imgui_draw.cpp \
	third_party/imgui/imgui_tables.cpp \
	third_party/imgui/imgui_widgets.cpp \
	third_party/imgui/backends/imgui_impl_win32.cpp \
	third_party/imgui/backends/imgui_impl_dx11.cpp

CORE_CXX_SRCS := \
	src/path_safety.cpp \
	src/skill_ops.cpp \
	src/skill_scanner.cpp \
	src/github_import.cpp

APP_OBJS := $(patsubst %.cpp,build/%.o,$(APP_CXX_SRCS)) build/third_party/miniz/miniz.o build/src/app_res.o
CORE_OBJS := $(patsubst %.cpp,build/%.o,$(CORE_CXX_SRCS)) build/third_party/miniz/miniz.o

.PHONY: all test clean

all: $(TARGET)

$(TARGET): $(APP_OBJS)
	$(CXX) -o $@ $^ $(LDFLAGS)

build/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/third_party/miniz/miniz.o: third_party/miniz/miniz.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/src/app_res.o: src/app.rc src/app.manifest
	@mkdir -p $(dir $@)
	$(WINDRES) src/app.rc -O coff -o $@

test: $(TEST_TARGET)
	./$(TEST_TARGET)

$(TEST_TARGET): tests/test_main.cpp $(CORE_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -o $@ $^ -static -static-libgcc -static-libstdc++ -lwinhttp -lole32 -luuid -lshell32

clean:
	rm -rf build $(TARGET)

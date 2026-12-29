# tile-project build
#
# Modern make build: pkg-config for flags, header dependency tracking
# (-MMD -MP) so incremental builds only recompile what actually changed,
# parallel-safe rules (make -j), and build artifacts kept under build/.

CXX ?= g++

# Project flags are unconditional so a stray user-provided CXXFLAGS
# cannot silently drop -std=c++23 (the code needs C++20/23 features).
# Extra flags go through EXTRA_CXXFLAGS / EXTRA_LDLIBS instead.
PROJECT_CXXFLAGS := -std=c++23 -O2 -g -Wall -Wextra

PKGS := sdl2 SDL2_image SDL2_ttf jsoncpp

ifeq ($(shell pkg-config --exists $(PKGS) && echo ok || echo missing),missing)
$(error pkg-config could not find $(PKGS). On Debian/Ubuntu run: \
sudo apt install libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libjsoncpp-dev)
endif

PROJECT_CXXFLAGS += $(shell pkg-config --cflags $(PKGS))
PROJECT_LDLIBS   := $(shell pkg-config --libs $(PKGS))

CXXFLAGS := $(PROJECT_CXXFLAGS) $(EXTRA_CXXFLAGS)
LDLIBS   := $(PROJECT_LDLIBS) $(EXTRA_LDLIBS)

DEPFLAGS := -MMD -MP

SRC := $(wildcard src/*.cc)
OBJ := $(patsubst src/%.cc,build/%.o,$(SRC))
DEP := $(OBJ:.o=.d)

TARGET := bin/game

# Remove the target if a recipe fails, so a broken link never leaves a
# stale binary that make considers up to date.
.DELETE_ON_ERROR:

.PHONY: all clean run smoke

all: $(TARGET)

$(TARGET): $(OBJ)
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) $(OBJ) -o $@ $(LDLIBS)

build/%.o: src/%.cc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

-include $(DEP)

run: $(TARGET)
	./$(TARGET)

# Headless self-check: boots, walks around, verifies the frame renders.
smoke: $(TARGET)
	./$(TARGET) --smoke 3

clean:
	$(RM) -r build bin

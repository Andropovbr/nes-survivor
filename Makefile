PROJECT := nes-survivor
BUILD_DIR := build
PERF_BUILD_DIR := $(BUILD_DIR)/performance

CC65 ?= cc65
CA65 ?= ca65
LD65 ?= ld65
CL65 ?= cl65
SIM65 ?= sim65
MESEN ?= Mesen

ifeq ($(OS),Windows_NT)
PYTHON ?= python
else
PYTHON ?= python3
endif

CFLAGS := -t nes -Oirs --standard c99 --warnings-as-errors -I include
AFLAGS := -t nes --warnings-as-errors -I include --bin-include-dir assets
LDFLAGS := -C cfg/nrom.cfg --warnings-as-errors

C_MODULES := main game input rng animation metasprite player soldier_animation_data \
	weapon_sword enemy bat_animation_data xp_gem game_flow screen level_up hud
ASM_MODULES := crt0 nmi nes chr
C_ASM := $(addprefix $(BUILD_DIR)/c_,$(addsuffix .s,$(C_MODULES)))
C_OBJECTS := $(addprefix $(BUILD_DIR)/c_,$(addsuffix .o,$(C_MODULES)))
ASM_OBJECTS := $(addprefix $(BUILD_DIR)/,$(addsuffix .o,$(ASM_MODULES)))
OBJECTS := $(ASM_OBJECTS) $(C_OBJECTS)

ROM := $(BUILD_DIR)/$(PROJECT).nes
MAP := $(BUILD_DIR)/$(PROJECT).map
LABELS := $(BUILD_DIR)/$(PROJECT).lbl
TEST_BIN := $(BUILD_DIR)/test_logic

PERF_C_ASM := $(addprefix $(PERF_BUILD_DIR)/c_,$(addsuffix .s,$(C_MODULES)))
PERF_C_OBJECTS := $(addprefix $(PERF_BUILD_DIR)/c_,$(addsuffix .o,$(C_MODULES)))
PERF_ASM_OBJECTS := $(addprefix $(PERF_BUILD_DIR)/,$(addsuffix .o,$(ASM_MODULES)))
PERF_OBJECTS := $(PERF_ASM_OBJECTS) $(PERF_C_OBJECTS)
PERF_ROM := $(PERF_BUILD_DIR)/$(PROJECT).nes

.PHONY: all clean test test-runtime test-performance

all: $(ROM)

$(BUILD_DIR):
	$(PYTHON) tools/build_dir.py create

$(PERF_BUILD_DIR):
	$(PYTHON) tools/build_dir.py create-performance

$(BUILD_DIR)/c_%.s: src/%.c include/tuning.h | $(BUILD_DIR)
	$(CC65) $(CFLAGS) --add-source -o $@ $<

$(BUILD_DIR)/c_%.o: $(BUILD_DIR)/c_%.s
	$(CA65) $(AFLAGS) -o $@ $<

$(BUILD_DIR)/%.o: src/%.s | $(BUILD_DIR)
	$(CA65) $(AFLAGS) -o $@ $<

$(BUILD_DIR)/chr.o: assets/game.chr

$(PERF_BUILD_DIR)/c_%.s: src/%.c include/tuning.h | $(PERF_BUILD_DIR)
	$(CC65) $(CFLAGS) -DPLAYER_INITIAL_HP=255U --add-source -o $@ $<

$(PERF_BUILD_DIR)/c_%.o: $(PERF_BUILD_DIR)/c_%.s
	$(CA65) $(AFLAGS) -o $@ $<

$(PERF_BUILD_DIR)/%.o: src/%.s | $(PERF_BUILD_DIR)
	$(CA65) $(AFLAGS) -o $@ $<

$(PERF_BUILD_DIR)/chr.o: assets/game.chr

$(ROM): $(OBJECTS) cfg/nrom.cfg
	$(LD65) $(LDFLAGS) -m $(MAP) -Ln $(LABELS) -o $@ $(OBJECTS) nes.lib

$(PERF_ROM): $(PERF_OBJECTS) cfg/nrom.cfg
	$(LD65) $(LDFLAGS) -m $(PERF_BUILD_DIR)/$(PROJECT).map \
		-Ln $(PERF_BUILD_DIR)/$(PROJECT).lbl -o $@ $(PERF_OBJECTS) nes.lib

TEST_SOURCES := tests/test_logic.c src/game_flow.c src/input.c src/rng.c src/animation.c \
	src/metasprite.c src/player.c src/soldier_animation_data.c \
	src/weapon_sword.c src/enemy.c src/bat_animation_data.c src/xp_gem.c src/level_up.c \
	src/hud.c

$(TEST_BIN): $(TEST_SOURCES) include/input.h include/rng.h include/nes.h \
	include/tuning.h include/game_flow.h include/animation.h include/metasprite.h include/player.h \
	include/soldier_animation_data.h include/weapon_sword.h include/enemy.h \
	include/bat_animation_data.h include/xp_gem.h include/level_up.h include/hud.h | $(BUILD_DIR)
	$(CL65) -t sim6502 --standard c99 --warnings-as-errors -DUNIT_TEST -I include -o $@ $(TEST_SOURCES)

test: $(ROM) $(TEST_BIN)
	$(SIM65) $(TEST_BIN)
	$(PYTHON) tests/validate_rom.py $(ROM) $(MAP) $(LABELS)

test-runtime: $(ROM)
	$(MESEN) --testrunner $(ROM) tests/mesen_game_states.lua
	$(MESEN) --testrunner $(ROM) tests/mesen_player.lua
	$(MESEN) --testrunner $(ROM) tests/mesen_player_damage.lua
	$(MESEN) --testrunner $(ROM) tests/mesen_level_up.lua

test-performance: $(PERF_ROM)
	$(MESEN) --testrunner $(PERF_ROM) tests/mesen_bat_stress.lua

clean:
	$(PYTHON) tools/build_dir.py clean

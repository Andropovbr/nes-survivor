# Configurable Max HP Upgrade Implementation Plan

> **For agentic workers:** Use superpowers:executing-plans to implement and verify the change.

**Goal** Make the existing HP upgrade configurable and show its value in the level-up menu.

**Architecture** `include/tuning.h` owns the gain. `src/player.c` applies it with saturating byte arithmetic, and `src/screen.c` uses it to initialize the existing menu row at compile time.

**Tech stack** cc65, sim65, Mesen 2, and the existing NROM build.

**Spec** `docs/superpowers/specs/2026-12-03-level-up-max-hp-design.md`

## Global constraints

- Default gain is 1 HP. Accept integers from 1 through 255.
- Cap each HP value at 255. Keep the modal 16 tiles wide and retain its cursor and VRAM transfer path.

## Review focus

- Verify the two HP values after upgrading a wounded player and after reaching the cap.
- Check label padding and cursor position for single-, double-, and triple-digit gains.
- Check level advancement, modal dismissal, and HUD refresh through the existing controller flow.

## Implementation and validation

- [x] Extend the logic and Mesen checks in `tests/test_logic.c` and `tests/mesen_level_up.lua`. With a gain of 10, check that a player at 4/5 HP reaches 14/15 and the menu shows `MAXHP+10`. Run against the original behavior and confirm the mismatches.
- [x] Define and validate `LEVEL_UP_HP_GAIN` in `include/tuning.h`. Apply it in `player_apply_level_up(uint8_t choice_index)` and derive the menu digits in `src/screen.c`. Track the header in the Makefile so incremental builds include tuning edits.
- [x] Run `make clean test`, exercise the full Mesen runtime suite at the default gain, and verify the level-up scenario with gains of 10 and 255.
- [x] Compare the default linker maps, update the existing Portuguese implementation note and both branch logs, and review the final diff.

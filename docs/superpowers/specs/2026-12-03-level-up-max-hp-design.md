# Configurable max HP upgrade

The second level-up choice uses `LEVEL_UP_HP_GAIN` in `include/tuning.h`. The value defaults to 1 and accepts integers from 1 through 255. Confirming the choice adds that amount to both maximum and current HP, with each value capped at 255. A character at 3/5 HP reaches 4/6 with the default or 5/7 with a gain of 2.

The existing confirmation path applies the bonus in `player_apply_level_up` and refreshes the HP bar through the existing HUD update. The sword and speed choices keep their current behavior. A speed bonus is a follow-up idea that can be measured by comparing horizontal displacement over a fixed number of gameplay frames.

## Approaches

- Keep `MAX HP+1` in the current menu row and accept single-digit gains. This keeps the label format and restricts tuning to 1–9.
- Use the current label for single-digit gains and compact its spacing for two or three digits, such as `2. MAXHP+10` or `2.MAXHP+255`. This fits all supported values in the existing 16-tile row. The user selected this approach.

Generate the label digits as compile-time constants from `LEVEL_UP_HP_GAIN`. This keeps the existing menu dimensions, cursor column, and PPU write path.

## Validation

Extend the existing logic tests to check damaged HP, a nondefault gain, and saturation. In Mesen, exercise the level-up menu with the default gain and a multi-digit gain, verify the displayed amount, and confirm the bonus through the controller path. Record the outcomes and measured ROM and RAM impact in the implementation note and branch logs.

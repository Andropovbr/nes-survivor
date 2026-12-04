#include "screen.h"

#include <stdint.h>

#include "hud.h"
#include "nes.h"
#include "tuning.h"

#define SCREEN_NAMETABLE_BASE UINT16_C(0x2000)
#define SCREEN_TILE_COLUMNS    32U
#define SCREEN_TILE_COUNT      UINT16_C(1024)
#define SCREEN_BLANK_TILE      UINT8_C(0x00)

#define PRESENTED_BY_ROW       12U
#define PRESENTED_BY_COLUMN    10U
#define CREDIT_ROW             14U
#define CREDIT_COLUMN           7U
#define TITLE_ROW              12U
#define TITLE_COLUMN           10U
#define TITLE_PROMPT_ROW       16U
#define TITLE_PROMPT_COLUMN    10U
#define GAME_OVER_ROW          14U
#define GAME_OVER_COLUMN       11U

#define LEVEL_UP_MODAL_ROW_START    10U
#define LEVEL_UP_MODAL_ROW_COUNT    8U
#define LEVEL_UP_MODAL_COL_START    8U
#define LEVEL_UP_MODAL_COL_COUNT    16U
#define LEVEL_UP_CURSOR_ROW_START   13U
#define LEVEL_UP_CURSOR_ROW_COUNT   3U
#define LEVEL_UP_CURSOR_COLUMN      10U

#define TITLE_PROMPT_UPDATE_NONE 0U
#define TITLE_PROMPT_UPDATE_SHOW 1U
#define TITLE_PROMPT_UPDATE_HIDE 2U

#define PPU_REGISTER(address) (*(volatile uint8_t *)(address))

static const uint8_t presented_by_text[] = "PRESENTED BY";
static const uint8_t credit_text[] = "CODIGO E CARTUCHO";
static const uint8_t title_text[] = "NES SURVIVOR";
static const uint8_t game_over_text[] = "GAME OVER";
static const uint8_t modal_row_top[]     = "+--------------+";
static const uint8_t modal_row_title[]   = "|  LEVEL UP!   |";
static const uint8_t modal_row_empty[]   = "|              |";
static const uint8_t modal_row_choice1[] = "|   1. SWORD +1|";
/* Compact the label so its decimal gain fits in the same 16-tile row. */
static const uint8_t modal_row_choice2[LEVEL_UP_MODAL_COL_COUNT + 1U] = {
    '|', ' ', ' ', ' ', '2', '.',
#if LEVEL_UP_HP_GAIN < 100U
    ' ',
#endif
    'M', 'A', 'X',
#if LEVEL_UP_HP_GAIN < 10U
    ' ',
#endif
    'H', 'P', '+',
#if LEVEL_UP_HP_GAIN >= 100U
    '0' + LEVEL_UP_HP_GAIN / 100U,
#endif
#if LEVEL_UP_HP_GAIN >= 10U
    '0' + LEVEL_UP_HP_GAIN / 10U % 10U,
#endif
    '0' + LEVEL_UP_HP_GAIN % 10U, '|', 0U
};
static const uint8_t modal_row_choice3[] = "|   3. SPEED +1|";
static const uint8_t modal_row_bottom[]  = "+--------------+";

static const uint8_t * const modal_rows[LEVEL_UP_MODAL_ROW_COUNT] = {
    modal_row_top,
    modal_row_title,
    modal_row_empty,
    modal_row_choice1,
    modal_row_choice2,
    modal_row_choice3,
    modal_row_empty,
    modal_row_bottom
};

/* NMI reads these symbols directly for the fixed 11-tile VBlank update. */
const uint8_t screen_title_prompt_text[] = "PRESS START";
volatile uint8_t screen_title_prompt_update;

static const uint8_t hud_initial_rows[64] = {
    'H', 'P', ':', HUD_TILE_HEART, ' ',
    HUD_TILE_BAR_FULL, HUD_TILE_BAR_FULL, HUD_TILE_BAR_FULL,
    HUD_TILE_BAR_FULL, HUD_TILE_BAR_FULL, HUD_TILE_BAR_FULL,
    ' ', ' ', ' ',
    'X', 'P', ':', ' ',
    HUD_TILE_BAR_EMPTY, HUD_TILE_BAR_EMPTY, HUD_TILE_BAR_EMPTY,
    HUD_TILE_BAR_EMPTY, HUD_TILE_BAR_EMPTY, HUD_TILE_BAR_EMPTY,
    HUD_TILE_BAR_EMPTY, HUD_TILE_BAR_EMPTY, HUD_TILE_BAR_EMPTY,
    HUD_TILE_BAR_EMPTY,
    'L', 'V',
    '0', '1',

    'W', 'P', 'N', ':', ' ',
    HUD_TILE_SWORD, ' ',
    HUD_TILE_SLOT_EMPTY, ' ',
    HUD_TILE_SLOT_EMPTY, ' ',
    HUD_TILE_SLOT_EMPTY, ' ',
    ' ', ' ', ' ',
    'B', 'N', 'S', ':', ' ',
    HUD_TILE_SLOT_EMPTY, ' ',
    HUD_TILE_SLOT_EMPTY, ' ',
    HUD_TILE_SLOT_EMPTY, ' ',
    HUD_TILE_SLOT_EMPTY, ' ',
    ' ', ' ', ' '
};

static void ppu_set_address(uint16_t address)
{
    (void)PPU_REGISTER(NES_PPUSTATUS);
    PPU_REGISTER(NES_PPUADDR) = (uint8_t)(address >> 8U);
    PPU_REGISTER(NES_PPUADDR) = (uint8_t)address;
}

static void screen_disable_rendering(void)
{
    PPU_REGISTER(NES_PPUCTRL) = 0U;
    PPU_REGISTER(NES_PPUMASK) = 0U;
}

static void screen_enable_rendering(void)
{
    PPU_REGISTER(NES_PPUSCROLL) = 0U;
    PPU_REGISTER(NES_PPUSCROLL) = 0U;
    PPU_REGISTER(NES_PPUCTRL) = NES_PPUCTRL_GAME;
    PPU_REGISTER(NES_PPUMASK) = NES_PPUMASK_GAME;
}

static void screen_wait_for_vblank(void)
{
    while ((PPU_REGISTER(NES_PPUSTATUS) & NES_PPUSTATUS_VBLANK) == 0U) {
    }
}

static void screen_clear_nametable(void)
{
    uint8_t page;
    uint8_t tile;

    ppu_set_address(SCREEN_NAMETABLE_BASE);
    for (page = 0U; page < 4U; ++page) {
        tile = 0U;
        do {
            PPU_REGISTER(NES_PPUDATA) = SCREEN_BLANK_TILE;
            ++tile;
        } while (tile != 0U);
    }
}

static void screen_load_background_palette(void)
{
    ppu_set_address(UINT16_C(0x3F00));
    PPU_REGISTER(NES_PPUDATA) = UINT8_C(0x0F);
    PPU_REGISTER(NES_PPUDATA) = UINT8_C(0x30);
    PPU_REGISTER(NES_PPUDATA) = UINT8_C(0x10);
    PPU_REGISTER(NES_PPUDATA) = UINT8_C(0x00);
}

static void screen_write_text(uint8_t row, uint8_t column,
                              const uint8_t *text)
{
    uint16_t address = (uint16_t)(SCREEN_NAMETABLE_BASE +
                                  (uint16_t)row * SCREEN_TILE_COLUMNS +
                                  column);

    ppu_set_address(address);
    while (*text != 0U) {
        PPU_REGISTER(NES_PPUDATA) = *text;
        ++text;
    }
}

static void screen_hide_all_sprites(void)
{
    uint8_t sprite;

    for (sprite = 0U; sprite < 64U; ++sprite) {
        oam_shadow[(uint8_t)(sprite * 4U)] = UINT8_C(0xFF);
    }
}

void screen_show_presented_by(void)
{
    screen_title_prompt_update = TITLE_PROMPT_UPDATE_NONE;
    screen_disable_rendering();
    screen_hide_all_sprites();
    screen_clear_nametable();
    screen_load_background_palette();
    screen_write_text(PRESENTED_BY_ROW, PRESENTED_BY_COLUMN,
                      presented_by_text);
    screen_write_text(CREDIT_ROW, CREDIT_COLUMN, credit_text);
    screen_wait_for_vblank();
    screen_enable_rendering();
}

void screen_show_title(void)
{
    screen_title_prompt_update = TITLE_PROMPT_UPDATE_NONE;
    screen_disable_rendering();
    screen_hide_all_sprites();
    screen_clear_nametable();
    screen_load_background_palette();
    screen_write_text(TITLE_ROW, TITLE_COLUMN, title_text);
    screen_write_text(TITLE_PROMPT_ROW, TITLE_PROMPT_COLUMN,
                      screen_title_prompt_text);
    screen_wait_for_vblank();
    screen_enable_rendering();
}

void screen_set_title_prompt_visible(uint8_t visible)
{
    /* NMI consumes this mode on the next VBlank and writes all 11 tiles. */
    if (visible != 0U) {
        screen_title_prompt_update = TITLE_PROMPT_UPDATE_SHOW;
    } else {
        screen_title_prompt_update = TITLE_PROMPT_UPDATE_HIDE;
    }
}

void screen_show_gameplay(void)
{
    uint8_t i;

    screen_title_prompt_update = TITLE_PROMPT_UPDATE_NONE;
    screen_disable_rendering();
    screen_hide_all_sprites();
    screen_clear_nametable();
    screen_load_background_palette();
    ppu_set_address(SCREEN_NAMETABLE_BASE);
    for (i = 0U; i < 64U; ++i) {
        PPU_REGISTER(NES_PPUDATA) = hud_initial_rows[i];
    }
    screen_wait_for_vblank();
    screen_enable_rendering();
}

void screen_show_game_over(void)
{
    screen_title_prompt_update = TITLE_PROMPT_UPDATE_NONE;
    screen_disable_rendering();
    screen_hide_all_sprites();
    screen_clear_nametable();
    screen_load_background_palette();
    screen_write_text(GAME_OVER_ROW, GAME_OVER_COLUMN, game_over_text);
    screen_wait_for_vblank();
    screen_enable_rendering();
}

void screen_show_level_up_modal(uint8_t cursor)
{
    uint8_t r;

    screen_disable_rendering();
    screen_hide_all_sprites();
    for (r = 0U; r < LEVEL_UP_MODAL_ROW_COUNT; ++r) {
        screen_write_text((uint8_t)(LEVEL_UP_MODAL_ROW_START + r),
                          LEVEL_UP_MODAL_COL_START,
                          modal_rows[r]);
    }
    if (cursor < LEVEL_UP_CURSOR_ROW_COUNT) {
        ppu_set_address((uint16_t)(SCREEN_NAMETABLE_BASE +
                                   (uint16_t)(LEVEL_UP_CURSOR_ROW_START + cursor) *
                                   SCREEN_TILE_COLUMNS +
                                   LEVEL_UP_CURSOR_COLUMN));
        PPU_REGISTER(NES_PPUDATA) = (uint8_t)'>';
    }
    screen_wait_for_vblank();
    screen_enable_rendering();
}

volatile uint8_t screen_level_up_cursor_update;

void screen_update_level_up_cursor(uint8_t cursor)
{
    screen_level_up_cursor_update = (uint8_t)(cursor + 1U);
}

void screen_hide_level_up_modal(void)
{
    uint8_t r;
    uint8_t c;

    screen_disable_rendering();
    for (r = 0U; r < LEVEL_UP_MODAL_ROW_COUNT; ++r) {
        ppu_set_address((uint16_t)(SCREEN_NAMETABLE_BASE +
                                   (uint16_t)(LEVEL_UP_MODAL_ROW_START + r) *
                                   SCREEN_TILE_COLUMNS +
                                   LEVEL_UP_MODAL_COL_START));
        for (c = 0U; c < LEVEL_UP_MODAL_COL_COUNT; ++c) {
            PPU_REGISTER(NES_PPUDATA) = SCREEN_BLANK_TILE;
        }
    }
    screen_wait_for_vblank();
    screen_enable_rendering();
}

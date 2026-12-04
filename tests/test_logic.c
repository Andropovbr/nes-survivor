#include <stdint.h>

#include "enemy.h"
#include "game_flow.h"
#include "hud.h"
#include "input.h"
#include "level_up.h"
#include "metasprite.h"
#include "nes.h"
#include "player.h"
#include "rng.h"
#include "soldier_animation_data.h"
#include "tuning.h"
#include "weapon_sword.h"
#include "xp_gem.h"

#if MAX_EQUIPPED_WEAPONS != 4U
#error "unexpected initial weapon capacity"
#endif

#if LEVEL_UP_CHOICE_COUNT != 3U
#error "unexpected initial choice count"
#endif

#if PLAYER_INITIAL_HP != 5U
#error "unexpected initial player HP"
#endif

#if PLAYER_HIT_COOLDOWN_FRAMES != 30U
#error "unexpected player hit cooldown"
#endif

#if PLAYER_HITBOX_WIDTH_PIXELS != 16U || \
    PLAYER_HITBOX_HEIGHT_PIXELS != 16U
#error "unexpected player damage hitbox"
#endif

#if UINT8_MAX != 255U || UINT16_MAX != 65535U
#error "unexpected fixed-width integer representation"
#endif

#if (NES_PPUCTRL_GAME & NES_PPUCTRL_BACKGROUND_TABLE_1000) == 0U
#error "background must use pattern table 1 at $1000"
#endif

#if (NES_PPUCTRL_GAME & NES_PPUCTRL_SPRITE_TABLE_1000) != 0U
#error "sprites must use pattern table 0 at $0000"
#endif

#if NES_PPUCTRL_GAME != 0x90U
#error "game PPUCTRL must enable NMI with BG $1000 and sprites $0000"
#endif

static uint8_t failures;

/* Page alignment matters only in the NES linker target, not pure logic tests. */
uint8_t oam_shadow[256];
volatile uint8_t vram_buffer_len;
uint8_t vram_buffer_addr_hi;
uint8_t vram_buffer_addr_lo;
uint8_t vram_buffer_data[32];

#define CHECK(condition)       \
    do {                       \
        if (!(condition)) {    \
            ++failures;        \
        }                      \
    } while (0)

/* Test-only entry point compiled by input.c when UNIT_TEST is defined. */
void input_test_apply(uint8_t sample);

static uint8_t active_enemy_count(void)
{
    uint8_t index;
    uint8_t count = 0U;

    for (index = 0U; index < MAX_ACTIVE_ENEMIES; ++index) {
        count = (uint8_t)(count + enemy_is_active(index));
    }
    return count;
}

/* Satisfies input.c without NES hardware in the sim6502 test target. */
uint8_t nes_read_controller(void)
{
    return 0U;
}

static void test_rng(void)
{
    rng_seed(UINT16_C(0xACE1));
    CHECK(rng_next_u16() == UINT16_C(0xD30F));
    CHECK(rng_next_u16() == UINT16_C(0xF1A5));
    CHECK(rng_next_u8() == UINT8_C(0x34));

    rng_seed(UINT16_C(0xACE1));
    CHECK(rng_next_u16() == UINT16_C(0xD30F));

    rng_seed(UINT16_C(0));
    CHECK(rng_next_u16() == UINT16_C(0x8181));
}

static void test_input_edges(void)
{
    input_test_apply(0U);
    input_test_apply((uint8_t)(BUTTON_A | BUTTON_RIGHT));
    CHECK(input_current() == (uint8_t)(BUTTON_A | BUTTON_RIGHT));
    CHECK(input_pressed() == (uint8_t)(BUTTON_A | BUTTON_RIGHT));
    CHECK(input_released() == 0U);
    CHECK(input_down(BUTTON_A) == 1U);
    CHECK(input_down(BUTTON_LEFT) == 0U);

    input_test_apply((uint8_t)(BUTTON_A | BUTTON_LEFT));
    CHECK(input_pressed() == BUTTON_LEFT);
    CHECK(input_released() == BUTTON_RIGHT);

    input_test_apply(0U);
    CHECK(input_pressed() == 0U);
    CHECK(input_released() == (uint8_t)(BUTTON_A | BUTTON_LEFT));
}

static void test_game_flow(void)
{
    uint16_t frame;

    game_flow_init();
    CHECK(game_flow_state() == GAME_STATE_PRESENTED_BY);
    CHECK(game_flow_title_prompt_visible() == 0U);

    for (frame = 0U; frame < PRESENTED_BY_DURATION_FRAMES - 1U; ++frame) {
        game_flow_update(0U);
        CHECK(game_flow_state() == GAME_STATE_PRESENTED_BY);
    }
    game_flow_update(0U);
    CHECK(game_flow_state() == GAME_STATE_TITLE);
    CHECK(game_flow_title_prompt_visible() == 1U);

    for (frame = 0U; frame < TITLE_BLINK_HALF_PERIOD_FRAMES - 1U; ++frame) {
        game_flow_update(0U);
        CHECK(game_flow_title_prompt_visible() == 1U);
    }
    game_flow_update(0U);
    CHECK(game_flow_title_prompt_visible() == 0U);
    for (frame = 0U; frame < TITLE_BLINK_HALF_PERIOD_FRAMES; ++frame) {
        game_flow_update(0U);
    }
    CHECK(game_flow_title_prompt_visible() == 1U);

    game_flow_update(BUTTON_START);
    CHECK(game_flow_state() == GAME_STATE_PLAYING);

    game_flow_enter_game_over();
    CHECK(game_flow_state() == GAME_STATE_GAME_OVER);
    game_flow_update(0U);
    CHECK(game_flow_state() == GAME_STATE_GAME_OVER);
    game_flow_update(BUTTON_START);
    CHECK(game_flow_state() == GAME_STATE_TITLE);
    CHECK(game_flow_title_prompt_visible() == 1U);

    game_flow_init();
    input_test_apply(0U);
    input_test_apply(BUTTON_START);
    game_flow_update(input_pressed());
    CHECK(game_flow_state() == GAME_STATE_TITLE);
    input_test_apply(BUTTON_START);
    game_flow_update(input_pressed());
    CHECK(game_flow_state() == GAME_STATE_TITLE);
    input_test_apply(0U);
    game_flow_update(input_pressed());
    input_test_apply(BUTTON_START);
    game_flow_update(input_pressed());
    CHECK(game_flow_state() == GAME_STATE_PLAYING);

    game_flow_enter_level_up();
    CHECK(game_flow_state() == GAME_STATE_LEVEL_UP);
    game_flow_update(BUTTON_A);
    CHECK(game_flow_state() == GAME_STATE_LEVEL_UP);
    game_flow_exit_level_up();
    CHECK(game_flow_state() == GAME_STATE_PLAYING);

    game_flow_init();
    CHECK(game_flow_state() == GAME_STATE_PRESENTED_BY);
    CHECK(game_flow_title_prompt_visible() == 0U);
}

static void test_player_direction_and_animation_selection(void)
{
    player_init();
    CHECK(player_x() == PLAYER_INITIAL_X);
    CHECK(player_y() == PLAYER_INITIAL_Y);
    CHECK(player_facing() == PLAYER_FACING_RIGHT);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_IDLE);
    CHECK(player_current_frame() == 0U);
    CHECK(player_frame_timer() == 12U);

    player_update(BUTTON_RIGHT);
    CHECK(player_x() == (uint8_t)(PLAYER_INITIAL_X + 1U));
    CHECK(player_facing() == PLAYER_FACING_RIGHT);
    CHECK(player_is_moving() == 1U);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_MOVEMENT);
    CHECK(player_current_frame() == 0U);
    CHECK(player_frame_timer() == 12U);

    player_update(BUTTON_UP);
    CHECK(player_y() == (uint8_t)(PLAYER_INITIAL_Y - 1U));
    CHECK(player_facing() == PLAYER_FACING_RIGHT);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_MOVEMENT);
    CHECK(player_frame_timer() == 11U);

    player_update(BUTTON_LEFT);
    CHECK(player_facing() == PLAYER_FACING_LEFT);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_MOVEMENT);
    CHECK(player_current_frame() == 0U);
    CHECK(player_frame_timer() == 10U);

    player_update(BUTTON_DOWN);
    CHECK(player_facing() == PLAYER_FACING_LEFT);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_MOVEMENT);

    player_update(0U);
    CHECK(player_is_moving() == 0U);
    CHECK(player_facing() == PLAYER_FACING_LEFT);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_IDLE);
    CHECK(player_current_frame() == 0U);
    CHECK(player_frame_timer() == 12U);
}

static void test_player_diagonal_and_bounds(void)
{
    uint16_t updates;

    player_init();
    player_update((uint8_t)(BUTTON_UP | BUTTON_LEFT));
    CHECK(player_x() == (uint8_t)(PLAYER_INITIAL_X - 1U));
    CHECK(player_y() == (uint8_t)(PLAYER_INITIAL_Y - 1U));
    CHECK(player_facing() == PLAYER_FACING_LEFT);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_MOVEMENT);

    player_init();
    player_update((uint8_t)(BUTTON_DOWN | BUTTON_RIGHT));
    CHECK(player_x() == (uint8_t)(PLAYER_INITIAL_X + 1U));
    CHECK(player_y() == (uint8_t)(PLAYER_INITIAL_Y + 1U));
    CHECK(player_facing() == PLAYER_FACING_RIGHT);

    player_init();
    player_update((uint8_t)(BUTTON_UP | BUTTON_RIGHT));
    CHECK(player_x() == (uint8_t)(PLAYER_INITIAL_X + 1U));
    CHECK(player_y() == (uint8_t)(PLAYER_INITIAL_Y - 1U));
    CHECK(player_facing() == PLAYER_FACING_RIGHT);

    player_init();
    player_update((uint8_t)(BUTTON_DOWN | BUTTON_LEFT));
    CHECK(player_x() == (uint8_t)(PLAYER_INITIAL_X - 1U));
    CHECK(player_y() == (uint8_t)(PLAYER_INITIAL_Y + 1U));
    CHECK(player_facing() == PLAYER_FACING_LEFT);

    for (updates = 0U; updates < 255U; ++updates) {
        player_update((uint8_t)(BUTTON_UP | BUTTON_LEFT));
    }
    CHECK(player_x() == PLAYER_MIN_X);
    CHECK(player_y() == PLAYER_MIN_Y);

    for (updates = 0U; updates < 255U; ++updates) {
        player_update((uint8_t)(BUTTON_DOWN | BUTTON_RIGHT));
    }
    CHECK(player_x() == PLAYER_MAX_X);
    CHECK(player_y() == PLAYER_MAX_Y);

    player_update((uint8_t)(BUTTON_LEFT | BUTTON_RIGHT));
    CHECK(player_x() == PLAYER_MAX_X);
    CHECK(player_is_moving() == 0U);
}

static void test_player_contact_damage_and_cooldown(void)
{
    uint8_t update;
    uint8_t hit;

    player_init();
    CHECK(player_hp() == PLAYER_INITIAL_HP);
    CHECK(player_hit_cooldown() == 0U);
    CHECK(player_take_contact_damage() == 1U);
    CHECK(player_hp() == (uint8_t)(PLAYER_INITIAL_HP - 1U));
    CHECK(player_hit_cooldown() == PLAYER_HIT_COOLDOWN_FRAMES);
    CHECK(player_take_contact_damage() == 0U);
    CHECK(player_hp() == (uint8_t)(PLAYER_INITIAL_HP - 1U));

    for (update = 0U; update < PLAYER_HIT_COOLDOWN_FRAMES - 1U;
         ++update) {
        player_update(0U);
        CHECK(player_take_contact_damage() == 0U);
    }
    CHECK(player_hit_cooldown() == 1U);
    player_update(0U);
    CHECK(player_hit_cooldown() == 0U);
    CHECK(player_take_contact_damage() == 1U);

    for (hit = 2U; hit < PLAYER_INITIAL_HP; ++hit) {
        for (update = 0U; update < PLAYER_HIT_COOLDOWN_FRAMES; ++update) {
            player_update(0U);
        }
        CHECK(player_take_contact_damage() == 1U);
    }
    CHECK(player_hp() == 0U);
    CHECK(player_take_contact_damage() == 0U);
}

static void test_enemy_player_contact_bounds(void)
{
    uint8_t hitbox_x;
    uint8_t hitbox_y;

    player_init();
    hitbox_x = player_hitbox_x();
    hitbox_y = player_hitbox_y();
    CHECK(hitbox_x ==
          (uint8_t)(PLAYER_INITIAL_X +
                    PLAYER_HITBOX_RIGHT_X_OFFSET_PIXELS));
    CHECK(hitbox_y ==
          (uint8_t)(PLAYER_INITIAL_Y + PLAYER_HITBOX_Y_OFFSET_PIXELS));

    enemy_init();
    enemy_test_set(0U, 1U, hitbox_x, hitbox_y);
    CHECK(enemy_overlaps_player(hitbox_x, hitbox_y) == 1U);

    enemy_test_set(0U, 1U,
                   (uint8_t)(hitbox_x + PLAYER_HITBOX_WIDTH_PIXELS),
                   hitbox_y);
    CHECK(enemy_overlaps_player(hitbox_x, hitbox_y) == 0U);
    enemy_test_set(0U, 1U,
                   (uint8_t)(hitbox_x + PLAYER_HITBOX_WIDTH_PIXELS - 1U),
                   hitbox_y);
    CHECK(enemy_overlaps_player(hitbox_x, hitbox_y) == 1U);

    enemy_test_set(0U, 1U, hitbox_x,
                   (uint8_t)(hitbox_y + PLAYER_HITBOX_HEIGHT_PIXELS));
    CHECK(enemy_overlaps_player(hitbox_x, hitbox_y) == 0U);
    enemy_test_set(0U, 1U, hitbox_x,
                   (uint8_t)(hitbox_y + PLAYER_HITBOX_HEIGHT_PIXELS - 1U));
    CHECK(enemy_overlaps_player(hitbox_x, hitbox_y) == 1U);

    /* A Bat ending exactly at the right-facing body's back edge overlaps only
     * the visual scabbard/empty area and must not damage the player. */
    enemy_test_set(0U, 1U, (uint8_t)(hitbox_x - BAT_WIDTH_PIXELS), hitbox_y);
    CHECK(enemy_overlaps_player(hitbox_x, hitbox_y) == 0U);

    enemy_test_set(0U, 0U, hitbox_x, hitbox_y);
    CHECK(enemy_overlaps_player(hitbox_x, hitbox_y) == 0U);

    player_update(BUTTON_LEFT);
    CHECK(player_hitbox_x() ==
          (uint8_t)(player_x() + PLAYER_HITBOX_LEFT_X_OFFSET_PIXELS));
    CHECK(player_hitbox_y() ==
          (uint8_t)(player_y() + PLAYER_HITBOX_Y_OFFSET_PIXELS));
}

static void test_animation_duration_and_loop(void)
{
    uint16_t updates;

    player_init();
    player_update(BUTTON_RIGHT);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_MOVEMENT);
    CHECK(player_current_frame() == 0U);
    CHECK(player_frame_timer() == 12U);

    for (updates = 0U; updates < 11U; ++updates) {
        player_update(BUTTON_RIGHT);
        CHECK(player_current_frame() == 0U);
    }
    CHECK(player_frame_timer() == 1U);

    player_update(BUTTON_RIGHT);
    CHECK(player_current_frame() == 1U);
    CHECK(player_frame_timer() == 12U);

    for (updates = 0U; updates < 12U; ++updates) {
        player_update(BUTTON_RIGHT);
    }

    CHECK(player_current_frame() == 0U);
    CHECK(player_frame_timer() == 12U);
}

static void test_metasprite_rendering_and_idle_flip(void)
{
    OamRenderer renderer;

    player_init();
    player_update(BUTTON_LEFT);
    oam_renderer_init(&renderer);
    player_render(&renderer);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_MOVEMENT);
    CHECK(renderer.next_sprite == 7U);
    CHECK(oam_shadow[0] == (uint8_t)(PLAYER_INITIAL_Y - 1U));
    CHECK(oam_shadow[1] == 0x00U);
    CHECK(oam_shadow[2] == NES_SPRITE_FLIP_HORIZONTAL);
    CHECK(oam_shadow[3] == (uint8_t)(player_x() + 8U));
    CHECK(oam_shadow[6] == 0x00U);
    CHECK(oam_shadow[7] == player_x());
    player_update(0U);
    oam_renderer_begin(&renderer);
    CHECK(renderer.next_sprite == 0U);
    CHECK(oam_shadow[0] == UINT8_C(0xFF));
    CHECK(oam_shadow[24] == UINT8_C(0xFF));
    player_render(&renderer);
    CHECK(player_current_animation() == SOLDIER_ANIMATION_IDLE);
    CHECK(oam_shadow[2] == NES_SPRITE_FLIP_HORIZONTAL);
    CHECK(oam_shadow[3] == (uint8_t)(player_x() + 8U));
    CHECK(oam_shadow[6] == 0x00U);
    CHECK(oam_shadow[7] == player_x());
}

static void test_automatic_sword_attack_and_rendering(void)
{
    OamRenderer renderer;
    WeaponSwordHitbox hitbox;
    uint8_t updates;

    player_init();
    weapon_sword_init();
    CHECK(weapon_sword_is_attacking() == 0U);
    CHECK(weapon_sword_hitbox(&hitbox, player_x(), player_y(), 0U) == 0U);

    weapon_sword_update();
    CHECK(weapon_sword_is_attacking() == 1U);
    CHECK(weapon_sword_active_frames() == SWORD_ATTACK_ACTIVE_FRAMES);
    CHECK(weapon_sword_frames_until_attack() ==
          (uint8_t)(SWORD_ATTACK_COOLDOWN_FRAMES - 1U));
    CHECK(weapon_sword_hitbox(&hitbox, player_x(), player_y(), 0U) == 1U);
    CHECK(hitbox.x == (int16_t)(PLAYER_INITIAL_X + PLAYER_WIDTH_PIXELS));
    CHECK(hitbox.y ==
          (int16_t)(PLAYER_INITIAL_Y + SWORD_VERTICAL_OFFSET_PIXELS));
    CHECK(hitbox.width == SWORD_WIDTH_PIXELS);
    CHECK(hitbox.height == 16U);

    oam_renderer_init(&renderer);
    player_render(&renderer);
    CHECK(weapon_sword_render(&renderer, player_x(), player_y(), 0U) == 2U);
    CHECK(renderer.next_sprite == 9U);
    CHECK(oam_shadow[28] ==
          (uint8_t)(PLAYER_INITIAL_Y + SWORD_VERTICAL_OFFSET_PIXELS - 1U));
    CHECK(oam_shadow[29] == 0x08U);
    CHECK(oam_shadow[30] == 0x00U);
    CHECK(oam_shadow[31] == (uint8_t)(PLAYER_INITIAL_X + PLAYER_WIDTH_PIXELS));
    CHECK(oam_shadow[33] == 0x09U);

    for (updates = 0U; updates < (SWORD_ATTACK_ACTIVE_FRAMES - 1U);
         ++updates) {
        weapon_sword_update();
    }
    CHECK(weapon_sword_active_frames() == 1U);
    weapon_sword_update();
    CHECK(weapon_sword_is_attacking() == 0U);
    CHECK(weapon_sword_hitbox(&hitbox, player_x(), player_y(), 0U) == 0U);

    for (updates = SWORD_ATTACK_ACTIVE_FRAMES;
         updates < SWORD_ATTACK_COOLDOWN_FRAMES; ++updates) {
        weapon_sword_update();
    }
    CHECK(weapon_sword_is_attacking() == 1U);
    CHECK(weapon_sword_active_frames() == SWORD_ATTACK_ACTIVE_FRAMES);

    player_update(BUTTON_LEFT);
    oam_renderer_begin(&renderer);
    player_render(&renderer);
    CHECK(weapon_sword_render(&renderer, player_x(), player_y(), 1U) == 2U);
    CHECK(oam_shadow[30] == NES_SPRITE_FLIP_HORIZONTAL);
    CHECK(oam_shadow[31] == (uint8_t)(player_x() - SWORD_WIDTH_PIXELS));
}

static void test_enemy_spawn_movement_collision_and_saturation(void)
{
    OamRenderer renderer;
    uint16_t update;
    uint8_t before_x;
    uint8_t before_y;
    uint8_t target_x;
    uint8_t target_y;
    uint8_t movement_remainder;
    uint8_t expected_movement;
    WeaponSwordHitbox hitbox;

    rng_seed(INITIAL_RNG_SEED);
    enemy_init();
    xp_gem_init();
    for (update = 0U; update < BAT_INITIAL_SPAWN_DELAY_FRAMES - 1U;
         ++update) {
        enemy_update(120U, 100U);
    }
    CHECK(active_enemy_count() == 0U);
    enemy_update(120U, 100U);
    CHECK(active_enemy_count() == 1U);
    CHECK(enemy_is_active(0U) != 0U);

    oam_renderer_init(&renderer);
    enemy_render(&renderer);
    CHECK(renderer.next_sprite == 2U);
    CHECK(oam_shadow[0] == (uint8_t)(enemy_y(0U) - 1U));
    CHECK(oam_shadow[3] == enemy_x(0U));
    CHECK(oam_shadow[7] == (uint8_t)(enemy_x(0U) + 8U));
    if (enemy_is_facing_right(0U) != 0U) {
        CHECK(oam_shadow[1] == UINT8_C(0x0A));
        CHECK(oam_shadow[2] == UINT8_C(0x01));
        CHECK(oam_shadow[5] == UINT8_C(0x0B));
        CHECK(oam_shadow[6] == UINT8_C(0x01));
    } else {
        CHECK(oam_shadow[1] == UINT8_C(0x0B));
        CHECK(oam_shadow[2] ==
              (uint8_t)(UINT8_C(0x01) | NES_SPRITE_FLIP_HORIZONTAL));
        CHECK(oam_shadow[5] == UINT8_C(0x0A));
        CHECK(oam_shadow[6] ==
              (uint8_t)(UINT8_C(0x01) | NES_SPRITE_FLIP_HORIZONTAL));
    }

    for (update = 0U; update < BAT_SPAWN_INTERVAL_FRAMES - 1U; ++update) {
        enemy_update(120U, 100U);
    }
    CHECK(active_enemy_count() == 1U);
    enemy_update(120U, 100U);
    CHECK(active_enemy_count() == 2U);

    before_x = enemy_x(0U);
    before_y = enemy_y(0U);
    target_x = before_x < 120U ? BAT_MAX_X : BAT_MIN_X;
    target_y = before_y < 116U ? BAT_MAX_Y : BAT_MIN_Y;
    movement_remainder = (uint8_t)(
        ((BAT_INITIAL_SPAWN_DELAY_FRAMES + BAT_SPAWN_INTERVAL_FRAMES) *
         BAT_MOVEMENT_SPEED_SUBPIXELS) %
        BAT_POSITION_SUBPIXELS_PER_PIXEL);
    expected_movement = (uint8_t)(
        (movement_remainder + 16U * BAT_MOVEMENT_SPEED_SUBPIXELS) /
        BAT_POSITION_SUBPIXELS_PER_PIXEL);
    for (update = 0U; update < 16U; ++update) {
        enemy_update(target_x, target_y);
    }
    CHECK(enemy_x(0U) == (uint8_t)(before_x < target_x
                                        ? before_x + expected_movement
                                        : before_x - expected_movement));
    CHECK(enemy_y(0U) == (uint8_t)(before_y < target_y
                                        ? before_y + expected_movement
                                        : before_y - expected_movement));

    hitbox.x = enemy_x(0U);
    hitbox.y = enemy_y(0U);
    hitbox.width = BAT_WIDTH_PIXELS;
    hitbox.height = BAT_HEIGHT_PIXELS;
    enemy_apply_sword_hitbox(&hitbox);
    CHECK(enemy_is_active(0U) == 0U);
    CHECK(active_enemy_count() == 1U);
    CHECK(xp_gem_active_count() == 1U);
    CHECK(xp_gem_x(0U) == (uint8_t)((uint8_t)hitbox.x + 4U));
    CHECK(xp_gem_y(0U) == (uint8_t)hitbox.y);

    for (update = 0U;
         update < (uint16_t)(BAT_SPAWN_INTERVAL_FRAMES *
                             (MAX_ACTIVE_ENEMIES + 2U));
         ++update) {
        enemy_update(120U, 100U);
    }
    CHECK(active_enemy_count() == MAX_ACTIVE_ENEMIES);
    CHECK(enemy_is_active(MAX_ACTIVE_ENEMIES) == 0U);
    CHECK(enemy_x(MAX_ACTIVE_ENEMIES) == 0U);
    CHECK(enemy_y(MAX_ACTIVE_ENEMIES) == 0U);
}

static void test_xp_gem_collection_condensation_and_rendering(void)
{
    OamRenderer renderer;
    uint8_t index;
    uint16_t represented_drops = 0U;

    xp_gem_init();
    for (index = 0U; index < MAX_ACTIVE_XP_GEMS; ++index) {
        xp_gem_spawn((uint8_t)(16U + index * 24U), 40U);
    }
    xp_gem_spawn(17U, 40U);
    CHECK(xp_gem_active_count() == MAX_ACTIVE_XP_GEMS);
    for (index = 0U; index < MAX_ACTIVE_XP_GEMS; ++index) {
        represented_drops = (uint16_t)(represented_drops +
                                       xp_gem_drop_units(index));
    }
    CHECK(represented_drops == (uint16_t)(MAX_ACTIVE_XP_GEMS + 1U));
    CHECK(xp_gem_drop_units(0U) == 2U);

    oam_renderer_init(&renderer);
    xp_gem_render(&renderer);
    CHECK(renderer.next_sprite == MAX_ACTIVE_XP_GEMS);
    CHECK(oam_shadow[0] == 39U);
    CHECK(oam_shadow[1] == UINT8_C(0x14));
    CHECK(oam_shadow[2] == UINT8_C(0x03));
    CHECK(oam_shadow[3] == 16U);

    CHECK(xp_gem_update(16U, 40U) == 2U);
    CHECK(xp_gem_active_count() == (uint8_t)(MAX_ACTIVE_XP_GEMS - 1U));
    CHECK(xp_gem_is_active(0U) == 0U);
    CHECK(xp_gem_drop_units(0U) == 0U);

    xp_gem_spawn(220U, 200U);
    CHECK(xp_gem_active_count() == MAX_ACTIVE_XP_GEMS);
    CHECK(xp_gem_x(0U) == 220U);
    CHECK(xp_gem_y(0U) == 200U);
    CHECK(xp_gem_drop_units(0U) == 1U);

    renderer.next_sprite = NES_OAM_SPRITE_CAPACITY;
    xp_gem_render(&renderer);
    CHECK(renderer.next_sprite == NES_OAM_SPRITE_CAPACITY);
    CHECK(xp_gem_is_active(MAX_ACTIVE_XP_GEMS) == 0U);
    CHECK(xp_gem_drop_units(MAX_ACTIVE_XP_GEMS) == 0U);
}

static void update_until_enemy_step(uint8_t target_x, uint8_t target_y)
{
    uint8_t update;

    for (update = 0U;
         update < (uint8_t)((BAT_POSITION_SUBPIXELS_PER_PIXEL +
                             BAT_MOVEMENT_SPEED_SUBPIXELS - 1U) /
                            BAT_MOVEMENT_SPEED_SUBPIXELS);
         ++update) {
        enemy_update(target_x, target_y);
    }
}

static void test_enemy_separation(void)
{
    enemy_init();
    enemy_test_set(0U, 1U, 100U, 100U);
    enemy_test_set(1U, 1U, 104U, 100U);
    update_until_enemy_step(200U, 200U);
    CHECK(enemy_x(0U) == 99U);
    CHECK(enemy_x(1U) == 105U);
    CHECK(enemy_y(0U) == 101U);
    CHECK(enemy_y(1U) == 101U);
    CHECK(enemy_is_facing_right(0U) == 0U);
    CHECK(enemy_is_facing_right(1U) != 0U);

    enemy_init();
    enemy_test_set(0U, 1U, 100U, 100U);
    enemy_test_set(1U, 1U,
                   (uint8_t)(100U + BAT_SEPARATION_X_PIXELS), 100U);
    update_until_enemy_step(200U, 200U);
    CHECK(enemy_x(0U) == 101U);
    CHECK(enemy_x(1U) ==
          (uint8_t)(101U + BAT_SEPARATION_X_PIXELS));
    CHECK(enemy_y(0U) == 101U);
    CHECK(enemy_y(1U) == 101U);

    enemy_init();
    enemy_test_set(0U, 1U, 100U, 100U);
    enemy_test_set(1U, 1U, 100U, 100U);
    update_until_enemy_step(200U, 200U);
    CHECK(enemy_x(0U) == 99U);
    CHECK(enemy_x(1U) == 101U);
    CHECK(enemy_y(0U) == 101U);
    CHECK(enemy_y(1U) == 101U);

    enemy_init();
    enemy_test_set(0U, 1U, 100U, 100U);
    enemy_test_set(1U, 0U, 104U, 100U);
    update_until_enemy_step(200U, 200U);
    CHECK(enemy_x(0U) == 101U);
    CHECK(enemy_y(0U) == 101U);
}

static void test_enemy_sword_collision_staggering(void)
{
    WeaponSwordHitbox hitbox;

    enemy_init();
    xp_gem_init();
    enemy_test_set(1U, 1U, 100U, 100U);
    hitbox.x = 100;
    hitbox.y = 100;
    hitbox.width = BAT_WIDTH_PIXELS;
    hitbox.height = BAT_HEIGHT_PIXELS;

    enemy_apply_sword_hitbox(&hitbox);
    CHECK(enemy_is_active(1U) != 0U);
    CHECK(xp_gem_active_count() == 0U);
    enemy_apply_sword_hitbox(&hitbox);
    CHECK(enemy_is_active(1U) == 0U);
    CHECK(xp_gem_active_count() == 1U);
}

static void test_enemy_facing_and_horizontal_flip(void)
{
    OamRenderer renderer;
    uint8_t x;

    enemy_init();
    enemy_test_set(0U, 1U, 100U, 100U);
    CHECK(enemy_is_facing_right(0U) == 0U);

    update_until_enemy_step(200U, 100U);
    CHECK(enemy_x(0U) == 101U);
    CHECK(enemy_is_facing_right(0U) != 0U);
    oam_renderer_init(&renderer);
    enemy_render(&renderer);
    CHECK(oam_shadow[1] == UINT8_C(0x0A));
    CHECK(oam_shadow[2] == UINT8_C(0x01));
    CHECK(oam_shadow[5] == UINT8_C(0x0B));
    CHECK(oam_shadow[6] == UINT8_C(0x01));

    x = enemy_x(0U);
    update_until_enemy_step(x, 200U);
    CHECK(enemy_x(0U) == x);
    CHECK(enemy_is_facing_right(0U) != 0U);

    update_until_enemy_step(0U, enemy_y(0U));
    CHECK(enemy_x(0U) == (uint8_t)(x - 1U));
    CHECK(enemy_is_facing_right(0U) == 0U);
    oam_renderer_begin(&renderer);
    enemy_render(&renderer);
    CHECK(oam_shadow[1] == UINT8_C(0x0B));
    CHECK(oam_shadow[2] ==
          (uint8_t)(UINT8_C(0x01) | NES_SPRITE_FLIP_HORIZONTAL));
    CHECK(oam_shadow[5] == UINT8_C(0x0A));
    CHECK(oam_shadow[6] ==
          (uint8_t)(UINT8_C(0x01) | NES_SPRITE_FLIP_HORIZONTAL));
}

static void test_enemy_separation_bounds(void)
{
    enemy_init();
    enemy_test_set(0U, 1U, BAT_MIN_X, BAT_MIN_Y);
    enemy_test_set(1U, 1U, BAT_MIN_X, BAT_MIN_Y);
    update_until_enemy_step(BAT_MIN_X, BAT_MIN_Y);
    CHECK(enemy_x(0U) == BAT_MIN_X);
    CHECK(enemy_x(1U) == (uint8_t)(BAT_MIN_X + 1U));
    CHECK(enemy_y(0U) == BAT_MIN_Y);
    CHECK(enemy_y(1U) == BAT_MIN_Y);

    enemy_init();
    enemy_test_set(0U, 1U, BAT_MAX_X, BAT_MAX_Y);
    enemy_test_set(1U, 1U, BAT_MAX_X, BAT_MAX_Y);
    update_until_enemy_step(BAT_MAX_X, BAT_MAX_Y);
    CHECK(enemy_x(0U) == (uint8_t)(BAT_MAX_X - 1U));
    CHECK(enemy_x(1U) == BAT_MAX_X);
    CHECK(enemy_y(0U) == BAT_MAX_Y);
    CHECK(enemy_y(1U) == BAT_MAX_Y);

    enemy_init();
    enemy_test_set(0U, 1U, 80U, BAT_MIN_Y);
    enemy_test_set(1U, 1U, 80U, (uint8_t)(BAT_MIN_Y + 1U));
    update_until_enemy_step(80U, BAT_MIN_Y);
    CHECK(enemy_y(0U) == BAT_MIN_Y);
    CHECK(enemy_y(1U) == (uint8_t)(BAT_MIN_Y + 2U));

    enemy_init();
    enemy_test_set(0U, 1U, 80U, (uint8_t)(BAT_MAX_Y - 1U));
    enemy_test_set(1U, 1U, 80U, BAT_MAX_Y);
    update_until_enemy_step(80U, BAT_MAX_Y);
    CHECK(enemy_y(0U) == (uint8_t)(BAT_MAX_Y - 2U));
    CHECK(enemy_y(1U) == BAT_MAX_Y);
}

static void test_sword_screen_edges_and_oam_saturation(void)
{
    OamRenderer renderer;

    weapon_sword_init();
    weapon_sword_update();

    oam_renderer_init(&renderer);
    CHECK(weapon_sword_render(&renderer, 0U, PLAYER_INITIAL_Y, 1U) == 0U);
    CHECK(renderer.next_sprite == 0U);
    CHECK(weapon_sword_render(&renderer, PLAYER_MAX_X, PLAYER_INITIAL_Y, 0U) ==
          0U);
    CHECK(renderer.next_sprite == 0U);

    renderer.next_sprite = (uint8_t)(NES_OAM_SPRITE_CAPACITY - 1U);
    CHECK(weapon_sword_render(&renderer, PLAYER_INITIAL_X, PLAYER_INITIAL_Y,
                              0U) == 1U);
    CHECK(renderer.next_sprite == NES_OAM_SPRITE_CAPACITY);
}

static void test_player_xp_and_level_up(void)
{
    uint16_t upgraded_hp = PLAYER_INITIAL_HP + LEVEL_UP_HP_GAIN;

    player_init();
    CHECK(player_level() == 1U);
    CHECK(player_xp() == 0U);
    CHECK(player_next_level_xp() == 5U);
    CHECK(player_level_up_pending() == 0U);
    CHECK(player_max_hp() == PLAYER_INITIAL_HP);
    CHECK(player_weapon(0U) == 0U); /* Slot 0 = Sword */
    CHECK(player_weapon(1U) == 0xFFU); /* Slot 1 = Empty */
    CHECK(player_weapon(4U) == 0xFFU); /* Out of bounds */
    CHECK(player_bonus(0U) == 0xFFU);
    CHECK(player_bonus(4U) == 0xFFU);

    /* Add XP without reaching threshold */
    player_add_xp(3U);
    CHECK(player_xp() == 3U);
    CHECK(player_level_up_pending() == 0U);

    /* Add XP to reach threshold */
    player_add_xp(2U);
    CHECK(player_xp() == 5U);
    CHECK(player_level_up_pending() == 1U);

    /* Apply the Max HP choice at full health. */
    player_apply_level_up(1U);
    CHECK(player_level() == 2U);
    CHECK(player_xp() == 0U);
    CHECK(player_next_level_xp() == 12U);
    CHECK(player_level_up_pending() == 0U);
    if (upgraded_hp > UINT8_MAX) {
        upgraded_hp = UINT8_MAX;
    }
    CHECK(player_max_hp() == upgraded_hp);
    CHECK(player_hp() == upgraded_hp);

    /* Test carry-over XP */
    player_add_xp(15U);
    CHECK(player_xp() == 15U);
    CHECK(player_level_up_pending() == 1U);
    player_apply_level_up(0U);
    CHECK(player_level() == 3U);
    CHECK(player_xp() == 3U); /* 15 - 12 */
    CHECK(player_next_level_xp() == 22U);
    CHECK(player_level_up_pending() == 0U);

    /* Test progression through table bounds up to level 11 (+60 increment) */
    player_add_xp(19U); /* 3 + 19 = 22 */
    player_apply_level_up(0U); /* lvl 4 */
    CHECK(player_level() == 4U);
    CHECK(player_next_level_xp() == 35U);

    player_add_xp(35U);
    player_apply_level_up(0U); /* lvl 5 */
    CHECK(player_level() == 5U);
    CHECK(player_next_level_xp() == 52U);

    player_add_xp(52U);
    player_apply_level_up(0U); /* lvl 6 */
    CHECK(player_level() == 6U);
    CHECK(player_next_level_xp() == 75U);

    player_add_xp(75U);
    player_apply_level_up(0U); /* lvl 7 */
    CHECK(player_level() == 7U);
    CHECK(player_next_level_xp() == 105U);

    player_add_xp(105U);
    player_apply_level_up(0U); /* lvl 8 */
    CHECK(player_level() == 8U);
    CHECK(player_next_level_xp() == 145U);

    player_add_xp(145U);
    player_apply_level_up(0U); /* lvl 9 */
    CHECK(player_level() == 9U);
    CHECK(player_next_level_xp() == 200U);

    player_add_xp(200U);
    player_apply_level_up(0U); /* lvl 10: beyond table, 200 + 60 = 260 */
    CHECK(player_level() == 10U);
    CHECK(player_next_level_xp() == 260U);

    player_add_xp(260U);
    player_apply_level_up(0U); /* lvl 11: 260 + 60 = 320 */
    CHECK(player_level() == 11U);
    CHECK(player_next_level_xp() == 320U);

    /* Test XP saturation */
    player_add_xp(65535U);
    CHECK(player_xp() == UINT16_MAX);
    CHECK(player_level_up_pending() == 1U);
}

static void test_level_up_hp_gain_at_partial_health_and_cap(void)
{
    uint16_t hp_after_gain = PLAYER_INITIAL_HP - 1U + LEVEL_UP_HP_GAIN;
    uint16_t max_after_gain = PLAYER_INITIAL_HP + LEVEL_UP_HP_GAIN;
    uint8_t choice;

    player_init();
    CHECK(player_take_contact_damage() == 1U);
    player_add_xp(player_next_level_xp());
    player_apply_level_up(1U);
    CHECK(player_hp() == (hp_after_gain > UINT8_MAX ? UINT8_MAX : hp_after_gain));
    CHECK(player_max_hp() == (max_after_gain > UINT8_MAX ? UINT8_MAX : max_after_gain));

    for (choice = 0U; choice < UINT8_MAX; ++choice) {
        player_add_xp(player_next_level_xp());
        player_apply_level_up(1U);
    }
    CHECK(player_hp() == UINT8_MAX);
    CHECK(player_max_hp() == UINT8_MAX);
}

static void test_xp_gem_collection_and_player_xp_integration(void)
{
    uint8_t index;
    uint16_t collected;

    player_init();
    xp_gem_init();
    CHECK(player_xp() == 0U);

    xp_gem_spawn(100U, 100U);
    CHECK(xp_gem_active_count() == 1U);

    /* Player not touching gem: returns 0, player XP unchanged */
    collected = xp_gem_update(0U, 0U);
    CHECK(collected == 0U);
    if (collected != 0U) {
        player_add_xp(collected);
    }
    CHECK(player_xp() == 0U);
    CHECK(xp_gem_active_count() == 1U);

    /* Player touches single gem: returns 1 drop unit, grants 1 XP */
    collected = xp_gem_update(100U, 100U);
    CHECK(collected == 1U);
    if (collected != 0U) {
        player_add_xp(collected);
    }
    CHECK(player_xp() == 1U);
    CHECK(xp_gem_active_count() == 0U);

    /* Testing collection of heavily condensed gem */
    xp_gem_init();
    for (index = 0U; index < MAX_ACTIVE_XP_GEMS; ++index) {
        xp_gem_spawn((uint8_t)(10U + index * 10U), 50U);
    }
    /* Condense 4 more drops into gem 0 */
    xp_gem_spawn(10U, 50U);
    xp_gem_spawn(10U, 50U);
    xp_gem_spawn(10U, 50U);
    xp_gem_spawn(10U, 50U);
    CHECK(xp_gem_drop_units(0U) == 5U);

    /* Collecting condensed gem returns 5 drop units */
    collected = xp_gem_update(10U, 50U);
    CHECK(collected == 5U);
    if (collected != 0U) {
        player_add_xp(collected);
    }
    /* Total XP should now be 1 + 5 = 6 */
    CHECK(player_xp() == 6U);
    CHECK(player_level_up_pending() == 1U); /* Level 1 -> 2 requires 5 XP */
}

static void test_level_up_menu(void)
{
    level_up_init();
    CHECK(level_up_cursor() == 0U);
    CHECK(level_up_is_confirmed() == 0U);

    /* Move down: 0 -> 1 -> 2 -> 0 */
    level_up_update(BUTTON_DOWN);
    CHECK(level_up_cursor() == 1U);
    CHECK(level_up_is_confirmed() == 0U);

    level_up_update(BUTTON_DOWN);
    CHECK(level_up_cursor() == 2U);
    CHECK(level_up_is_confirmed() == 0U);

    level_up_update(BUTTON_DOWN);
    CHECK(level_up_cursor() == 0U);
    CHECK(level_up_is_confirmed() == 0U);

    /* Move up: 0 -> 2 -> 1 -> 0 */
    level_up_update(BUTTON_UP);
    CHECK(level_up_cursor() == 2U);
    CHECK(level_up_is_confirmed() == 0U);

    level_up_update(BUTTON_UP);
    CHECK(level_up_cursor() == 1U);
    CHECK(level_up_is_confirmed() == 0U);

    level_up_update(BUTTON_UP);
    CHECK(level_up_cursor() == 0U);
    CHECK(level_up_is_confirmed() == 0U);

    /* Test no button does not move cursor or confirm */
    level_up_update(0U);
    CHECK(level_up_cursor() == 0U);
    CHECK(level_up_is_confirmed() == 0U);

    /* Confirm with BUTTON_A */
    level_up_update(BUTTON_A);
    CHECK(level_up_cursor() == 0U);
    CHECK(level_up_is_confirmed() == 1U);

    /* Re-init and test confirm with BUTTON_START */
    level_up_init();
    CHECK(level_up_cursor() == 0U);
    CHECK(level_up_is_confirmed() == 0U);
    level_up_update(BUTTON_START);
    CHECK(level_up_is_confirmed() == 1U);
}

static void test_hud_buffering(void)
{
    uint8_t i;

    player_init();
    hud_init();
    CHECK(hud_dirty_flags() == 0U);
    CHECK(hud_vram_length() == 0U);
    CHECK(vram_buffer_len == 0U);

    /* No change -> hud_update() does nothing */
    hud_update();
    CHECK(hud_dirty_flags() == 0U);
    CHECK(vram_buffer_len == 0U);

    /* Damage player -> HP dirty */
    CHECK(player_take_contact_damage() == 1U);
    CHECK(player_hp() == 4U);
    hud_notify_hp_changed();
    hud_update();
    CHECK(vram_buffer_len == 6U);
    CHECK(vram_buffer_addr_hi == 0x20U);
    CHECK(vram_buffer_addr_lo == 0x05U);
    /* Initial max hp is 5, hp is 4: (4 * 6) / 5 = 4 full tiles, 2 empty */
    for (i = 0U; i < 4U; ++i) {
        CHECK(vram_buffer_data[i] == HUD_TILE_BAR_FULL);
    }
    for (i = 4U; i < 6U; ++i) {
        CHECK(vram_buffer_data[i] == HUD_TILE_BAR_EMPTY);
    }

    /* Simulate NMI transfer completion */
    vram_buffer_len = 0U;

    /* Grant XP -> XP dirty */
    player_add_xp(3U); /* XP = 3, next_level_xp = 5 */
    hud_notify_xp_changed();
    hud_update();
    CHECK(vram_buffer_len == 10U);
    CHECK(vram_buffer_addr_hi == 0x20U);
    CHECK(vram_buffer_addr_lo == 0x12U);
    /* (3 * 10) / 5 = 6 full tiles, 4 empty */
    for (i = 0U; i < 6U; ++i) {
        CHECK(vram_buffer_data[i] == HUD_TILE_BAR_FULL);
    }
    for (i = 6U; i < 10U; ++i) {
        CHECK(vram_buffer_data[i] == HUD_TILE_BAR_EMPTY);
    }

    /* Simulate NMI transfer completion */
    vram_buffer_len = 0U;

    /* Advance to level 2 */
    player_add_xp(2U);
    player_apply_level_up(1U); /* Level = 2, xp = 0, next_level_xp = 12 */
    hud_notify_hp_changed();
    hud_notify_xp_changed();
    hud_notify_level_changed();
    hud_update();
    /* HP dirty is queued first */
    CHECK(vram_buffer_len == 6U);
    CHECK(vram_buffer_addr_hi == 0x20U);
    CHECK(vram_buffer_addr_lo == 0x05U);

    /* Simulate NMI transfer completion */
    vram_buffer_len = 0U;
    hud_update();
    /* XP dirty is queued second */
    CHECK(vram_buffer_len == 10U);
    CHECK(vram_buffer_addr_hi == 0x20U);
    CHECK(vram_buffer_addr_lo == 0x12U);

    /* Simulate NMI transfer completion */
    vram_buffer_len = 0U;
    hud_update();
    /* Level dirty is queued third */
    CHECK(vram_buffer_len == 2U);
    CHECK(vram_buffer_addr_hi == 0x20U);
    CHECK(vram_buffer_addr_lo == 0x1EU);
    CHECK(vram_buffer_data[0] == (uint8_t)'0');
    CHECK(vram_buffer_data[1] == (uint8_t)'2');

    /* Simulate NMI transfer completion */
    vram_buffer_len = 0U;
    hud_update();
    /* All dirty flags resolved */
    CHECK(hud_dirty_flags() == 0U);
    CHECK(vram_buffer_len == 0U);
}

static void test_gameplay_level_up_flow(void)
{
    player_init();
    game_flow_init();
    hud_init();

    /* Transition game flow to playing */
    game_flow_update(BUTTON_START);
    game_flow_update(BUTTON_START);
    CHECK(game_flow_state() == GAME_STATE_PLAYING);
    CHECK(player_level() == 1U);
    CHECK(player_level_up_pending() == 0U);

    /* Test simulated level up flow: player_add_xp(5U) sets player_level_up_pending() == 1U */
    player_add_xp(5U);
    CHECK(player_level_up_pending() == 1U);

    /* Test game_flow_enter_level_up() transitions state to GAME_STATE_LEVEL_UP */
    game_flow_enter_level_up();
    CHECK(game_flow_state() == GAME_STATE_LEVEL_UP);

    /* Test level_up_init(), level_up_update(BUTTON_A) */
    level_up_init();
    CHECK(level_up_cursor() == 0U);
    CHECK(level_up_is_confirmed() == 0U);
    level_up_update(BUTTON_A);
    CHECK(level_up_is_confirmed() == 1U);

    /* Test player_apply_level_up(level_up_cursor()) updates level to 2, clears pending */
    player_apply_level_up(level_up_cursor());
    CHECK(player_level() == 2U);
    CHECK(player_level_up_pending() == 0U);

    /* Test game_flow_exit_level_up() transitions state back to GAME_STATE_PLAYING */
    game_flow_exit_level_up();
    CHECK(game_flow_state() == GAME_STATE_PLAYING);
}

int main(void)
{
    test_rng();
    test_input_edges();
    test_game_flow();
    test_player_direction_and_animation_selection();
    test_player_diagonal_and_bounds();
    test_player_contact_damage_and_cooldown();
    test_player_xp_and_level_up();
    test_level_up_hp_gain_at_partial_health_and_cap();
    test_animation_duration_and_loop();
    test_metasprite_rendering_and_idle_flip();
    test_automatic_sword_attack_and_rendering();
    test_sword_screen_edges_and_oam_saturation();
    test_enemy_spawn_movement_collision_and_saturation();
    test_enemy_player_contact_bounds();
    test_xp_gem_collection_condensation_and_rendering();
    test_xp_gem_collection_and_player_xp_integration();
    test_enemy_separation();
    test_enemy_sword_collision_staggering();
    test_enemy_separation_bounds();
    test_enemy_facing_and_horizontal_flip();
    test_level_up_menu();
    test_hud_buffering();
    test_gameplay_level_up_flow();
    return failures;
}

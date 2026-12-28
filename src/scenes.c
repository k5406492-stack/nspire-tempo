/* The real workload: Terrane's own world and renderer (TERRANE_SRC in the Makefile, compiled here,
 * nothing of it changed). Fixed views of a fixed world, so each picture has one right checksum. */
#include <string.h>
#include "draw.h"
#include "game.h"
#include "stress.h"

uint32_t scenes_sum[SCENES], scenes_world;
static uint16_t fb[SCREEN_W * SCREEN_H];
static Game game;
static Camera view[SCENES];

int scenes_init(void)
{
    static const struct { int16_t yaw, pitch, up; } V[SCENES] = {
        {45, -12, 0}, {135, -12, 0}, {225, -12, 0}, {315, -12, 0}, {0, 0, 0}, {180, 5, 0}, {45, -25, 18}, {225, -25, 18}, {90, -8, 6}};
    if (game_init(&game, 20261218u, MODE_CREATIVE))
        return 1;
    game.clock_off = 1;                          /* full day; nothing moves */
    render_init();
    far_update(&game.far, &game.world, FLOOR(game.player.x), FLOOR(game.player.z), FAR_ALL);
    render_set_far(&game.far);
    light_update(&game.light, &game.world, FLOOR(game.player.x), FLOOR(game.player.z), DEG(45), 16);
    render_set_light(&game.light, 12);
    const Player start = game.player;
    for (int i = 0; i < SCENES; i++) {
        game.player = start;
        game.player.yaw = DEG(V[i].yaw) & ANGLE_MASK;
        game.player.pitch = DEG(V[i].pitch);
        game.player.y += FIX(V[i].up);
        view[i] = game_camera(&game);
    }
    return 0;
}

void scenes_done(void)
{
    render_set_far(0), render_set_light(0, 0);
    game_free(&game);
}

static uint32_t draw(int i)
{
    render_world(fb, &game.world, &view[i], i == SCENES - 1 ? 1 : 2, -1);     /* the last a ray per pixel */
    uint32_t h = 2166136261u;
    const uint32_t *p = (const uint32_t *)(const void *)fb;
    for (int k = 0; k < SCREEN_W * SCREEN_H / 2; k++)
        h = (h ^ p[k]) * 16777619u, h ^= h >> 15;
    return h;
}

int scenes_learn(void)
{
    int bad = 0;
    for (int turn = 0; turn < 2; turn++)         /* (the first turn also fills what the renderer keeps) */
        for (int i = 0; i < SCENES; i++)
            scenes_sum[i] = draw(i);
    scenes_world = world_checksum(&game.world);
    for (int i = 0; i < SCENES; i++)
        bad += draw(i) != scenes_sum[i];
    return bad;
}

int scenes_round(void (*show)(uint16_t *picture), Wrong *w)
{
    for (int i = 0; i < SCENES; i++) {
        const uint32_t got = draw(i);
        if (got != scenes_sum[i])
            return *w = (Wrong){W_PICTURE, (unsigned)i, 0, got, scenes_sum[i]}, 0;
        if (show)
            show(fb);
    }
    const uint32_t got = world_checksum(&game.world);
    return got == scenes_world || (*w = (Wrong){W_WORLD, 0, 0, got, scenes_world}, 0);
}

#include "K_random_mode.h"
#include "K_random.h"
#include "K_cmd.h"
#include "K_input.h"
#include "K_interface.h"
#include "K_net.h"
#include "K_replay.h"
#include "K_video.h"

// Keep the same document across deaths. Never register this key in the
// filesystem catalog, where it could be selected by a peer or a replay.
static yyjson_doc* random_level = NULL;

yyjson_doc* random_document(TinyHash key) {
    return random_level && key == S_HashStr("@random") && !is_connected() && get_replay_state() != RPS_PLAYING
               ? random_level : NULL;
}

Bool playing_random_level() {
    return random_document(gamecontext()->level) != NULL;
}

void free_random_level() {
    yyjson_doc_free(random_level);
    random_level = NULL;
}

Bool play_random_level(const char* seed, int width, const char* library_path, const char* dump_path) {
    if (is_connected() || get_replay_state() != RPS_NONE)
        return FALSE;

    yyjson_doc* library = NULL;
    if (library_path) {
        size_t size = 0;
        char* buffer = SDL_LoadFile(library_path, &size);
        if (buffer)
            library = read_json(buffer, size, NULL);
        SDL_free(buffer);
    } else {
        library = load_data_json("random/library.json");
    }
    yyjson_doc* level = generate_random_level(library, seed, width);
    yyjson_doc_free(library);
    if (!level) {
        WTF("Failed to generate level from %s", library_path ? library_path : "random/library.json");
        return FALSE;
    }
    if (dump_path) {
        size_t size = 0;
        char* buffer = yyjson_write_opts(level, 0, &level->alc, &size, NULL);
        if (!buffer || !SDL_SaveFile(dump_path, buffer, size))
            WARN("Failed to write generated level to %s", dump_path);
        SDL_free(buffer);
    }

    free_random_level();
    random_level = level;
    WorldContext world = init_world_context(NULL);
    start_world(&world);
    GameContext ctx = init_game_context(&world, S_HashStr("@random"));
    ctx.seed = yyjson_get_uint(yyjson_obj_get(yyjson_doc_get_root(level), "seed32"));
    jump_to_game(&ctx, TRUE);
    return TRUE;
}

static int selected_width;
static char random_seed[65];
void cycle_random_seed(Sint8 cycle) {
    (void)cycle;
    SDL_snprintf(random_seed, sizeof(random_seed), "%u", SDL_rand_bits());
}

static void submit_random_seed(Bool confirmed) {
    if (confirmed && !play_random_level(random_seed, selected_width, NULL, NULL))
        boot_to_menu(LFMT("message.random_failed"));
}

void input_random_seed() {
    start_typing(random_seed, sizeof(random_seed), submit_random_seed);
}

static char width_text[10];
static Bool width_error;

void cycle_random_width(Sint8 cycle) {
    static const int widths[] = {0, 1920, 3200, 6400, 9600, 12800};
    size_t n = SDL_arraysize(widths), i = 0;
    while (i < n && widths[i] < selected_width)
        ++i;
    if (cycle < 0)
        i = (i + n - 1) % n;
    else if (i < n && widths[i] == selected_width)
        ++i;
    selected_width = widths[i % n];
    width_error = FALSE;
}

static void submit_width(Bool confirmed) {
    if (!confirmed)
        return;
    char* end = NULL;
    long value = SDL_strtol(width_text, &end, 10);
    width_error = *end || (*width_text && (value < 1600 || value > 12800));
    if (!width_error)
        selected_width = (int)value;
}

void input_random_width() {
    width_text[0] = '\0';
    width_error = FALSE;
    start_typing(width_text, sizeof(width_text), submit_width);
}

void draw_random_options(float center, size_t selected) {
    const Bool editing = typing_what() == width_text;
    const char* width = editing ? fmt("%s%s", width_text, caret(TRUE))
                                : selected_width ? fmt("%d px", selected_width) : LFMT("option.random_auto");
    batch_pos(B_F3_XY(center, SCREEN_HEIGHT - 108.f));
    batch_color(selected == 1 ? B_U4_YELLOW : B_U4_WHITE);
    batch_align(B_ALIGN_CENTER);
    batch_string("footer", 16.f, fmt("%s%s", selected == 1 ? "> " : "", LFMT("option.random_seed")));
    batch_pos(B_F3_XY(center, SCREEN_HEIGHT - 88.f));
    batch_align(B_ALIGN_CENTER);
    const char* visible = *random_seed ? random_seed : "default";
    while (*visible && string_width("footer", 16.f, visible) > HALF_SCREEN_WIDTH - 36.f)
        SDL_StepUTF8(&visible, NULL);
    batch_string("footer", 16.f, fmt("%s%s", visible, typing_what() == random_seed ? caret(TRUE) : ""));
    batch_pos(B_F3_XY(center, SCREEN_HEIGHT - 62.f));
    batch_color(selected == 2 ? B_U4_YELLOW : B_U4_WHITE);
    batch_align(B_ALIGN_CENTER);
    batch_string("footer", 16.f, fmt("%s%s: %s", selected == 2 ? "> " : "", LFMT("option.random_width"), width));
    if (editing || width_error) {
        batch_pos(B_F3_XY(center, SCREEN_HEIGHT - 42.f));
        batch_align(B_ALIGN_CENTER);
        batch_color(width_error ? B_U4_RED : B_U4_WHITE);
        batch_string("footer", 16.f, "1600 - 12800 px");
    }
}

// Backgrounds are drawn in screen space before the world transform.
// Composite a complete second map so its translucent layers fade together.
typedef struct {
    int x;
    TileMap* map;
} Region;

static Region* regions;
static size_t region_count;
static Surface* blend;

void clear_random_backgrounds() {
    for (size_t i = 0; i < region_count; ++i)
        destroy_tilemap(regions[i].map);
    region_count = 0;
    SDL_free(regions);
    regions = NULL;
    destroy_surface(blend);
    blend = NULL;
}

void prepare_random_backgrounds() {
    yyjson_val* list = yyjson_obj_get(yyjson_doc_get_root(random_level), "regions");
    regions = SDL_calloc(yyjson_arr_size(list), sizeof(*regions));
    EXPECT(regions, "Could not allocate random background regions");
    size_t i;
    yyjson_val* region;
    yyjson_arr_foreach(list, i, region_count, region) {
        regions[i].x = (int)yyjson_get_uint(yyjson_obj_get(region, "x"));
        regions[i].map = create_tilemap();
        read_tilemap(regions[i].map, yyjson_obj_get(region, "layers"));
    }
    blend = create_surface(SCREEN_WIDTH, SCREEN_HEIGHT, TRUE, FALSE);
}

void draw_random_background(int player_x) {
    if (!region_count)
        return;
    size_t i = 0;
    while (i + 1 < region_count && player_x >= regions[i + 1].x + 96)
        ++i;
    batch_reset();
    draw_tilemap(regions[i].map);
    if (i + 1 == region_count || player_x <= regions[i + 1].x - 96)
        return;

    float t = (float)(player_x - regions[i + 1].x + 96) / 192.f;
    push_surface(blend);
    clear_color(B_F4(0.f, 0.f, 0.f, 1.f));
    draw_tilemap(regions[i + 1].map);
    pop_surface();
    batch_color(B_U4_ALPHA((Uint8)(255.f * t * t * (3.f - 2.f * t))));
    batch_surface(blend);
    submit_batch();
    batch_reset();
}

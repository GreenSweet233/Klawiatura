#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "K_log.h"

#define S_TRUCTURES_IMPLEMENTATION
#define S_TRUCTURES_NOSTD

#define StAlloc SDL_malloc
#define StFree SDL_free
#define StMemset SDL_memset
#define StMemcpy SDL_memcpy
#define StLog WARN
#define StDie() handle_fatal(__FILE__, __LINE__, __func__, "Out of memory!!!")

#include <S_tructures.h>

#define FIX_IMPLEMENTATION
#include <S_fixed.h>

#include "K_audio.h"
#include "K_chat.h"
#include "K_cmake.h"
#include "K_cmd.h"
#include "K_config.h"
#include "K_discord.h"
#include "K_input.h"
#include "K_random_mode.h"
#include "K_interface.h"
#include "K_levels.h"
#include "K_net.h"
#include "K_os.h"
#include "K_video.h"

static const char* data_path = NULL;

static void cmd_data() {
    data_path = next_arg();
}

static const char *random_seed = NULL, *random_library = NULL, *random_dump = NULL;

static const char* random_width = NULL;
static void cmd_width() { random_width = next_arg(); }
static void cmd_seed() { random_seed = next_arg(); }
static void cmd_library() { random_library = next_arg(); }
static void cmd_dump() { random_dump = next_arg(); }

MAKE_FLAG(random_mode);
MAKE_FLAG(force_shader);

CmdArg CMDLINE[] = {
    {"-r", "-random", CMD_OPT(random_mode)},
    {"-width", "-random_width", cmd_width},
    {"-seed", "-random_seed", cmd_seed},
    {"-chunks", "-chunk_library", cmd_library},
    {"-dump_random", NULL, cmd_dump},
    {"-d", "-data",         cmd_data             },
    {"-s", "-force_shader", CMD_OPT(force_shader)},
    {NULL, NULL,            NULL                 },
};

ClientInfo CLIENT = {
    .name = DEFAULT_NAME,
    .language = DEFAULT_LANGUAGE,
    .record_names = TRUE,
    .show_user_messages = TRUE,
    .server = "",
    .lobby_limit = MAX_PEERS,
    .input_delay = 1,
    .texture_filter = TRUE,
    .show_hud = TRUE,
};

static void show_disclaimer() {
    printf("\n");
    printf("[" GAME_NAME " " GAME_VERSION "]\n");
    printf("DISCLAIMER:\n");
    printf("This is a free, open-source project not created for any sort of profit.\n");
    printf("We do not condone any commercial use of this project.\n");
    printf("Mario and related characters (c) Nintendo.\n");
    printf("\n");
}

SDL_AppResult SDL_AppInit(void** appstate, int argc, char* argv[]) {
    (void)appstate;

    fix_stdio();
    show_disclaimer();
    handle_cmdline(argc, argv);

    log_init();
    EXPECT(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS),
        "Failed to initialize SDL: %s", SDL_GetError());
    file_init(data_path);
    video_init(force_shader);
    audio_init();
    locale_init();
    input_init();
    config_init();
    discord_init();
    interface_init();
    game_init();
    worlds_init();
    levels_init();
    chat_init();
    net_init();

    char rolled[16];
    if (random_mode && !random_seed) {
        SDL_snprintf(rolled, sizeof(rolled), "%u", SDL_rand_bits());
        random_seed = rolled;
        INFO("Random level seed: %s", random_seed);
    }
    char* end = NULL;
    long width = random_width ? SDL_strtol(random_width, &end, 10) : 0;
    if (random_width && (*end || width < 1600 || width > 12800)) {
        WTF("Expected -width between 1600 and 12800 pixels");
        return SDL_APP_FAILURE;
    }
    if ((random_mode || random_seed || random_dump || random_width)
        && !play_random_level(random_seed, (int)width, random_library, random_dump))
        return SDL_APP_FAILURE;

    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    (void)appstate;

    switch (event->type) {
    case SDL_EVENT_QUIT:
        return SDL_APP_SUCCESS;
    case SDL_EVENT_WINDOW_RESIZED:
        set_resolution(event->window.data1, event->window.data2, FALSE);
        break;
    case SDL_EVENT_KEY_DOWN:
        input_keydown(event->key);
        break;
    case SDL_EVENT_KEY_UP:
        input_keyup(event->key);
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
        input_gamepadon(event->gdevice);
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        input_gamepadoff(event->gdevice);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        input_buttondown(event->gbutton);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        input_buttonup(event->gbutton);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        input_axis(event->gaxis);
        break;
    case SDL_EVENT_TEXT_INPUT:
        input_text_input(event->text);
        break;
    default:
        break;
    }

    interface_event(event);
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    (void)appstate;

    net_update();
    interface_update();
    audio_update();
    discord_update();

    limit_framerate();

    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult result) {
    (void)appstate;
    (void)result;

    net_teardown();
    chat_teardown();
    interface_teardown();
    free_random_level();
    levels_teardown();
    worlds_teardown();
    discord_teardown();
    config_teardown();
    input_teardown();
    locale_teardown();
    audio_teardown();
    video_teardown();
    file_teardown();
    log_teardown();
}

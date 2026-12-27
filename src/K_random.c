#include "K_random.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t s[4];
} RandomState;

static uint32_t init_rng(RandomState* rng, const char* seed) {
    uint32_t hash = 0x811c9dc5u;
    if (!seed || !*seed)
        seed = "default";
    for (const unsigned char* p = (const unsigned char*)seed; *p; ++p)
        hash = (hash ^ *p) * 0x01000193u;

    uint32_t state = hash;
    for (int i = 0; i < 4; ++i) {
        uint32_t z = (state += 0x9e3779b9u);
        z = (z ^ (z >> 16)) * 0x85ebca6bu;
        z = (z ^ (z >> 13)) * 0xc2b2ae35u;
        rng->s[i] = z ^ (z >> 16);
    }
    return hash;
}

static uint32_t rotl(uint32_t x, int k) {
    return (x << k) | (x >> (32 - k));
}

static uint32_t next(RandomState* rng) {
    uint32_t* s = rng->s;
    const uint32_t result = rotl(s[1] * 5u, 7) * 9u;
    const uint32_t t = s[1] << 9;
    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];
    s[2] ^= t;
    s[3] = rotl(s[3], 11);
    return result;
}

static uint32_t below(RandomState* rng, uint32_t n) {
    uint64_t p;
    do {
        p = (uint64_t)next(rng) * n;
    } while ((uint32_t)p < (uint32_t)(-n) % n);
    return (uint32_t)(p >> 32);
}

static uint64_t number(yyjson_val* obj, const char* key) {
    return yyjson_get_uint(yyjson_obj_get(obj, key));
}

// v2 catalog entries are self-contained. Reject scripted actors, extra
// spawns and goal triggers in selectable terrain before entering the engine.
static bool valid_actors(yyjson_val* chunk, bool start, bool end) {
    yyjson_val* actors = yyjson_obj_get(chunk, "actors");
    size_t i, n;
    yyjson_val* a;
    int spawns = 0, bars = 0, lines = 0;
    yyjson_arr_foreach(actors, i, n, a) {
        switch (number(a, "id")) {
        case 1: ++spawns; break;
        case 9: ++bars; break;
        case 10: ++lines; break;
        case 17: case 20: case 24: case 27: case 30: case 37:
        case 39: case 41: case 42: case 63: case 74: case 84:
            break;
        default:
            return false;
        }
    }
    return spawns == (int)start && bars == (int)end && lines == (end ? 2 : 0);
}

// Verify the actual geometry, not just the authoring metadata. Two 32 px
// columns on each side must support a 19 x 52 player walking at y=415.
// Reserve 64 px of headroom. A spacer is itself just one column.
static bool walkable_edges(yyjson_val* chunk, int width) {
    const int columns = width / 32;
    bool supported[64] = {false};
    size_t i, n, j, m;
    yyjson_val *g, *cell, *a;
    yyjson_arr_foreach(yyjson_obj_get(chunk, "collisions"), i, n, g) {
        yyjson_val *pos = yyjson_obj_get(g, "pos"), *size = yyjson_obj_get(g, "size");
        yyjson_val* units = yyjson_obj_get(g, "cell_size");
        int64_t gx = yyjson_get_sint(yyjson_arr_get(pos, 0)), gy = yyjson_get_sint(yyjson_arr_get(pos, 1));
        uint64_t cw = yyjson_get_uint(yyjson_arr_get(units, 0)), ch = yyjson_get_uint(yyjson_arr_get(units, 1));
        if (gx < -2048 || gx > 2048 || gy < -2048 || gy > 2048 || !cw || cw > 256 || cw % 32 || !ch || ch > 256)
            return false;
        yyjson_arr_foreach(yyjson_obj_get(g, "cells"), j, m, cell) {
            uint64_t cx = yyjson_get_uint(yyjson_arr_get(cell, 0)), cy = yyjson_get_uint(yyjson_arr_get(cell, 1));
            if (cx >= yyjson_get_uint(yyjson_arr_get(size, 0)) || cy >= yyjson_get_uint(yyjson_arr_get(size, 1))
                || cx >= 256 || cy >= 256 || yyjson_get_uint(yyjson_arr_get(cell, 2)) != 1)
                return false;
            int x = (int)gx + (int)(cx * cw), y = (int)gy + (int)(cy * ch);
            if (x < 0 || x % 32 || x + (int)cw > width)
                return false;
            if (x < 64 || x + (int)cw > width - 64) {
                if (y < 416 && y + (int)ch > 352)
                    return false;
                if (y == 416)
                    for (int k = x; k < x + (int)cw; k += 32)
                        supported[k / 32] = true;
            }
        }
    }
    for (int k = 0; k < columns; ++k)
        if ((k < 2 || k >= columns - 2) && !supported[k])
            return false;
    yyjson_arr_foreach(yyjson_obj_get(chunk, "actors"), i, n, a) {
        yyjson_val* pos = yyjson_obj_get(a, "pos");
        int64_t x = yyjson_get_sint(yyjson_arr_get(pos, 0)), y = yyjson_get_sint(yyjson_arr_get(pos, 1));
        if (x < 0 || x >= width)
            return false;
        switch (number(a, "id")) {
        case 24:
            if ((x < 64 || x + 32 > width - 64) && y > 320 && y < 416)
                return false;
            break;
        case 37: case 39: case 41: case 63: case 74: case 84:
            if (x < 32 || x >= width - 32)
                return false;
            break;
        }
    }
    return true;
}

static bool append(yyjson_mut_doc* doc, yyjson_val* chunk, int32_t* x) {
    static const char* keys[] = {"actors", "backdrops", "collisions"};
    static const size_t limits[] = {800, 8000, 255};
    const uint64_t width = number(chunk, "width");
    if (!width || width % 32 || width > 2048 || *x + width > 30000 || !walkable_edges(chunk, (int)width))
        return false;

    for (int k = 0; k < 3; ++k) {
        yyjson_val* src = yyjson_obj_get(chunk, keys[k]);
        yyjson_mut_val* dest = yyjson_mut_obj_get(yyjson_mut_doc_get_root(doc), keys[k]);
        if (!yyjson_is_arr(src) || yyjson_arr_size(src) + yyjson_mut_arr_size(dest) > limits[k])
            return false;
        size_t i, count;
        yyjson_val* item;
        yyjson_arr_foreach(src, i, count, item) {
            yyjson_val* pos = yyjson_obj_get(item, "pos");
            int64_t local = yyjson_get_sint(yyjson_arr_get(pos, 0));
            if (!yyjson_is_int(yyjson_arr_get(pos, 0)) || !yyjson_is_int(yyjson_arr_get(pos, 1))
                || local < -2048 || local > 2048 || (k == 0 && (local < 0 || (uint64_t)local >= width)))
                return false;
            if (k == 2) {
                for (int j = 0; j < 2; ++j) {
                    uint64_t size = yyjson_get_uint(yyjson_arr_get(yyjson_obj_get(item, "size"), j));
                    uint64_t cell = yyjson_get_uint(yyjson_arr_get(yyjson_obj_get(item, "cell_size"), j));
                    if (!size || size > 256 || !cell || cell > 256 || size * cell > 4096)
                        return false;
                }
            }
            yyjson_mut_val* copy = yyjson_val_mut_copy(doc, item);
            if (!yyjson_mut_arr_replace(yyjson_mut_obj_get(copy, "pos"), 0, yyjson_mut_sint(doc, *x + local))
                || !yyjson_mut_arr_append(dest, copy))
                return false;
        }
    }
    *x += (int32_t)width;
    return true;
}

static int fit_rank(yyjson_val* chunk, int budget) {
    int remaining = budget - (int)number(chunk, "width");
    if (remaining < 0)
        return -1;
    return remaining == 0 ? 2 : remaining >= 384 ? 1 : 0;
}

yyjson_doc* generate_random_level(yyjson_doc* library, const char* seed, int width) {
    static const char base[] =
        "{\"label\":\"@RND\",\"tracks\":[{\"track\":\"smw/overworld\"}],"
        "\"actors\":[],\"collisions\":[],\"segments\":[],\"regions\":[],\"backdrops\":[]}";
    if (width && (width < 1600 || width > 12800))
        return NULL;
    yyjson_val* lib = yyjson_doc_get_root(library);
    yyjson_val* chunks = yyjson_obj_get(lib, "pool");
    size_t n = yyjson_arr_size(chunks);
    if (number(lib, "version") != 2 || !n || n > 4096)
        return NULL;

    if (number(yyjson_obj_get(lib, "start"), "width") != 320
        || number(yyjson_obj_get(lib, "end"), "width") != 640
        || number(yyjson_obj_get(lib, "spacer"), "width") != 32
        || !valid_actors(yyjson_obj_get(lib, "start"), true, false)
        || !valid_actors(yyjson_obj_get(lib, "end"), false, true)
        || !valid_actors(yyjson_obj_get(lib, "spacer"), false, false))
        return NULL;

    // The game builds yyjson in freestanding mode, without a default allocator.
    const yyjson_alc* alc = &library->alc;
    yyjson_doc* base_doc = yyjson_read_opts((char*)base, sizeof(base) - 1, 0, alc, NULL);
    yyjson_mut_doc* doc = yyjson_doc_mut_copy(base_doc, alc);
    yyjson_mut_val* root = yyjson_mut_doc_get_root(doc);
    yyjson_doc* result = NULL;
    yyjson_val** pool = malloc(n * sizeof(*pool));
    RandomState rng;
    uint32_t hash = init_rng(&rng, seed);
    int32_t x = 0;
    if (!pool || !root || !append(doc, yyjson_obj_get(lib, "start"), &x))
        goto done;

    // The compiler emits ID order. Preserve that order when removing a pick.
    size_t idx, count;
    yyjson_val* c;
    uint32_t right = 0;
    yyjson_arr_foreach(chunks, idx, count, c) {
        uint64_t w = number(c, "weight");
        if (!valid_actors(c, false, false) || !w || w > 10000 || !yyjson_is_str(yyjson_obj_get(c, "id"))
            || !yyjson_is_arr(yyjson_obj_get(c, "layers")) || !yyjson_is_str(yyjson_obj_get(c, "source"))
            || number(c, "width") < 192 || number(c, "width") > 2048 || number(c, "width") % 32
            || number(c, "left") > 20 || number(c, "right") > 20)
            goto done;
        pool[idx] = c;
    }

    // Round only the backing tiles up. The camera and playable bounds use
    // the exact requested width, clipping at most 31 px after the goal.
    const int target = ((width + 31) / 32) * 32 - 640;
    for (size_t left = width ? n : 3 + below(&rng, 3); left && n; --left) {
        const int budget = width ? target - x : 30000;
        uint32_t weights[3] = {0};
        for (size_t i = 0; i < n; ++i) {
            int rank = fit_rank(pool[i], budget);
            if (rank >= 0)
                weights[rank] += (uint32_t)number(pool[i], "weight");
        }
        int rank = weights[2] ? 2 : weights[1] ? 1 : 0;
        if (!weights[rank])
            break;
        uint32_t r = below(&rng, weights[rank]);
        size_t i = 0;
        for (; i < n; ++i) {
            if (fit_rank(pool[i], budget) != rank)
                continue;
            uint32_t weight = (uint32_t)number(pool[i], "weight");
            if (r < weight)
                break;
            r -= weight;
        }
        c = pool[i];
        --n;
        memmove(pool + i, pool + i + 1, (n - i) * sizeof(*pool));
        uint32_t cap = (uint32_t)number(c, "left");
        uint32_t room = (budget - (uint32_t)number(c, "width")) / 32;
        if (cap > room)
            cap = room;
        if (cap > right)
            cap = right;
        for (uint32_t j = cap ? below(&rng, cap + 1) : 0; j; --j)
            if (!append(doc, yyjson_obj_get(lib, "spacer"), &x))
                goto done;
        right = (uint32_t)number(c, "right");
        yyjson_mut_val* region = yyjson_mut_obj(doc);
        if (!yyjson_mut_obj_add_int(doc, region, "x", x)
            || !yyjson_mut_obj_add_uint(doc, region, "width", number(c, "width"))
            || !yyjson_mut_obj_add_val(doc, region, "source", yyjson_val_mut_copy(doc, yyjson_obj_get(c, "source")))
            || !yyjson_mut_obj_add_val(doc, region, "layers", yyjson_val_mut_copy(doc, yyjson_obj_get(c, "layers")))
            || !yyjson_mut_arr_append(yyjson_mut_obj_get(root, "regions"), region))
            goto done;
        if (!append(doc, c, &x) || !yyjson_mut_arr_append(yyjson_mut_obj_get(root, "segments"),
                yyjson_val_mut_copy(doc, yyjson_obj_get(c, "id"))))
            goto done;
    }
    if (x == 320 || width - 640 - x > 2048)
        goto done;
    while (x < target)
        if (!append(doc, yyjson_obj_get(lib, "spacer"), &x))
            goto done;
    if (!append(doc, yyjson_obj_get(lib, "end"), &x))
        goto done;

    if (width)
        x = width;
    int32_t bounds[] = {0, 0, x, 480};
    int time = (x + 10) / 20;
    if (yyjson_mut_obj_add_strcpy(doc, root, "seed", seed && *seed ? seed : "default")
        && yyjson_mut_obj_add_uint(doc, root, "seed32", hash)
        && yyjson_mut_obj_add_int(doc, root, "time", time < 180 ? 180 : time > 600 ? 600 : time)
        && yyjson_mut_obj_add_val(doc, root, "bounds", yyjson_mut_arr_with_sint32(doc, bounds, 4))
        && yyjson_mut_obj_add_val(doc, root, "size", yyjson_mut_arr_with_sint32(doc, bounds + 2, 2)))
        result = yyjson_mut_doc_imut_copy(doc, alc);
done:
    free(pool);
    yyjson_mut_doc_free(doc);
    yyjson_doc_free(base_doc);
    return result;
}

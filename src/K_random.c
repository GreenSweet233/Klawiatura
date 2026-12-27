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

// v1 catalog entries are self-contained. Reject scripted actors, extra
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

static bool append(yyjson_mut_doc* doc, yyjson_val* chunk, int32_t* x) {
    static const char* keys[] = {"actors", "backdrops", "collisions"};
    static const size_t limits[] = {800, 8000, 255};
    const uint64_t width = number(chunk, "width");
    if (!width || width % 32 || width > 2048 || *x + width > 30000)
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

yyjson_doc* generate_random_level(yyjson_doc* library, const char* seed) {
    static const char base[] =
        "{\"label\":\"@RND\",\"tracks\":[{\"track\":\"smw/overworld\"}],"
        "\"actors\":[],\"collisions\":[],\"segments\":[],\"backdrops\":[]}";
    static const char sky[] =
        "{\"pos\":[0,0,200],\"colors\":[[59,123,163,255],[59,123,163,255],[242,253,252,255],[242,253,252,255]]}";
    yyjson_val* lib = yyjson_doc_get_root(library);
    yyjson_val* chunks = yyjson_obj_get(lib, "pool");
    size_t n = yyjson_arr_size(chunks);
    if (number(lib, "version") != 1 || !n || n > 4096)
        return NULL;

    if (!valid_actors(yyjson_obj_get(lib, "start"), true, false)
        || !valid_actors(yyjson_obj_get(lib, "end"), false, true)
        || !valid_actors(yyjson_obj_get(lib, "spacer"), false, false))
        return NULL;

    // The game builds yyjson in freestanding mode, without a default allocator.
    const yyjson_alc* alc = &library->alc;
    yyjson_doc* base_doc = yyjson_read_opts((char*)base, sizeof(base) - 1, 0, alc, NULL);
    yyjson_doc* sky_doc = yyjson_read_opts((char*)sky, sizeof(sky) - 1, 0, alc, NULL);
    yyjson_mut_doc* doc = yyjson_doc_mut_copy(base_doc, alc);
    yyjson_mut_val* root = yyjson_mut_doc_get_root(doc);
    yyjson_mut_val* background = yyjson_val_mut_copy(doc, yyjson_doc_get_root(sky_doc));
    yyjson_doc* result = NULL;
    yyjson_val** pool = malloc(n * sizeof(*pool));
    RandomState rng;
    uint32_t hash = init_rng(&rng, seed);
    int32_t x = 0;
    if (!pool || !root || !background || !append(doc, yyjson_obj_get(lib, "start"), &x))
        goto done;

    // The compiler emits ID order. Preserve that order when removing a pick.
    size_t idx, count;
    yyjson_val* c;
    uint32_t total = 0, right = 0;
    yyjson_arr_foreach(chunks, idx, count, c) {
        uint64_t w = number(c, "weight");
        if (!valid_actors(c, false, false) || !w || w > 10000 || !yyjson_is_str(yyjson_obj_get(c, "id"))
            || number(c, "left") > 20 || number(c, "right") > 20)
            goto done;
        pool[idx] = c;
        total += (uint32_t)w;
    }

    for (uint32_t left = 3 + below(&rng, 3); left && n; --left) {
        uint32_t r = below(&rng, total);
        size_t i = 0;
        while (r >= number(pool[i], "weight"))
            r -= (uint32_t)number(pool[i++], "weight");
        c = pool[i];
        total -= (uint32_t)number(c, "weight");
        --n;
        memmove(pool + i, pool + i + 1, (n - i) * sizeof(*pool));
        uint32_t cap = (uint32_t)number(c, "left");
        if (cap > right)
            cap = right;
        for (uint32_t j = cap ? below(&rng, cap + 1) : 0; j; --j)
            if (!append(doc, yyjson_obj_get(lib, "spacer"), &x))
                goto done;
        right = (uint32_t)number(c, "right");
        if (!append(doc, c, &x) || !yyjson_mut_arr_append(yyjson_mut_obj_get(root, "segments"),
                yyjson_val_mut_copy(doc, yyjson_obj_get(c, "id"))))
            goto done;
    }
    if (!append(doc, yyjson_obj_get(lib, "end"), &x))
        goto done;

    int32_t bounds[] = {0, 0, x, 480};
    int time = (x + 10) / 20;
    if (yyjson_mut_obj_add_strcpy(doc, root, "seed", seed && *seed ? seed : "default")
        && yyjson_mut_obj_add_uint(doc, root, "seed32", hash)
        && yyjson_mut_obj_add_int(doc, root, "time", time < 180 ? 180 : time > 600 ? 600 : time)
        && yyjson_mut_obj_add_val(doc, root, "bounds", yyjson_mut_arr_with_sint32(doc, bounds, 4))
        && yyjson_mut_obj_add_val(doc, root, "size", yyjson_mut_arr_with_sint32(doc, bounds + 2, 2))
        && yyjson_mut_obj_add_val(doc, background, "size", yyjson_mut_arr_with_sint32(doc, bounds + 2, 2))
        && yyjson_mut_arr_append(yyjson_mut_obj_get(root, "backdrops"), background))
        result = yyjson_mut_doc_imut_copy(doc, alc);
done:
    free(pool);
    yyjson_mut_doc_free(doc);
    yyjson_doc_free(base_doc);
    yyjson_doc_free(sky_doc);
    return result;
}

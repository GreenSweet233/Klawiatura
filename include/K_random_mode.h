#pragma once

#include "K_levels.h"

Bool play_random_level(const char* seed, int width, const char* library_path, const char* dump_path);
Bool playing_random_level();
void free_random_level();
yyjson_doc* random_document(TinyHash key);
void prepare_random_backgrounds();
void draw_random_background(int player_x);
void clear_random_backgrounds();

void cycle_random_seed(Sint8 cycle);
void input_random_seed();
void cycle_random_width(Sint8 cycle);
void input_random_width();
void draw_random_options(float center, size_t selected);

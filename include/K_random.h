#pragma once

#include <yyjson.h>

// Returns a new document owned by the caller, or NULL for an invalid catalog.
yyjson_doc* generate_random_level(yyjson_doc* library, const char* seed, int width);

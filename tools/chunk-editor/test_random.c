// Standalone differential-test driver, no SDL or game window required.
#include "K_random.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char** argv) {
    if (argc < 2)
        return 2;
    yyjson_doc* lib = yyjson_read_file(argv[1], 0, NULL, NULL);
    char seed[512];
    while (fgets(seed, sizeof(seed), stdin)) {
        seed[strcspn(seed, "\r\n")] = 0;
        yyjson_doc* doc = generate_random_level(lib, seed, argc > 2 ? atoi(argv[2]) : 0);
        char* text = yyjson_write(doc, 0, NULL);
        puts(text ? text : "null");
        free(text);
        yyjson_doc_free(doc);
    }
    yyjson_doc_free(lib);
    return 0;
}

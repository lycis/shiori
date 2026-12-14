#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "color.h"
#include "markdown.h"

static void check(const char *input, const char *expected, const char *style) {
    FILE *stream = nullptr;
#ifdef _WIN32
    if(tmpfile_s(&stream) != 0) {
        stream = nullptr;
    }
#else
    stream = tmpfile();
#endif
    if(stream == nullptr) {
        perror("tmpfile");
        exit(1);
    }
    size_t width = markdown_print(stream, input, COLOR_STYLE_SUCCESS);
    rewind(stream);
    char output[4096];
    size_t count = fread(output, 1, sizeof(output) - 1, stream);
    output[count] = '\0';
    fclose(stream);
    char plain[4096];
    size_t used = 0;
    for(size_t i = 0; i < count; ++i) {
        if(output[i] == '\x1b' && output[i + 1] == '[') {
            while(i < count && output[i] != 'm') {
                ++i;
            }
        } else {
            plain[used++] = output[i];
        }
    }
    plain[used] = '\0';
    if(strcmp(plain, expected) != 0 || width != strlen(expected) ||
       (style != nullptr && strstr(output, style) == nullptr)) {
        fprintf(stderr, "Markdown mismatch for %s: %s\n", input, output);
        exit(1);
    }
    if(color_is_enabled() && *color_style_sequence(COLOR_STYLE_RESET) != '\0' &&
       (strncmp(output, ANSI_RESET COLOR_SUCCESS, strlen(ANSI_RESET COLOR_SUCCESS)) != 0 ||
        strcmp(output + count - strlen(ANSI_RESET COLOR_SUCCESS), ANSI_RESET COLOR_SUCCESS) != 0)) {
        fprintf(stderr, "Base style was not restored\n");
        exit(1);
    }
}

int main(void) {
    check("*italic* and **bold**", "italic and bold", "\x1b[3m");
    check("**bold *italic* bold**", "bold italic bold", ANSI_BOLD);
    check("*italic **bold** italic*", "italic bold italic", ANSI_BOLD);
    check("***both***", "both", "\x1b[3m");
    check("[**label**](https://example.com)", "label (https://example.com)", COLOR_INFO);
    check("https://example.com/path. #work/sub, #タグ", "https://example.com/path. #work/sub, #タグ", COLOR_TAG);
    check("`**raw** #tag`", "**raw** #tag", COLOR_METADATA);
    check("**bold `*code*` bold**", "bold *code* bold", COLOR_METADATA);
    check("\\*literal\\* # heading", "*literal* # heading", nullptr);
    check("unmatched * and ** and [broken](", "unmatched * and ** and [broken](", nullptr);
    check("file_name and __bold__", "file_name and bold", ANSI_BOLD);
    color_set_enabled(false);
    check("*raw* **raw** [link](url) #tag", "*raw* **raw** [link](url) #tag", nullptr);
    color_set_enabled(true);
    color_set_stream_enabled(stdout, false);
    check("*raw* #tag", "*raw* #tag", nullptr);
    return 0;
}

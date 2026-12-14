#include "markdown.h"

#include <ctype.h>
#include <string.h>

struct inline_style {
    enum color_style base;
    bool bold;
    bool italic;
    bool code;
    bool link;
    bool tag;
};

static void apply_style(FILE *stream, struct inline_style style) {
    fputs(color_style_sequence_for(stream, COLOR_STYLE_RESET), stream);
    fputs(color_style_sequence_for(stream, style.base), stream);
    if(style.bold) {
        fputs(ANSI_BOLD, stream);
    }
    if(style.italic) {
        fputs("\x1b[3m", stream);
    }
    if(style.code) {
        fputs(COLOR_METADATA, stream);
    } else if(style.link) {
        fputs(COLOR_INFO, stream);
    } else if(style.tag) {
        fputs(COLOR_TAG, stream);
    }
}

static const char *find_delimiter(const char *start, const char *end, char marker, size_t count) {
    for(const char *p = start; p < end; ++p) {
        if(*p == '\\' && p + 1 < end) {
            ++p;
            continue;
        }
        if(*p == '`') {
            const char *code_end = memchr(p + 1, '`', (size_t)(end - p - 1));
            if(code_end != nullptr) {
                p = code_end;
                continue;
            }
        }
        if(*p != marker) {
            continue;
        }
        size_t run = 1;
        while(p + run < end && p[run] == marker) {
            ++run;
        }
        if((run == count || run == 3) && p > start && !isspace((unsigned char)p[-1])) {
            return p + run - count;
        }
        p += run - 1;
    }
    return nullptr;
}

static bool tag_character(unsigned char c) {
    return c >= 128 || isalnum(c) || c == '_' || c == '-' || c == '/';
}

static size_t
render_span(FILE *stream, const char *start, const char *end, struct inline_style style, unsigned int depth) {
    size_t written = 0;
    for(const char *p = start; p < end;) {
        if(*p == '\\' && p + 1 < end && ispunct((unsigned char)p[1])) {
            fputc(p[1], stream);
            ++written;
            p += 2;
            continue;
        }
        if(*p == '`') {
            const char *close = memchr(p + 1, '`', (size_t)(end - p - 1));
            if(close != nullptr && close > p + 1) {
                struct inline_style inner = style;
                inner.code = true;
                apply_style(stream, inner);
                size_t length = (size_t)(close - p - 1);
                fwrite(p + 1, 1, length, stream);
                written += length;
                apply_style(stream, style);
                p = close + 1;
                continue;
            }
        }
        if(depth < 16 && (*p == '*' || *p == '_') && !(p > start && *p == '_' && isalnum((unsigned char)p[-1]))) {
            size_t count = 1;
            while(count < 3 && p + count < end && p[count] == *p) {
                ++count;
            }
            const char *content = p + count;
            const char *close =
                content < end && !isspace((unsigned char)*content) ? find_delimiter(content, end, *p, count) : nullptr;
            if(close != nullptr) {
                struct inline_style inner = style;
                inner.bold = style.bold || count >= 2;
                inner.italic = style.italic || count == 1 || count == 3;
                apply_style(stream, inner);
                written += render_span(stream, content, close, inner, depth + 1);
                apply_style(stream, style);
                p = close + count;
                continue;
            }
        }
        if(depth < 16 && *p == '[') {
            const char *label_end = memchr(p + 1, ']', (size_t)(end - p - 1));
            if(label_end != nullptr && label_end + 1 < end && label_end[1] == '(') {
                const char *close = memchr(label_end + 2, ')', (size_t)(end - label_end - 2));
                if(close != nullptr && label_end > p + 1 && close > label_end + 2) {
                    struct inline_style inner = style;
                    inner.link = true;
                    apply_style(stream, inner);
                    written += render_span(stream, p + 1, label_end, inner, depth + 1);
                    fputs(" (", stream);
                    size_t length = (size_t)(close - label_end - 2);
                    fwrite(label_end + 2, 1, length, stream);
                    fputc(')', stream);
                    written += length + 3;
                    apply_style(stream, style);
                    p = close + 1;
                    continue;
                }
            }
        }
        if((end - p >= 7 && strncmp(p, "http://", 7) == 0) || (end - p >= 8 && strncmp(p, "https://", 8) == 0)) {
            const char *close = p;
            while(close < end && !isspace((unsigned char)*close) && strchr("<>\"", *close) == nullptr) {
                ++close;
            }
            while(close > p && strchr(".,;:!?)]}", close[-1]) != nullptr) {
                --close;
            }
            struct inline_style inner = style;
            inner.link = true;
            apply_style(stream, inner);
            size_t length = (size_t)(close - p);
            fwrite(p, 1, length, stream);
            written += length;
            apply_style(stream, style);
            p = close;
            continue;
        }
        if(*p == '#' && (p == start || isspace((unsigned char)p[-1]) || strchr("([{'\"", p[-1]) != nullptr) &&
           p + 1 < end && tag_character((unsigned char)p[1])) {
            const char *close = p + 1;
            while(close < end && tag_character((unsigned char)*close)) {
                ++close;
            }
            struct inline_style inner = style;
            inner.tag = true;
            apply_style(stream, inner);
            size_t length = (size_t)(close - p);
            fwrite(p, 1, length, stream);
            written += length;
            apply_style(stream, style);
            p = close;
            continue;
        }
        fputc(*p++, stream);
        ++written;
    }
    return written;
}

size_t markdown_print(FILE *stream, const char *text, enum color_style base_style) {
    size_t length = strlen(text);
    if(*color_style_sequence_for(stream, COLOR_STYLE_RESET) == '\0') {
        fputs(text, stream);
        return length;
    }
    struct inline_style style = {.base = base_style};
    apply_style(stream, style);
    size_t written = render_span(stream, text, text + length, style, 0);
    apply_style(stream, style);
    return written;
}

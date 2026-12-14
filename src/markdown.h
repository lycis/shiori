#ifndef SHIORI_MARKDOWN_H
#define SHIORI_MARKDOWN_H

#include <stddef.h>
#include <stdio.h>

#include "color.h"

/* Returns the number of visible bytes written, excluding terminal styles. */
size_t markdown_print(FILE *stream, const char *text, enum color_style base_style);

#endif

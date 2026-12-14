#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "cli.h"
#include "color.h"
#include "commands.h"
#include "common.h"
#include "config.h"
#include "logging.h"
#include "markdown.h"
#include "note.h"

int command_note(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    log_error("Please specify a todo command. Refer to `note help` if required.");

    return R_ERROR;
}

#define MAX_NOTE_TAGS 32
#define MAX_TAG_LENGTH 128

struct tag_list {
    char items[MAX_NOTE_TAGS][MAX_TAG_LENGTH];
    size_t count;
};

int extract_note_tags(const struct note *note, struct tag_list *tags) {
    if(note == nullptr || tags == nullptr) {
        return R_ERROR;
    }

    tags->count = 0;

    const char *p = note->text;

    while(*p != '\0') {
        if(*p != '#') {
            p++;
            continue;
        }

        const char *start = p + 1;

        if(*start == '\0') {
            break;
        }

        size_t len = 0;

        while(start[len] != '\0' && !isspace((unsigned char)start[len]) && start[len] != ',' && start[len] != '.' &&
              start[len] != ';' && start[len] != ':' && start[len] != '!' && start[len] != '?' && start[len] != ')' &&
              start[len] != ']' && start[len] != '}') {
            len++;
        }

        if(len == 0) {
            p++;
            continue;
        }

        /*
         * Shiori's own metadata is not a user tag.
         */
        if(len >= 7 && strncmp(start, "shiori/", 7) == 0) {
            p = start + len;
            continue;
        }

        if(len >= MAX_TAG_LENGTH) {
            log_warning("Ignoring tag that is too long.\n");
            p = start + len;
            continue;
        }

        if(tags->count >= MAX_NOTE_TAGS) {
            log_warning("Maximum number of note tags reached.\n");
            break;
        }

        memcpy(tags->items[tags->count], start, len);

        tags->items[tags->count][len] = '\0';
        tags->count++;

        p = start + len;
    }

    return R_OK;
}

int command_note_show(int argc, char *argv[]) {
    if(argc < 1) {
        log_error("Missing note ID.\n");
        return R_ERROR;
    }

    struct note_list list;
    note_list_init(&list);

    if(read_notes(g_config.notes_filename, &list) != R_OK) {
        log_critical("Failed to read NOTES.md\n");
        note_list_free(&list);
        return R_ERROR;
    }

    struct note *note = note_list_find_by_id(&list, argv[0]);
    if(note == nullptr) {
        log_error("Note not found.");
        note_list_free(&list);
        return R_ERROR;
    }

    printf("🗒️ Note %s\n", (note->id[0] == '\0' ? "<missing id>" : note->id));
    print_divider(60);

    char date_buffer[DEFAULT_BUFFER_SIZE];
    if(format_date(note->created, date_buffer, sizeof(date_buffer)) != R_OK) {
        log_critical("Failed to format date from note.\n");
        note_list_free(&list);
        return R_ERROR;
    }
    printf(
        "%s%-15s: %s\n%s",
        color_style_sequence(COLOR_STYLE_METADATA),
        "Created:",
        date_buffer,
        color_style_sequence(COLOR_STYLE_RESET)
    );

    printf(
        "%s%-15s: %s\n%s",
        color_style_sequence(COLOR_STYLE_METADATA),
        "Topic:",
        note->topic,
        color_style_sequence(COLOR_STYLE_RESET)
    );

    struct tag_list tags;
    extract_note_tags(note, &tags);
    printf("%s%-15s: ", color_style_sequence(COLOR_STYLE_METADATA), "Tags:");
    for(size_t i = 0; i < tags.count; ++i) {
        printf(
            "%s#%s%s ",
            color_style_sequence(COLOR_STYLE_TOPIC),
            tags.items[i],
            color_style_sequence(COLOR_STYLE_METADATA)
        );
    }
    printf("%s\n\n", color_style_sequence(COLOR_STYLE_RESET));

    markdown_print(stdout, note->text, COLOR_STYLE_RESET);
    printf("\n");

    print_divider(60);

    return R_OK;
}

int command_note_help(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    size_t command_count = 0;
    const struct command_definition *commands = get_note_commands(&command_count);

    return print_subcommand_help("note", "allows you to inspect and manage stored notes.", commands, command_count);
}

int command_note_remove(int argc, char *argv[]) {
    if(argc < 1) {
        log_error("Missing note ID.\n");
        return R_ERROR;
    }

    struct note_list notes;
    note_list_init(&notes);

    if(read_notes(g_config.notes_filename, &notes) != R_OK) {
        note_list_free(&notes);
        return R_ERROR;
    }

    if(note_list_remove_by_id(&notes, argv[0]) != R_OK) {
        log_error("Note '%s' not found.\n", argv[0]);
        note_list_free(&notes);
        return R_ERROR;
    }

    struct notes_metadata md;
    if(read_notes_metadata(g_config.notes_filename, &md) != R_OK) {
        log_critical("Failed to read NOTES metadata.\n");
        note_list_free(&notes);
        return R_ERROR;
    }

    if(rewrite_notes(&notes, &md, true) != R_OK) {
        note_list_free(&notes);
        return R_ERROR;
    }

    note_list_free(&notes);

    log_success("Removed note %s.\n", argv[0]);
    return R_OK;
}

int command_note_retopic(int argc, char *argv[]) {
    if(argc < 2) {
        log_error("Usage: %s note retopic <id> <topic>\n", APP_NAME);
        return R_ERROR;
    }

    struct note_list notes;
    note_list_init(&notes);

    if(read_notes(g_config.notes_filename, &notes) != R_OK) {
        note_list_free(&notes);
        return R_ERROR;
    }

    struct note *note = note_list_find_by_id(&notes, argv[0]);

    if(note == nullptr) {
        log_error("Note '%s' not found.\n", argv[0]);
        note_list_free(&notes);
        return R_ERROR;
    }

    if(strcmp(argv[1], "none") == 0) {
        note->topic[0] = '\0';
    } else {
        if(strcpy_s(note->topic, sizeof(note->topic), argv[1]) != 0) {
            log_error("Topic name is too long.\n");
            note_list_free(&notes);
            return R_ERROR;
        }
    }

    struct notes_metadata md;
    if(read_notes_metadata(g_config.notes_filename, &md) != R_OK) {
        log_critical("Failed to read notes metadata.\n");
        return R_ERROR;
    }

    if(rewrite_notes(&notes, &md, false) != R_OK) {
        note_list_free(&notes);
        return R_ERROR;
    }

    note_list_free(&notes);

    if(strcmp(argv[1], "none") == 0) {
        log_success("Removed topic from note %s.\n", argv[0]);
    } else {
        log_success(
            "Changed topic of note %s to %s[%s]%s.\n",
            argv[0],
            color_style_sequence(COLOR_STYLE_TOPIC),
            argv[1],
            color_style_sequence(COLOR_STYLE_RESET)
        );
    }

    return R_OK;
}

static const struct command_definition note_commands[] = {
    {"help", "", "display help to the `note` command", command_note_help, nullptr, 0, true},
    {"add", "[--topic <topic>] <text>", "Add a new note or thought to the day", command_add, nullptr, 0, true},
    {"show", "<id>", "Show the details of a note", command_note_show, nullptr, 0, true},
    {"remove", "<id>", "Remove note from the log", command_note_remove, nullptr, 0, true},
    {"retopic", "<id> <topic>", "Change the topic of an existing note", command_note_retopic, nullptr, 0, true}
};

const struct command_definition *get_note_commands(size_t *count) {
    if(count != nullptr) {
        *count = sizeof(note_commands) / sizeof(note_commands[0]);
    }

    return note_commands;
}

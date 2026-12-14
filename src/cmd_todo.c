#include <ctype.h>
#include <errno.h>
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cli.h"
#include "cmd_shared.h"
#include "color.h"
#include "commands.h"
#include "common.h"
#include "config.h"
#include "logging.h"
#include "markdown.h"
#include "note.h"
#include "platform.h"
#include "todo.h"
#include "todo_list.h"

// Prototypes
int write_todo_metadata(const char *filename, const struct todo_metadata *md);

int initialize_todo_front_matter(const char *filename) {
    struct todo_metadata md;
    md.last_id = 0;
    md.version = 1;

    log_debug("Creating TODO metadata front matter as it is missing.\n");
    if(write_todo_metadata(filename, &md) != R_OK) {
        log_critical("Failed to initialize TODO front matter.\n");
        return R_ERROR;
    }

    log_success("Initialized TODO front matter.\n");
    return R_OK;
}

int read_todo_metadata(char *filename, struct todo_metadata *md) {
    FILE *file = open_base_dir_file(filename, "r");
    if(file == nullptr) {
        log_error("Failed opening %s.\n", filename);
        return R_ERROR;
    }

    md->version = 0;
    md->last_id = 0;

    char line[DEFAULT_BUFFER_SIZE];

    // Front matter must start with ---
    if(fgets(line, sizeof(line), file) == nullptr) {
        fclose(file);
        initialize_todo_front_matter(filename);
        return read_todo_metadata(filename, md);
    }

    if(strcmp(trim(line), "---") != 0) {
        log_warning("Missing TODO front matter in %s.\n", filename);
        fclose(file);

        log_debug("Trying to initialize missing TODO front matter.\n");
        if(initialize_todo_front_matter(filename) != R_OK) {
            return R_ERROR;
        }

        log_success("Initialized TODO front matter.");
        return read_todo_metadata(filename, md);
    }

    bool found_end = false;

    while(fgets(line, sizeof(line), file) != nullptr) {
        char *current = trim(line);

        if(strcmp(current, "---") == 0) {
            found_end = true;
            break;
        }

        // Ignore empty lines
        if(*current == '\0') {
            continue;
        }

        char *colon = strchr(current, ':');

        if(colon == nullptr) {
            log_error("Invalid TODO metadata entry: %s\n", current);
            fclose(file);
            return R_ERROR;
        }

        *colon = '\0';

        char *key = trim(current);
        char *value = trim(colon + 1);

        if(strcmp(key, "version") == 0) {
            if(parse_int(value, &md->version) != R_OK) {
                log_error("Invalid TODO metadata version: %s\n", value);
                fclose(file);
                return R_ERROR;
            }
        } else if(strcmp(key, "last_id") == 0) {
            md->last_id = strtoull(value, nullptr, 10);
        } else {
            log_debug("Ignoring unknown TODO metadata key: %s\n", key);
        }
    }

    fclose(file);

    if(!found_end) {
        log_error("Unterminated TODO front matter in %s.\n", filename);
        return R_ERROR;
    }

    return R_OK;
}

int write_todo_metadata(const char *filename, const struct todo_metadata *md) {
    char file_path[DEFAULT_BUFFER_SIZE];
    if(get_base_dir_file_path(filename, file_path, sizeof(file_path)) != R_OK) {
        return R_ERROR;
    }

    FILE *source = nullptr;
    int err = file_open_utf8(&source, file_path, "r");

    if(err != 0 || source == nullptr) {
        log_error("Failed opening %s.\n", filename);
        return R_ERROR;
    }

    /*
     * Build temporary file path.
     */
    char temp_path[DEFAULT_BUFFER_SIZE];

    int written = snprintf(temp_path, sizeof(temp_path), "%s.tmp", file_path);

    if(written < 0 || (size_t)written >= sizeof(temp_path)) {
        log_error("Temporary file path too long.\n");
        fclose(source);
        return R_ERROR;
    }

    /*
     * Open temporary file.
     */
    FILE *temp = nullptr;

    err = file_open_utf8(&temp, temp_path, "w");

    if(err != 0 || temp == nullptr) {
        log_error("Failed opening temporary file %s.\n", temp_path);
        fclose(source);
        return R_ERROR;
    }

    /*
     * Write updated front matter.
     */
    if(fprintf(
           temp,
           "---\n"
           "version: %d\n"
           "last_id: %llu\n"
           "---\n\n",
           md->version,
           md->last_id
       ) < 0) {
        log_error("Failed writing TODO metadata.\n");
        fclose(source);
        fclose(temp);
        file_remove_utf8(temp_path);
        return R_ERROR;
    }

    /*
     * Determine whether the existing file already has front matter.
     */
    char line[DEFAULT_BUFFER_SIZE];
    bool has_front_matter = false;

    if(fgets(line, sizeof(line), source) != nullptr) {
        if(strcmp(trim(line), "---") == 0) {
            has_front_matter = true;
        }
    }

    /*
     * Existing front matter:
     *
     * Skip everything until its closing "---".
     */
    if(has_front_matter) {
        bool found_end = false;

        while(fgets(line, sizeof(line), source) != nullptr) {
            if(strcmp(trim(line), "---") == 0) {
                found_end = true;
                break;
            }
        }

        if(!found_end) {
            log_error("Unterminated TODO front matter in %s.\n", filename);

            fclose(source);
            fclose(temp);
            file_remove_utf8(temp_path);

            return R_ERROR;
        }

        /*
         * Our new front matter already ends with a blank line.
         *
         * If the old front matter also had a separating blank line,
         * skip it so we don't accumulate blank lines every time the
         * metadata is updated.
         */
        long position = ftell(source);

        if(fgets(line, sizeof(line), source) != nullptr) {
            char *current = trim(line);

            if(*current != '\0') {
                /*
                 * Not an empty separator, so put the file pointer
                 * back before this line.
                 */
                if(fseek(source, position, SEEK_SET) != 0) {
                    log_error("Failed repositioning %s while updating metadata.\n", filename);

                    fclose(source);
                    fclose(temp);
                    file_remove_utf8(temp_path);

                    return R_ERROR;
                }
            }
        }
    } else {
        /*
         * No front matter existed.
         *
         * We already consumed the first line while checking for it,
         * so rewind and preserve the entire original file.
         */
        if(fseek(source, 0, SEEK_SET) != 0) {
            log_error("Failed repositioning %s while updating metadata.\n", filename);
            fclose(source);
            fclose(temp);
            file_remove_utf8(temp_path);
            return R_ERROR;
        }
    }

    /*
     * Copy the remaining Markdown content unchanged.
     */
    while(fgets(line, sizeof(line), source) != nullptr) {
        if(fputs(line, temp) == EOF) {
            log_error("Failed writing temporary TODO file.\n");

            fclose(source);
            fclose(temp);
            file_remove_utf8(temp_path);

            return R_ERROR;
        }
    }

    /*
     * Make sure the reads/writes themselves did not fail.
     */
    if(ferror(source)) {
        log_error("Failed reading %s.\n", filename);

        fclose(source);
        fclose(temp);
        file_remove_utf8(temp_path);

        return R_ERROR;
    }

    if(fclose(source) != 0) {
        log_warning("Failed closing %s cleanly.\n", filename);
    }

    if(fclose(temp) != 0) {
        log_error("Failed closing temporary TODO file.\n");
        file_remove_utf8(temp_path);
        return R_ERROR;
    }

    /*
     * Build backup path.
     */
    char backup_path[DEFAULT_BUFFER_SIZE];

    written = snprintf(backup_path, sizeof(backup_path), "%s.bak", file_path);

    if(written < 0 || (size_t)written >= sizeof(backup_path)) {
        log_error("Backup path too long.\n");
        file_remove_utf8(temp_path);
        return R_ERROR;
    }

    /*
     * Remove a stale backup from an earlier operation.
     */
    if(file_access_utf8(backup_path, F_OK) == 0) {
        log_debug("Removing existing TODO backup.\n");

        if(file_remove_utf8(backup_path) != 0) {
            log_error("Could not remove old backup: %s\n", backup_path);

            file_remove_utf8(temp_path);
            return R_ERROR;
        }
    }

    /*
     * Move the current file out of the way.
     */
    log_debug("Backing up %s.\n", filename);

    if(file_rename_utf8(file_path, backup_path) != 0) {
        log_error("Failed backing up %s.\n", filename);
        file_remove_utf8(temp_path);
        return R_ERROR;
    }

    /*
     * Install the new version.
     */
    log_debug("Replacing %s with updated metadata.\n", filename);

    if(file_rename_utf8(temp_path, file_path) != 0) {
        log_error("Failed replacing %s.\n", filename);

        /*
         * Try to restore the original file.
         */
        log_debug("Restoring %s from backup.\n", filename);

        if(file_rename_utf8(backup_path, file_path) != 0) {
            log_critical(
                "Failed restoring %s from backup. "
                "The original file remains at %s.\n",
                filename,
                backup_path
            );
        }

        return R_ERROR;
    }

    /*
     * New file is safely installed. Backup is no longer required.
     */
    if(file_remove_utf8(backup_path) != 0) {
        log_warning("Could not remove backup: %s\n", backup_path);
    }

    return R_OK;
}

int create_todo_from_args(int argc, char *argv[], struct todo *item) {
    item->text[0] = '\0';
    item->topic[0] = '\0';
    item->due = 0;
    item->started = 0;
    item->completed = 0;
    item->priority = TODO_PRIORITY_NONE;
    bool priority_seen = false;

    size_t used = 0;

    for(int i = 0; i < argc; ++i) {
        if(strcmp(argv[i], "--priority") == 0 || strcmp(argv[i], "-p") == 0) {
            if(priority_seen || i + 1 >= argc || parse_todo_priority(argv[i + 1], &item->priority) != R_OK) {
                log_error("--priority requires one of high, medium, low, none and may appear only once.\n");
                return R_ERROR;
            }
            priority_seen = true;
            i++;
            continue;
        }

        if(strcmp(argv[i], "--due") == 0 || strcmp(argv[i], "-d") == 0) {
            if(i == argc - 1) {
                log_error("--due requires a due date.\n");
                return R_ERROR;
            }

            char *due_date = argv[i + 1];
            if(parse_date_arg(argv[i + 1], &item->due) != R_OK) {
                return R_ERROR;
            }

            log_debug("Due date detected: %s\n", due_date);

            i++;
            continue;
        }

        if(strcmp(argv[i], "--topic") == 0 || strcmp(argv[i], "-t") == 0) {
            if(i == argc - 1) {
                log_error("--topic requires a topic name.\n");
                return R_ERROR;
            }

            if(strcpy_s(item->topic, sizeof(item->topic), argv[i + 1]) != 0) {
                log_error("Topic name is too long.\n");
                return R_ERROR;
            }

            i++;
            continue;
        }

        int written = snprintf(item->text + used, sizeof(item->text) - used, "%s%s", used > 0 ? " " : "", argv[i]);
        if(written < 0 || (size_t)written >= sizeof(item->text) - used) {
            log_error("Todo text is too long.\n");
            return R_ERROR;
        }

        used += (size_t)written;
    }

    if(used == 0) {
        log_error("Todo text cannot be empty.\n");
        return R_ERROR;
    }

    struct todo_metadata md;
    if(read_todo_metadata(g_config.todo_filename, &md) != R_OK) {
        log_critical("Could not read TODO metadata.");
        return R_ERROR;
    }

    unsigned long long next_id;
    if(ckd_add(&next_id, md.last_id, 1ULL)) {
        log_critical("Todo ID space exhausted. You cannot log more todos.\n");
        return R_ERROR;
    }

    item->id = md.last_id;
    md.last_id = next_id;

    item->created = time(nullptr);
    item->status = OPEN;

    log_debug("Updating todo metadata with last_id change.");
    if(write_todo_metadata(g_config.todo_filename, &md) != R_OK) {
        return R_ERROR;
    }

    return R_OK;
}

static int write_todo_markdown(FILE *file, const struct todo *item) {
    char created_date[11];

    if(format_date(item->created, created_date, sizeof(created_date)) != R_OK) {
        return R_ERROR;
    }

    if(fprintf(
           file,
           "* [%s] %s #%s/id/%llu #%s/created/%s",
           todo_status_mark(item->status),
           item->text,
           APP_NAME,
           item->id,
           APP_NAME,
           created_date
       ) < 0) {
        log_error("Failed writing todo %llu.\n", item->id);
        return R_ERROR;
    }

    if(item->due != 0) {
        char due_date[11];

        if(format_date(item->due, due_date, sizeof(due_date)) != R_OK) {
            return R_ERROR;
        }

        if(fprintf(file, " #%s/due/%s", APP_NAME, due_date) < 0) {
            log_error("Failed writing due date for todo %llu.\n", item->id);
            return R_ERROR;
        }
    }

    const time_t lifecycle_dates[] = {item->started, item->completed};
    const char *lifecycle_names[] = {"started", "completed"};
    for(size_t i = 0; i < 2; ++i) {
        if(lifecycle_dates[i] != 0) {
            char date[11];
            if(format_date(lifecycle_dates[i], date, sizeof(date)) != R_OK ||
               fprintf(file, " #%s/%s/%s", APP_NAME, lifecycle_names[i], date) < 0) {
                return R_ERROR;
            }
        }
    }

    if(item->topic[0] != '\0') {
        char encoded_topic[DEFAULT_BUFFER_SIZE * 3];
        if(encode_topic(item->topic, encoded_topic, sizeof(encoded_topic)) != R_OK) {
            log_error("Failed encoding topic for todo %llu.\n", item->id);
            return R_ERROR;
        }

        if(fprintf(file, " #%s/topic/%s", APP_NAME, encoded_topic) < 0) {
            log_error("Failed writing topic for todo %llu.\n", item->id);
            return R_ERROR;
        }
    }

    if(item->priority != TODO_PRIORITY_NONE &&
       fprintf(file, " #%s/priority/%s", APP_NAME, todo_priority_string(item->priority)) < 0) {
        log_error("Failed writing priority for todo %llu.\n", item->id);
        return R_ERROR;
    }

    if(fputc('\n', file) == EOF) {
        log_error("Failed finishing todo %llu.\n", item->id);
        return R_ERROR;
    }

    return R_OK;
}

int write_todo(char *filename, struct todo *item) {
    char file_path[DEFAULT_BUFFER_SIZE];
    if(get_base_dir_file_path(filename, file_path, sizeof(file_path)) != R_OK) {
        return R_ERROR;
    }

    FILE *file = nullptr;

    int err = file_open_utf8(&file, file_path, "a");

    if(err != 0 || file == nullptr) {
        log_error("Failed opening %s.\n", filename);
        return R_ERROR;
    }

    int result = write_todo_markdown(file, item);

    if(fclose(file) != 0) {
        log_error("Failed closing %s.\n", filename);
        return R_ERROR;
    }

    return result;
}

int command_todo_add(int argc, char *argv[]) {
    if(has_switch(argc, argv, "--help", false) || has_switch(argc, argv, "-h", false)) {
        printf(
            "Usage: %s todo add [--topic <topic>] [--due <date>] [-p, --priority <high|medium|low|none>] <text>\n",
            APP_NAME
        );
        return R_OK;
    }
    log_debug("Adding a new todo.\n");

    struct todo item;

    if(create_todo_from_args(argc, argv, &item) != R_OK) {
        return R_ERROR;
    }

    if(write_todo(g_config.todo_filename, &item) != R_OK) {
        return R_ERROR;
    }

    log_success("Task noted. [%llu]\n", item.id);
    return R_OK;
}

struct todo_filter {
    bool priority_set;
    enum todo_priority priority;
    bool show_open;
    bool show_in_progress;
    bool show_done;
    bool show_cancelled;
    bool show_deferred;

    const char **tags;
    size_t tag_count;

    enum {
        TODO_DATE_ANY,
        TODO_DATE_OVERDUE,
        TODO_DATE_TODAY,
        TODO_DATE_THIS_WEEK,
        TODO_DATE_NONE
    } date_filter;
    time_t today;
    time_t week_start;
    time_t week_end;
};

static bool todo_has_tag(const struct todo *item, const char *tag) {
    char needle[DEFAULT_BUFFER_SIZE];

    snprintf(needle, sizeof(needle), "#%s", tag);

    log_debug("Checking tag: text='%s' needle='%s'\n", item->text, needle);

    return strstr(item->text, needle) != nullptr;
}

static bool todo_matches_filter(const struct todo *item, const struct todo_filter *filter) {
    if(filter->priority_set && item->priority != filter->priority) {
        return false;
    }

    bool status_matches = false;

    switch(item->status) {
    case OPEN:
        status_matches = filter->show_open;
        break;

    case IN_PROGRESS:
        status_matches = filter->show_in_progress;
        break;

    case DONE:
        status_matches = filter->show_done;
        break;

    case CANCELLED:
        status_matches = filter->show_cancelled;
        break;

    case DEFERRED:
        status_matches = filter->show_deferred;
        break;
    }

    log_debug("Status filter: item %llu (%d) -> %d\n", item->id, item->status, status_matches);

    if(!status_matches) {
        return false;
    }

    for(size_t i = 0; i < filter->tag_count; ++i) {
        if(!todo_has_tag(item, filter->tags[i])) {
            return false;
        }
    }

    switch(filter->date_filter) {
    case TODO_DATE_OVERDUE:
        return item->due != 0 && compare_dates(item->due, filter->today) < 0;
    case TODO_DATE_TODAY:
        return item->due != 0 && compare_dates(item->due, filter->today) == 0;
    case TODO_DATE_THIS_WEEK:
        return item->due != 0 && compare_dates(item->due, filter->week_start) >= 0 &&
               compare_dates(item->due, filter->week_end) <= 0;
    case TODO_DATE_NONE:
        return item->due == 0;
    case TODO_DATE_ANY:
        return true;
    }

    return false;
}

static int initialize_date_filter(struct todo_filter *filter, int argc, char *argv[]) {
    struct {
        const char *option;
        int value;
    } date_options[] = {
        {"--overdue", TODO_DATE_OVERDUE},
        {"--due-today", TODO_DATE_TODAY},
        {"--due-this-week", TODO_DATE_THIS_WEEK},
        {"--no-due-date", TODO_DATE_NONE}
    };
    size_t selected = 0;

    for(size_t i = 0; i < sizeof(date_options) / sizeof(date_options[0]); ++i) {
        if(has_switch(argc, argv, date_options[i].option, false)) {
            filter->date_filter = date_options[i].value;
            selected++;
        }
    }

    if(selected > 1) {
        log_error("Date filters are mutually exclusive.\n");
        return R_ERROR;
    }

    time_t now = time(nullptr);
    if(now == (time_t)-1 || parse_date_arg("today", &filter->today) != R_OK) {
        log_error("Failed to determine today's date.\n");
        return R_ERROR;
    }

    struct tm monday;
    if(localtime_s(&monday, &filter->today) != 0) {
        log_error("Failed to determine the current week.\n");
        return R_ERROR;
    }

    /* tm_wday uses Sunday=0. Convert it to Monday=0 without locale data. */
    monday.tm_mday -= (monday.tm_wday + 6) % 7;
    monday.tm_isdst = -1;
    filter->week_start = mktime(&monday);
    if(filter->week_start == (time_t)-1) {
        log_error("Failed to determine the current week.\n");
        return R_ERROR;
    }

    struct tm sunday = monday;
    sunday.tm_mday += 6;
    sunday.tm_isdst = -1;
    filter->week_end = mktime(&sunday);
    if(filter->week_end == (time_t)-1) {
        log_error("Failed to determine the current week.\n");
        return R_ERROR;
    }

    return R_OK;
}

static int command_todo_list(int argc, char *argv[]) {
    if(has_switch(argc, argv, "--help", true) || has_switch(argc, argv, "-h", true)) {
        printf(
            "Usage:\n"
            "  %s todo list [options]\n"
            "\n"
            "Lists todos from %s.\n"
            "\n"
            "By default, open, in-progress, and deferred todos are shown.\n"
            "\n"
            "Options:\n"
            "  %-18s Show open todos\n"
            "  %-18s Show in-progress todos\n"
            "  %-18s Show completed todos\n"
            "  %-18s Show cancelled todos\n"
            "  %-18s Show deferred todos\n"
            "  %-18s Show todos of all statuses\n"
            "  %-18s Filter by tag; may be specified multiple times\n"
            "  %-18s Show todos due before today\n"
            "  %-18s Show todos due today\n"
            "  %-18s Show todos due Monday through Sunday this week\n"
            "  %-18s Show todos without a due date\n"
            "  --priority, -p <high|medium|low|none> Filter by priority\n"
            "  %-18s Show this help\n"
            "\n"
            "Examples:\n"
            "  %s todo list\n"
            "  %s todo list --done\n"
            "  %s todo list --all\n"
            "  %s todo list --tag work\n"
            "  %s todo list --tag work --tag urgent\n"
            "  %s todo list --done --tag work\n"
            "  %s todo list --overdue --tag work\n",
            APP_NAME,
            g_config.todo_filename,
            "--open",
            "--in-progress",
            "--done",
            "--cancelled",
            "--deferred",
            "--all",
            "--tag <tag>",
            "--overdue",
            "--due-today",
            "--due-this-week",
            "--no-due-date",
            "-h, --help",
            APP_NAME,
            APP_NAME,
            APP_NAME,
            APP_NAME,
            APP_NAME,
            APP_NAME,
            APP_NAME
        );

        return R_OK;
    }

    log_debug("Listing todos (c=%d)\n", argc);

    struct todo_list todos;
    todo_list_init(&todos);

    if(read_todos(g_config.todo_filename, &todos) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    // Default filter is open, in progress, and deferred.
    struct todo_filter filter = {
        .show_open = true,
        .show_in_progress = true,
        .show_done = false,
        .show_cancelled = false,
        .show_deferred = true
    };

    for(int i = 0; i < argc; ++i) {
        if(strcmp(argv[i], "--priority") == 0 || strcmp(argv[i], "-p") == 0) {
            if(filter.priority_set || i + 1 >= argc || parse_todo_priority(argv[i + 1], &filter.priority) != R_OK) {
                log_error("--priority requires one of high, medium, low, none and may appear only once.\n");
                todo_list_free(&todos);
                return R_ERROR;
            }
            filter.priority_set = true;
            i++;
        } else if(strcmp(argv[i], "--tag") == 0 && i + 1 < argc) {
            i++;
        }
    }

    if(initialize_date_filter(&filter, argc, argv) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    bool has_status_filter = has_switch(argc, argv, "--open", false) ||
                             has_switch(argc, argv, "--in-progress", false) ||
                             has_switch(argc, argv, "--done", false) || has_switch(argc, argv, "--cancelled", false) ||
                             has_switch(argc, argv, "--deferred", false) || has_switch(argc, argv, "--all", false);

    if(has_status_filter) {
        filter.show_open = false;
        filter.show_in_progress = false;
        filter.show_done = false;
        filter.show_cancelled = false;
        filter.show_deferred = false;
    }

    if(has_switch(argc, argv, "--open", false)) {
        filter.show_open = true;
    }
    if(has_switch(argc, argv, "--in-progress", false)) {
        filter.show_in_progress = true;
    }
    if(has_switch(argc, argv, "--done", false)) {
        filter.show_done = true;
    }
    if(has_switch(argc, argv, "--cancelled", false)) {
        filter.show_cancelled = true;
    }
    if(has_switch(argc, argv, "--deferred", false)) {
        filter.show_deferred = true;
    }
    if(has_switch(argc, argv, "--all", false)) {
        filter.show_open = true;
        filter.show_in_progress = true;
        filter.show_done = true;
        filter.show_cancelled = true;
        filter.show_deferred = true;
    }

    // tag filters
    const char *tags[32];
    size_t tag_count = 0;

    for(int i = 0; i < argc; ++i) {
        if(strcmp(argv[i], "--tag") == 0) {
            if(i + 1 >= argc) {
                log_error("--tag requires a tag name.\n");
                todo_list_free(&todos);
                return R_ERROR;
            }

            if(tag_count >= 32) {
                log_error("Too many tag filters.\n");
                todo_list_free(&todos);
                return R_ERROR;
            }

            tags[tag_count++] = argv[i + 1];
            i++; // skip the value we just consumed
        }
    }

    filter.tags = tags;
    filter.tag_count = tag_count;

    for(size_t i = 0; i < filter.tag_count; ++i) {
        log_debug("Tag filter %zu: '%s'\n", i, filter.tags[i]);
    }

    for(size_t i = 0; i < todos.count; ++i) {
        struct todo *item = &todos.items[i];
        char date[11];

        if(format_todo_date(item->created, date, sizeof(date)) != R_OK) {
            strcpy_s(date, sizeof(date), "??????????");
        }

        if(todo_matches_filter(item, &filter)) {
            char due_buffer[DEFAULT_BUFFER_SIZE];
            if(item->due != 0) {
                char dbuffer[20];
                if(format_date(item->due, dbuffer, sizeof(dbuffer)) != R_OK) {
                    log_critical("Failed to format due date.\n");
                    todo_list_free(&todos);
                    return R_ERROR;
                }

                sprintf(due_buffer, " ⏰ %s", dbuffer);
            } else {
                sprintf(due_buffer, "");
            }

            printf("%s %-4llu ", todo_status_icon(item->status), item->id);
            size_t text_width = markdown_print(stdout, item->text, COLOR_STYLE_RESET);
            for(size_t padding = text_width; padding < 40; ++padding) {
                putchar(' ');
            }
            printf(" ➕ %s%s", date, due_buffer);
            const time_t lifecycle_dates[] = {item->started, item->completed};
            const char *lifecycle_names[] = {"Started", "Completed"};
            for(size_t j = 0; j < 2; ++j) {
                if(lifecycle_dates[j] != 0) {
                    char lifecycle_date[11];
                    if(format_todo_date(lifecycle_dates[j], lifecycle_date, sizeof(lifecycle_date)) != R_OK) {
                        todo_list_free(&todos);
                        return R_ERROR;
                    }
                    printf(" %s: %s", lifecycle_names[j], lifecycle_date);
                }
            }
            print_todo_priority_suffix(item);
            print_todo_topic_suffix(item);
            printf("\n");
        }
    }

    todo_list_free(&todos);
    return R_OK;
}

static int parse_todo_id(const char *value, unsigned long long *id) {
    if(value[0] == '\0' || value[0] == '-') {
        log_error("Invalid todo ID: %s\n", value);
        return R_ERROR;
    }

    char *end = nullptr;

    errno = 0;
    unsigned long long parsed = strtoull(value, &end, 10);

    if(errno == ERANGE || end == value || *end != '\0') {
        log_error("Invalid todo ID: %s\n", value);
        return R_ERROR;
    }

    *id = parsed;
    return R_OK;
}

static void print_todo_tags(const char *text) {
    const char *current = text;
    bool found = false;

    while(*current != '\0') {
        while(isspace((unsigned char)*current)) {
            current++;
        }

        const char *token = current;

        while(*current != '\0' && !isspace((unsigned char)*current)) {
            current++;
        }

        size_t length = (size_t)(current - token);

        if(length > 1 && token[0] == '#' &&
           !(length >= strlen("#shiori/") && strncmp(token, "#shiori/", strlen("#shiori/")) == 0)) {
            printf(
                "%s%s%.*s%s",
                found ? ", " : "",
                color_style_sequence(COLOR_STYLE_TOPIC),
                (int)(length - 1),
                token + 1,
                color_style_sequence(COLOR_STYLE_RESET)
            );
            found = true;
        }
    }

    if(!found) {
        printf("none");
    }

    printf("\n");
}

static enum color_style todo_status_color(todo_status status) {
    switch(status) {
    case OPEN:
        return COLOR_STYLE_OPEN;
    case IN_PROGRESS:
        return COLOR_STYLE_WARNING;
    case DONE:
        return COLOR_STYLE_SUCCESS;
    case CANCELLED:
        return COLOR_STYLE_METADATA;
    case DEFERRED:
        return COLOR_STYLE_INFO;
    default:
        return COLOR_STYLE_METADATA;
    }
}

static int command_todo_show(int argc, char *argv[]) {
    if(argc != 1) {
        log_error("You must specify exactly one todo ID to show.\n");
        return R_ERROR;
    }

    unsigned long long id;

    if(parse_todo_id(argv[0], &id) != R_OK) {
        return R_ERROR;
    }

    struct todo_list todos;
    todo_list_init(&todos);

    if(read_todos(g_config.todo_filename, &todos) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    struct todo *item = todo_list_find_by_id(&todos, id);

    if(item == nullptr) {
        log_error("Todo %llu not found.\n", id);
        todo_list_free(&todos);
        return R_ERROR;
    }

    char created_date[11];

    if(format_todo_date(item->created, created_date, sizeof(created_date)) != R_OK) {
        log_error("Failed to format creation date for todo %llu.\n", id);
        todo_list_free(&todos);
        return R_ERROR;
    }

    char due_date[11];
    const char *due = "none";

    if(item->due != 0) {
        if(format_todo_date(item->due, due_date, sizeof(due_date)) != R_OK) {
            log_error("Failed to format due date for todo %llu.\n", id);
            todo_list_free(&todos);
            return R_ERROR;
        }

        due = due_date;
    }

    char started_date[11] = "none";
    char completed_date[11] = "none";
    if((item->started != 0 && format_todo_date(item->started, started_date, sizeof(started_date)) != R_OK) ||
       (item->completed != 0 && format_todo_date(item->completed, completed_date, sizeof(completed_date)) != R_OK)) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    enum color_style status_color = todo_status_color(item->status);

    printf(
        "%s%s%s Todo %llu%s\n",
        color_style_sequence(COLOR_STYLE_BOLD),
        color_style_sequence(status_color),
        todo_status_icon(item->status),
        item->id,
        color_style_sequence(COLOR_STYLE_RESET)
    );
    print_divider(48);
    printf("\n");

    printf(
        "  %s🔖 ID:%s %llu\n",
        color_style_sequence(COLOR_STYLE_METADATA),
        color_style_sequence(COLOR_STYLE_RESET),
        item->id
    );
    printf(
        "  %s🚦 Status:%s %s%s%s\n",
        color_style_sequence(COLOR_STYLE_METADATA),
        color_style_sequence(COLOR_STYLE_RESET),
        color_style_sequence(status_color),
        todo_status_string(item->status),
        color_style_sequence(COLOR_STYLE_RESET)
    );
    printf("  %s📝 Text:%s ", color_style_sequence(COLOR_STYLE_METADATA), color_style_sequence(COLOR_STYLE_RESET));
    markdown_print(stdout, item->text, COLOR_STYLE_RESET);
    printf("\n");
    printf(
        "  %s➕ Created:%s %s\n",
        color_style_sequence(COLOR_STYLE_METADATA),
        color_style_sequence(COLOR_STYLE_RESET),
        created_date
    );
    printf(
        "  %s⏰ Due:%s %s%s%s\n",
        color_style_sequence(COLOR_STYLE_METADATA),
        color_style_sequence(COLOR_STYLE_RESET),
        color_style_sequence(item->due != 0 ? COLOR_STYLE_DUE_DATE : COLOR_STYLE_METADATA),
        due,
        color_style_sequence(COLOR_STYLE_RESET)
    );
    printf(
        "  %s🪧 Topic:%s %s%s%s\n",
        color_style_sequence(COLOR_STYLE_METADATA),
        color_style_sequence(COLOR_STYLE_RESET),
        color_style_sequence(item->topic[0] != '\0' ? COLOR_STYLE_TOPIC : COLOR_STYLE_METADATA),
        item->topic[0] != '\0' ? item->topic : "none",
        color_style_sequence(COLOR_STYLE_RESET)
    );
    printf("  Started: %s\n  Completed: %s\n", started_date, completed_date);
    printf("  Priority: %s\n", todo_priority_string(item->priority));
    printf("  %s🏷️ Tags:%s ", color_style_sequence(COLOR_STYLE_METADATA), color_style_sequence(COLOR_STYLE_RESET));
    print_todo_tags(item->text);

    printf("\n");
    print_divider(48);

    todo_list_free(&todos);
    return R_OK;
}

int write_todo_list(const char *filename, const struct todo_list *list, const struct todo_metadata *md) {
    char file_path[DEFAULT_BUFFER_SIZE];
    if(get_base_dir_file_path(filename, file_path, sizeof(file_path)) != R_OK) {
        return R_ERROR;
    }

    char temp_path[DEFAULT_BUFFER_SIZE];
    char backup_path[DEFAULT_BUFFER_SIZE];

    int written = snprintf(temp_path, sizeof(temp_path), "%s.tmp", file_path);

    if(written < 0 || (size_t)written >= sizeof(temp_path)) {
        log_error("Temporary file path too long.\n");
        return R_ERROR;
    }

    written = snprintf(backup_path, sizeof(backup_path), "%s.bak", file_path);

    if(written < 0 || (size_t)written >= sizeof(backup_path)) {
        log_error("Backup file path too long.\n");
        return R_ERROR;
    }

    FILE *temp = nullptr;

    int err = file_open_utf8(&temp, temp_path, "w");

    if(err != 0 || temp == nullptr) {
        log_error("Failed opening temporary TODO file.\n");
        return R_ERROR;
    }

    /*
     * Write front matter.
     */
    if(fprintf(
           temp,
           "---\n"
           "version: %d\n"
           "last_id: %llu\n"
           "---\n\n",
           md->version,
           md->last_id
       ) < 0) {
        log_error("Failed writing TODO metadata.\n");
        fclose(temp);
        file_remove_utf8(temp_path);
        return R_ERROR;
    }

    /*
     * Write all todos using the shared serializer.
     */
    for(size_t i = 0; i < list->count; ++i) {
        if(write_todo_markdown(temp, &list->items[i]) != R_OK) {
            log_error("Failed writing todo %llu.\n", list->items[i].id);

            fclose(temp);
            file_remove_utf8(temp_path);
            return R_ERROR;
        }
    }

    /*
     * Ensure everything reached the file successfully.
     */
    if(fclose(temp) != 0) {
        log_error("Failed closing temporary TODO file.\n");
        file_remove_utf8(temp_path);
        return R_ERROR;
    }

    /*
     * Remove stale backup if one exists.
     */
    if(file_access_utf8(backup_path, F_OK) == 0) {
        if(file_remove_utf8(backup_path) != 0) {
            log_error("Could not remove old TODO backup: %s\n", backup_path);

            file_remove_utf8(temp_path);
            return R_ERROR;
        }
    }

    /*
     * Back up current file.
     */
    if(file_rename_utf8(file_path, backup_path) != 0) {
        log_error("Failed backing up %s.\n", filename);

        file_remove_utf8(temp_path);
        return R_ERROR;
    }

    /*
     * Replace original with new file.
     */
    if(file_rename_utf8(temp_path, file_path) != 0) {
        log_error("Failed replacing %s.\n", filename);

        if(file_rename_utf8(backup_path, file_path) != 0) {
            log_critical("Failed restoring %s. Backup remains at %s.\n", filename, backup_path);
        }

        return R_ERROR;
    }

    /*
     * Cleanup backup.
     */
    if(file_remove_utf8(backup_path) != 0) {
        log_warning("Could not remove TODO backup: %s\n", backup_path);
    }

    return R_OK;
}

static int set_todo_status(unsigned long long id, todo_status status) {
    struct todo_list todos;
    todo_list_init(&todos);

    if(read_todos(g_config.todo_filename, &todos) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    struct todo *item = todo_list_find_by_id(&todos, id);
    if(item == nullptr) {
        log_error("ID not found\n");
        todo_list_free(&todos);
        return R_ERROR;
    }

    if(item->status == status) {
        log_error("Todo %llu is already %s.\n", id, todo_status_string(status));
        todo_list_free(&todos);
        return R_ERROR;
    }

    time_t today;
    if(parse_date_arg("today", &today) != R_OK || transition_todo(item, status, today) != R_OK) {
        log_error("Cannot update lifecycle dates for todo %llu. Completion cannot precede its start.\n", id);
        todo_list_free(&todos);
        return R_ERROR;
    }
    log_debug("Moving todo %llu to %s.\n", id, todo_status_string(status));

    // write todo list back to file
    struct todo_metadata md;

    if(read_todo_metadata(g_config.todo_filename, &md) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    if(write_todo_list(g_config.todo_filename, &todos, &md) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    log_success("Moved %llu (", id);
    markdown_print(stdout, item->text, COLOR_STYLE_SUCCESS);
    printf(") to %s.%s\n", todo_status_string(item->status), color_style_sequence(COLOR_STYLE_RESET));
    todo_list_free(&todos);
    return R_OK;
}

static int command_todo_start(int argc, char *argv[]) {
    log_debug("Moving item into progress\n");

    if(argc != 1) {
        log_error("You must specify exactly one task id to start.\n");
        return R_ERROR;
    }

    unsigned long long id;
    if(parse_todo_id(argv[0], &id) != R_OK) {
        return R_ERROR;
    }

    return set_todo_status(id, IN_PROGRESS);
}

static int command_todo_done(int argc, char *argv[]) {
    log_debug("Moving item into done\n");

    if(argc != 1) {
        log_error("You must specify exactly one task id to mark done.\n");
        return R_ERROR;
    }

    unsigned long long id;
    if(parse_todo_id(argv[0], &id) != R_OK) {
        return R_ERROR;
    }

    return set_todo_status(id, DONE);
}

static int command_todo_reopen(int argc, char *argv[]) {
    log_debug("Moving item into open\n");

    if(argc != 1) {
        log_error("You must specify exactly one task id to reopen.\n");
        return R_ERROR;
    }

    unsigned long long id;
    if(parse_todo_id(argv[0], &id) != R_OK) {
        return R_ERROR;
    }

    return set_todo_status(id, OPEN);
}

static int command_todo_cancel(int argc, char *argv[]) {
    log_debug("Moving item into cancelled\n");

    if(argc != 1) {
        log_error("You must specify exactly one task id to cancel.\n");
        return R_ERROR;
    }

    unsigned long long id;
    if(parse_todo_id(argv[0], &id) != R_OK) {
        return R_ERROR;
    }

    return set_todo_status(id, CANCELLED);
}

static int command_todo_defer(int argc, char *argv[]) {
    log_debug("Moving item into deferred\n");

    if(argc != 1) {
        log_error("You must specify exactly one task id to defer.\n");
        return R_ERROR;
    }

    unsigned long long id;
    if(parse_todo_id(argv[0], &id) != R_OK) {
        return R_ERROR;
    }

    return set_todo_status(id, DEFERRED);
}

static int command_todo_rewrite(int argc, char *argv[]) {
    if(has_switch(argc, argv, "--help", false) || has_switch(argc, argv, "-h", false)) {
        printf(
            "Usage: %s todo rewrite <id> [<text>] [--due <date|none>] [-p, --priority <high|medium|low|none>]\n",
            APP_NAME
        );
        return R_OK;
    }
    if(argc < 2) {
        log_error("You must specify a task id and something to change.\n");
        return R_ERROR;
    }

    unsigned long long id;

    if(parse_todo_id(argv[0], &id) != R_OK) {
        return R_ERROR;
    }

    /*
     * Parse arguments.
     *
     * Text is optional.
     * Due date is optional.
     */
    time_t new_due = 0;
    bool due_changed = false;
    bool priority_changed = false;
    enum todo_priority new_priority = TODO_PRIORITY_NONE;

    char *text_argv[argc - 1];
    int text_argc = 0;

    for(int i = 1; i < argc; ++i) {
        if(strcmp(argv[i], "--priority") == 0 || strcmp(argv[i], "-p") == 0) {
            if(priority_changed || i + 1 >= argc || parse_todo_priority(argv[i + 1], &new_priority) != R_OK) {
                log_error("--priority requires one of high, medium, low, none and may appear only once.\n");
                return R_ERROR;
            }
            priority_changed = true;
            i++;
            continue;
        }

        if(strcmp(argv[i], "--due") == 0 || strcmp(argv[i], "-d") == 0) {

            if(i + 1 >= argc) {
                log_error("%s requires a due date.\n", argv[i]);
                return R_ERROR;
            }

            const char *due_arg = argv[i + 1];

            if(strcmp(due_arg, "none") == 0) {
                new_due = 0;
            } else if(parse_date_arg(due_arg, &new_due) != R_OK) {
                return R_ERROR;
            }

            due_changed = true;

            log_debug("New due date detected: %s\n", due_arg);

            i++; // skip value
            continue;
        }

        text_argv[text_argc++] = argv[i];
    }

    /*
     * ID alone does not constitute a rewrite.
     */
    if(text_argc == 0 && !due_changed && !priority_changed) {
        log_error("Nothing to rewrite.\n");
        return R_ERROR;
    }

    log_debug("Rewriting todo %llu.\n", id);

    /*
     * Load todos.
     */
    struct todo_list todos;
    todo_list_init(&todos);

    if(read_todos(g_config.todo_filename, &todos) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    /*
     * Find target.
     */
    struct todo *item = todo_list_find_by_id(&todos, id);

    if(item == nullptr) {
        log_error("Todo %llu not found.\n", id);

        todo_list_free(&todos);
        return R_ERROR;
    }

    /*
     * Preserve old values for logging.
     */
    char old_text[sizeof(item->text)];

    if(strcpy_s(old_text, sizeof(old_text), item->text) != 0) {
        log_critical("Failed to preserve old todo text.\n");

        todo_list_free(&todos);
        return R_ERROR;
    }

    time_t old_due = item->due;
    if(priority_changed) {
        item->priority = new_priority;
    }

    /*
     * Update text, if provided.
     */
    if(text_argc > 0) {
        if(build_text_from_args(text_argc, text_argv, item->text, sizeof(item->text)) != R_OK) {
            todo_list_free(&todos);
            return R_ERROR;
        }

        log_debug("Rewriting todo %llu text: '%s' -> '%s'\n", id, old_text, item->text);
    }

    /*
     * Update due date, if requested.
     */
    if(due_changed) {
        item->due = new_due;

        if(new_due == 0) {
            log_debug("Removing due date from todo %llu.\n", id);
        } else {
            char due_date[11];

            if(format_date(new_due, due_date, sizeof(due_date)) != R_OK) {
                todo_list_free(&todos);
                return R_ERROR;
            }

            log_debug("Setting due date of todo %llu to %s.\n", id, due_date);
        }
    }

    /*
     * Preserve file metadata.
     */
    struct todo_metadata md;

    if(read_todo_metadata(g_config.todo_filename, &md) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    /*
     * Save modified list.
     */
    if(write_todo_list(g_config.todo_filename, &todos, &md) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    /*
     * Success output depending on what changed.
     */
    if(priority_changed) {
        log_success("Updated todo %llu priority to %s.\n", id, todo_priority_string(new_priority));
    } else if(text_argc > 0 && due_changed) {
        log_success("Updated todo %llu text and due date.\n", id);
    } else if(text_argc > 0) {
        log_success("Rewrote todo %llu: \"", id);
        markdown_print(stdout, old_text, COLOR_STYLE_SUCCESS);
        printf("\" -> \"");
        markdown_print(stdout, item->text, COLOR_STYLE_SUCCESS);
        printf("\"%s\n", color_style_sequence(COLOR_STYLE_RESET));
    } else if(new_due == 0) {
        log_success("Removed due date from todo %llu.\n", id);
    } else {
        char due_date[11];

        if(format_date(new_due, due_date, sizeof(due_date)) != R_OK) {
            todo_list_free(&todos);
            return R_ERROR;
        }

        log_success("Set due date of todo %llu to %s.\n", id, due_date);
    }

    (void)old_due; // useful later if you want old -> new due logging

    todo_list_free(&todos);

    return R_OK;
}

static int command_todo_remove(int argc, char *argv[]) {
    if(argc < 1) {
        log_error("You must specify a todo ID to remove.\n");
        return R_ERROR;
    }

    unsigned long long id;

    if(parse_todo_id(argv[0], &id) != R_OK) {
        return R_ERROR;
    }

    struct todo_list todos;
    todo_list_init(&todos);

    if(read_todos(g_config.todo_filename, &todos) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    struct todo *item = todo_list_find_by_id(&todos, id);

    if(item == nullptr) {
        log_error("Todo %llu not found.\n", id);
        todo_list_free(&todos);
        return R_ERROR;
    }

    /*
     * Preserve the text before removing the item from the array.
     */
    char removed_text[sizeof(item->text)];

    if(strcpy_s(removed_text, sizeof(removed_text), item->text) != 0) {
        log_critical("Failed preserving todo text before removal.\n");
        todo_list_free(&todos);
        return R_ERROR;
    }

    if(todo_list_remove_by_id(&todos, id) != R_OK) {
        log_error("Failed removing todo %llu.\n", id);
        todo_list_free(&todos);
        return R_ERROR;
    }

    struct todo_metadata md;

    if(read_todo_metadata(g_config.todo_filename, &md) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    if(write_todo_list(g_config.todo_filename, &todos, &md) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    log_success("Removed todo %llu: \"", id);
    markdown_print(stdout, removed_text, COLOR_STYLE_SUCCESS);
    printf("\"%s\n", color_style_sequence(COLOR_STYLE_RESET));

    todo_list_free(&todos);

    return R_OK;
}

static int command_todo_prune(int argc, char *argv[]) {
    bool force = false;
    bool renumber = false;
    for(int i = 0; i < argc; ++i) {
        if(strcmp(argv[i], "--force") == 0) {
            force = true;
        } else if(strcmp(argv[i], "--renumber") == 0) {
            renumber = true;
        } else if(strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: %s todo prune [--force] [--renumber]\n", APP_NAME);
            return R_OK;
        } else {
            log_error("Unknown prune argument: %s\n", argv[i]);
            return R_ERROR;
        }
    }

    struct todo_list todos;
    todo_list_init(&todos);

    if(read_todos(g_config.todo_filename, &todos) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }

    /*
     * First count how many completed todos would be removed.
     */
    size_t prune_count = 0;
    size_t renumber_count = 0;
    unsigned long long next_id = 0;

    for(size_t i = 0; i < todos.count; ++i) {
        if(todos.items[i].status == DONE) {
            prune_count++;
        } else {
            if(renumber && todos.items[i].id != next_id) {
                renumber_count++;
            }
            next_id++;
        }
    }

    if(prune_count == 0 && !renumber) {
        log_info("No completed todos to prune.\n");
        todo_list_free(&todos);
        return R_OK;
    }

    /*
     * Do not modify anything unless explicitly confirmed.
     */
    if(!force) {
        log_warning("Prune would permanently remove %zu completed todo%s.\n", prune_count, prune_count == 1 ? "" : "s");

        if(renumber) {
            log_warning(
                "Prune would renumber %zu todo%s and set the next ID to %llu.\n",
                renumber_count,
                renumber_count == 1 ? "" : "s",
                next_id
            );
        }
        log_info("Run `%s todo prune --force%s` to continue.\n", APP_NAME, renumber ? " --renumber" : "");

        todo_list_free(&todos);
        return R_OK;
    }

    struct todo_metadata md;
    if(read_todo_metadata(g_config.todo_filename, &md) != R_OK) {
        todo_list_free(&todos);
        return R_ERROR;
    }
    if(prune_count == 0 && renumber_count == 0 && md.last_id == next_id) {
        log_info("No completed todos or ID changes to prune.\n");
        todo_list_free(&todos);
        return R_OK;
    }

    unsigned long long *old_ids = nullptr;
    if(renumber && todos.count > 0) {
        old_ids = calloc(todos.count, sizeof(*old_ids));
        if(old_ids == nullptr) {
            log_error("Failed allocating todo ID changes.\n");
            todo_list_free(&todos);
            return R_ERROR;
        }
    }

    /*
     * Compact the array in place.
     *
     * read_index walks over all existing items.
     * write_index points to the next item we want to keep.
     */
    size_t write_index = 0;

    for(size_t read_index = 0; read_index < todos.count; ++read_index) {

        if(todos.items[read_index].status == DONE) {
            continue;
        }

        if(write_index != read_index) {
            todos.items[write_index] = todos.items[read_index];
        }

        if(renumber) {
            old_ids[write_index] = todos.items[write_index].id;
            todos.items[write_index].id = (unsigned long long)write_index;
        }
        write_index++;
    }

    todos.count = write_index;

    if(renumber) {
        md.last_id = next_id;
    }

    if(write_todo_list(g_config.todo_filename, &todos, &md) != R_OK) {
        free(old_ids);
        todo_list_free(&todos);
        return R_ERROR;
    }

    log_success("Pruned %zu completed todo%s.\n", prune_count, prune_count == 1 ? "" : "s");
    if(renumber) {
        for(size_t i = 0; i < todos.count; ++i) {
            if(old_ids[i] != todos.items[i].id) {
                log_success("Renumbered todo %llu -> %llu.\n", old_ids[i], todos.items[i].id);
            }
        }
        log_success("Next todo ID: %llu.\n", md.last_id);
    }

    free(old_ids);
    todo_list_free(&todos);

    return R_OK;
}

int command_todo(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    log_error("Please specify a todo command. Refer to `todo help` if required.");

    return R_ERROR;
}

static int command_todo_help(int argc, char *argv[]);

static const struct command_definition todo_commands[] = {
    {"help", "", "Display help and info for the `todo` commands", command_todo_help, nullptr, 0, true},
    {"add",
     "[--topic <topic>] [-p <high|medium|low|none>] <text>",
     "Add a new todo",
     command_todo_add,
     nullptr,
     0,
     true},
    {"list", "", "List todos", command_todo_list, nullptr, 0, true},
    {"show", "<id>", "Show one todo", command_todo_show, nullptr, 0, true},
    {"start", "<id>", "Mark a todo as in progress", command_todo_start, nullptr, 0, true},
    {"done", "<id>", "Mark a todo as completed", command_todo_done, nullptr, 0, true},
    {"reopen", "<id>", "Reopen a todo", command_todo_reopen, nullptr, 0, true},
    {"cancel", "<id>", "Mark a todo as cancelled", command_todo_cancel, nullptr, 0, true},
    {"defer", "<id>", "Mark a todo as deferred", command_todo_defer, nullptr, 0, true},
    {"rewrite",
     "<id> [<new_text>] [--due <date>] [-p <high|medium|low|none>]",
     "Rewrite a todo",
     command_todo_rewrite,
     nullptr,
     0,
     true},
    {"remove", "<id>", "Remove a todo", command_todo_remove, nullptr, 0, true},
    {"prune",
     "[--force] [--renumber]",
     "Remove completed todos; optionally compact IDs",
     command_todo_prune,
     nullptr,
     0,
     true}
};

const struct command_definition *get_todo_commands(size_t *count) {
    if(count != nullptr) {
        *count = sizeof(todo_commands) / sizeof(todo_commands[0]);
    }

    return todo_commands;
}

int command_todo_help(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    size_t command_count = 0;
    const struct command_definition *commands = get_todo_commands(&command_count);

    return print_subcommand_help("todo", "allows you to manage your personal todo list.", commands, command_count);
}

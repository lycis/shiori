#include "cmd_shared.h"

#include <stdio.h>

#include "color.h"
#include "common.h"
#include "config.h"
#include "logging.h"
#include "note.h"
#include "platform.h"
#include "todo.h"
#include "todo_list.h"

void print_todo_priority_suffix(const struct todo *item) {
    if(item->priority != TODO_PRIORITY_NONE) {
        printf(" [%s]", todo_priority_string(item->priority));
    }
}

void print_todo_topic_suffix(const struct todo *item) {
    if(item->topic[0] == '\0') {
        return;
    }

    printf(" %s🪧 %s%s", color_style_sequence(COLOR_STYLE_TOPIC), item->topic, color_style_sequence(COLOR_STYLE_RESET));
}

bool is_heading(const char *line) {
    return line[0] == '#' && line[1] == ' ';
}

void write_item_to_file(int argc, char *argv[], FILE *file, const char *prefix) {
    fprintf(file, "%s", prefix);

    for(int i = 0; i < argc; ++i) {
        fprintf(file, "%s", argv[i]);

        if(i != argc - 1) {
            fprintf(file, " ");
        }
    }

    fprintf(file, "\n");
}

bool heading_matches(const char *line, const char *heading) {
    size_t len = strlen(heading);

    return strncmp(line, heading, len) == 0 && (line[len] == '\n' || line[len] == '\r' || line[len] == '\0');
}

int get_base_dir_filepath(const char *filename, char *buffer, size_t bufferSize) {
    int written = snprintf(buffer, bufferSize, "%s%s%s", g_config.base_dir, get_path_separator(), filename);
    if(written < 0 || written >= (int)bufferSize) {
        log_error("File path too long.\n");
        return R_ERROR;
    }
    return R_OK;
}

FILE *open_base_dir_file(const char *filename, const char *mode) {
    char file_path[DEFAULT_BUFFER_SIZE];
    if(get_base_dir_filepath(filename, file_path, sizeof(file_path)) != R_OK) {
        return nullptr;
    }

    if(create_file_if_not_exists(file_path) != R_OK) {
        return nullptr;
    }

    FILE *source = nullptr;

    int err = file_open_utf8(&source, file_path, mode);
    if(err != 0 || source == nullptr) {
        log_error("Failed opening %s.\n", filename);
        return nullptr;
    }

    return source;
}

FILE *open_notes_file(const char *mode) {
    return open_base_dir_file(g_config.notes_filename, mode);
}

int add_markdown_item(int argc, char *argv[], const char *filename, const char *prefix, const char *heading) {
    log_debug("Writing markdown item (c=%d)\n", argc);
    FILE *source = open_base_dir_file(filename, "r");
    if(source == nullptr) {
        log_critical("failed to open base dir file %s\n", filename);
        return R_ERROR;
    }

    /*
     * No heading means that we don't need to insert anything
     * into the middle of the file. We can simply append.
     */
    if(heading == nullptr) {
        fclose(source);
        FILE *file = open_base_dir_file(filename, "a");
        write_item_to_file(argc, argv, file, prefix);
        fclose(file);
        return R_OK;
    }

    /*
     * With a heading we need to potentially insert into an
     * existing block, so use the temp-file strategy.
     */
    char file_path[DEFAULT_BUFFER_SIZE];
    if(get_base_dir_filepath(filename, file_path, sizeof(file_path)) != R_OK) {
        fclose(source);
        return R_ERROR;
    }

    char temp_path[DEFAULT_BUFFER_SIZE];
    int written = snprintf(temp_path, sizeof(temp_path), "%s.tmp", filename);
    if(written < 0 || written >= (int)sizeof(temp_path)) {
        log_error("Temporary file path too long.\n");
        fclose(source);
        return R_ERROR;
    }

    FILE *temp = open_base_dir_file(temp_path, "w");
    if(temp == nullptr) {
        log_error("Failed opening temporary file.\n");
        fclose(source);
        return R_ERROR;
    }

    bool found_heading = false;
    bool item_written = false;

    char line[DEFAULT_BUFFER_SIZE];

    while(fgets(line, sizeof(line), source) != nullptr) {
        if(!found_heading) {
            if(heading_matches(line, heading)) {
                log_debug("Found heading: %s\n", heading);
                found_heading = true;
            }
        } else if(!item_written && is_heading(line)) {
            write_item_to_file(argc, argv, temp, prefix);
            item_written = true;
        }

        fputs(line, temp);
    }

    if(found_heading && !item_written) {
        write_item_to_file(argc, argv, temp, prefix);
    }

    if(!found_heading) {
        fprintf(temp, "\n%s\n", heading);
        write_item_to_file(argc, argv, temp, prefix);
    }

    fclose(source);
    fclose(temp);

    /*
     * Replace the original safely.
     */

    char backup_path[DEFAULT_BUFFER_SIZE];

    written = snprintf(backup_path, sizeof(backup_path), "%s.bak", file_path);

    if(written < 0 || written >= (int)sizeof(backup_path)) {
        log_error("Backup file path too long.\n");
        return R_ERROR;
    }

    if(file_access_utf8(backup_path, F_OK) == 0) {
        if(file_remove_utf8(backup_path) != 0) {
            log_error("Could not remove previous backup: %s\n", backup_path);
            return R_ERROR;
        }
    }

    if(file_rename_utf8(file_path, backup_path) != 0) {
        log_error("Failed to create backup of %s.\n", filename);
        return R_ERROR;
    }

    char temp_path_base_dir[DEFAULT_BUFFER_SIZE];
    if(get_base_dir_filepath(temp_path, temp_path_base_dir, sizeof(temp_path_base_dir)) != R_OK) {
        log_critical("Error when creating temp restore path.\n");
        return R_ERROR;
    }

    if(file_rename_utf8(temp_path_base_dir, file_path) != 0) {
        log_error("Failed replacing %s.\n", filename);

        if(file_rename_utf8(backup_path, file_path) != 0) {
            log_critical("Failed restoring %s from backup.\n", filename);
        }

        return R_ERROR;
    }

    if(strcmp(filename, g_config.notes_filename) != 0 && file_remove_utf8(backup_path) != 0) {
        log_warning("Failed to remove backup: %s\n", backup_path);
    }

    return R_OK;
}

static int create_todo_from_markdown(const char *markdown, struct todo *item) {
    if(strncmp(markdown, "* [", 3) != 0) {
        log_error("Invalid markdown line passed.\n");
        return R_ERROR;
    }

    markdown += 3;

    if(markdown[0] == ' ') {
        item->status = OPEN;
    } else if(markdown[0] == 'X' || markdown[0] == 'x') {
        item->status = DONE;
    } else if(markdown[0] == '/') {
        item->status = IN_PROGRESS;
    } else if(markdown[0] == '-') {
        item->status = CANCELLED;
    } else if(markdown[0] == '>') {
        item->status = DEFERRED;
    } else {
        log_error("Invalid TODO status '%c'.\n", markdown[0]);
        return R_ERROR;
    }

    if(markdown[1] != ']') {
        log_error("Malformed TODO checkbox.\n");
        return R_ERROR;
    }

    markdown += 2;

    if(markdown[0] == ' ') {
        markdown++;
    }

    const char *id_tag = strstr(markdown, "#shiori/id/");
    const char *created_tag = strstr(markdown, "#shiori/created/");
    const char *due_tag = strstr(markdown, "#shiori/due/");
    const char *topic_tag = strstr(markdown, "#shiori/topic/");

    if(id_tag == nullptr || created_tag == nullptr) {
        log_error("Missing TODO metadata (id or creation date).\n");
        return R_ERROR;
    }

    if(created_tag < id_tag) {
        log_error("Invalid TODO metadata order (creation before id).\n");
        return R_ERROR;
    }

    /*
     * Extract visible todo text.
     */
    size_t text_len = (size_t)(id_tag - markdown);

    while(text_len > 0 && isspace((unsigned char)markdown[text_len - 1])) {
        text_len--;
    }

    if(text_len >= sizeof(item->text)) {
        log_error("TODO text is too long.\n");
        return R_ERROR;
    }

    memcpy(item->text, markdown, text_len);
    item->text[text_len] = '\0';

    /*
     * ID
     */
    const char *id_value = id_tag + strlen("#shiori/id/");

    char *id_end = nullptr;

    item->id = strtoull(id_value, &id_end, 10);

    if(id_end == id_value) {
        log_error("Invalid TODO ID.\n");
        return R_ERROR;
    }

    if(*id_end != '\0' && !isspace((unsigned char)*id_end)) {
        log_error("Invalid TODO ID.\n");
        return R_ERROR;
    }

    /*
     * Creation date
     */
    const char *created_value = created_tag + strlen("#shiori/created/");

    char created_date[11];

    if(strlen(created_value) < 10) {
        log_error("Invalid TODO creation date.\n");
        return R_ERROR;
    }

    memcpy(created_date, created_value, 10);

    created_date[10] = '\0';

    if(parse_date_arg(created_date, &item->created) != R_OK) {
        log_error("Invalid TODO creation date '%s'.\n", created_date);
        return R_ERROR;
    }

    /*
     * Due date is optional.
     */
    item->due = 0;
    item->topic[0] = '\0';

    if(due_tag != nullptr) {
        const char *due_value = due_tag + strlen("#shiori/due/");

        char due_date[11];

        if(strlen(due_value) < 10) {
            log_error("Invalid TODO due date.\n");
            return R_ERROR;
        }

        memcpy(due_date, due_value, 10);

        due_date[10] = '\0';

        if(parse_date_arg(due_date, &item->due) != R_OK) {
            log_error("Invalid TODO due date '%s'.\n", due_date);
            return R_ERROR;
        }
    }

    if(topic_tag != nullptr) {
        const char *topic_value = topic_tag + strlen("#shiori/topic/");
        size_t topic_length = 0;
        while(topic_value[topic_length] != '\0' && !isspace((unsigned char)topic_value[topic_length])) {
            topic_length++;
        }

        if(decode_topic(topic_value, topic_length, item->topic, sizeof(item->topic)) != R_OK) {
            log_error("Invalid encoded TODO topic.\n");
            return R_ERROR;
        }
    }

    item->started = 0;
    item->completed = 0;
    bool lifecycle_seen[2] = {false, false};
    item->priority = TODO_PRIORITY_NONE;
    bool priority_seen = false;
    const char *token = id_tag;
    const char *prefix = "#shiori/priority/";
    while(*token != '\0') {
        while(isspace((unsigned char)*token)) {
            token++;
        }
        size_t length = strcspn(token, " \t\r\n");
        if(strncmp(token, prefix, strlen(prefix)) == 0) {
            char value[16];
            size_t value_length = length - strlen(prefix);
            if(priority_seen || value_length >= sizeof(value)) {
                log_error("Invalid or duplicate TODO priority metadata.\n");
                return R_ERROR;
            }
            memcpy(value, token + strlen(prefix), value_length);
            value[value_length] = '\0';
            if(parse_todo_priority(value, &item->priority) != R_OK) {
                log_error("Invalid TODO priority '%s'.\n", value);
                return R_ERROR;
            }
            priority_seen = true;
        }
        const char *lifecycle_prefixes[] = {"#shiori/started/", "#shiori/completed/"};
        time_t *lifecycle_dates[] = {&item->started, &item->completed};
        for(size_t i = 0; i < 2; ++i) {
            size_t prefix_length = strlen(lifecycle_prefixes[i]);
            if(strncmp(token, lifecycle_prefixes[i], prefix_length) == 0) {
                char date[11];
                if(lifecycle_seen[i] || length != prefix_length + 10) {
                    log_error("Invalid or duplicate TODO lifecycle date.\n");
                    return R_ERROR;
                }
                memcpy(date, token + prefix_length, 10);
                date[10] = '\0';
                if(parse_date_arg(date, lifecycle_dates[i]) != R_OK) {
                    log_error("Invalid TODO lifecycle date '%s'.\n", date);
                    return R_ERROR;
                }
                lifecycle_seen[i] = true;
            }
        }
        token += length;
    }
    if(item->completed != 0 &&
       (item->status != DONE || (item->started != 0 && compare_dates(item->completed, item->started) < 0))) {
        log_error("Invalid TODO lifecycle dates: completion requires DONE and cannot precede start.\n");
        return R_ERROR;
    }
    return R_OK;
}

int read_todos(const char *filename, struct todo_list *list) {
    FILE *file = open_base_dir_file(filename, "r");
    if(file == nullptr) {
        log_error("Failed opening %s.\n", filename);
        return R_ERROR;
    }

    char line[DEFAULT_BUFFER_SIZE];
    unsigned int lnr = 0;
    bool in_metadata = false;
    bool metadata_skipped = false;
    while(fgets(line, sizeof(line), file) != nullptr) {
        lnr++;

        // skip meta data section
        if(strcmp(trim(line), "---") == 0) {
            if(metadata_skipped) {
                log_critical("Corrupted TODOS.md (line %d): Invalid ---\n", lnr);
                fclose(file);
                return R_ERROR;
            }
            if(in_metadata) {
                in_metadata = false;
                metadata_skipped = true;
            } else {
                in_metadata = true;
            }

            continue;
        }

        if(in_metadata) {
            continue;
        }
        if(strlen(trim(line)) == 0) {
            continue;
        }

        // now we are in the real todo data :)
        if(strncmp(line, "* [", 3) != 0) {
            log_critical("Corrupted TODOS.md (line %d): Invalid TODO item format\n", lnr);
            fclose(file);
            return R_ERROR;
        }

        struct todo current_item;
        if(create_todo_from_markdown(line, &current_item) != R_OK) {
            fclose(file);
            log_critical("Corrupted TODOS.md (line %d): See above.\n", lnr);
            return R_ERROR;
        }

        if(todo_list_add(list, &current_item) != R_OK) {
            fclose(file);
            return R_ERROR;
        }
    }

    fclose(file);
    return R_OK;
}

static bool is_leap_year(int year) {
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static int days_in_month(int year, int month) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    static_assert(sizeof(days) / sizeof(days[0]) == 12);

    if(month == 2 && is_leap_year(year)) {
        return 29;
    }

    return days[month - 1];
}

static bool parse_absolute_date(const char *value, struct tm *parsed) {
    if(strlen(value) != 10 || value[4] != '-' || value[7] != '-') {
        return false;
    }

    for(int i = 0; i < 10; ++i) {
        if(i == 4 || i == 7) {
            continue;
        }

        if(value[i] < '0' || value[i] > '9') {
            return false;
        }
    }

    int year = (value[0] - '0') * 1000 + (value[1] - '0') * 100 + (value[2] - '0') * 10 + (value[3] - '0');
    int month = (value[5] - '0') * 10 + (value[6] - '0');
    int day = (value[8] - '0') * 10 + (value[9] - '0');

    if(month < 1 || month > 12 || day < 1 || day > days_in_month(year, month)) {
        return false;
    }

    *parsed = (struct tm){};
    parsed->tm_year = year - 1900;
    parsed->tm_mon = month - 1;
    parsed->tm_mday = day;
    parsed->tm_hour = 12;
    parsed->tm_isdst = -1;

    return true;
}

int parse_date_arg(const char *value, time_t *result) {
    time_t now = time(nullptr);

    struct tm date;

    if(localtime_s(&date, &now) != 0) {
        log_error("Failed getting local date.\n");
        return R_ERROR;
    }

    // Normalize to noon so date arithmetic is less likely to stumble over DST boundaries.
    date.tm_hour = 12;
    date.tm_min = 0;
    date.tm_sec = 0;
    date.tm_isdst = -1;

    if(strcmp(value, "today") == 0) {
        *result = mktime(&date);
    } else if(strcmp(value, "yesterday") == 0) {
        date.tm_mday -= 1;
        *result = mktime(&date);
    } else if(strcmp(value, "tomorrow") == 0) {
        date.tm_mday += 1;
        *result = mktime(&date);
    } else {
        struct tm parsed;

        if(!parse_absolute_date(value, &parsed)) {
            log_error("Invalid date '%s'. Use YYYY-MM-DD, today, yesterday or tomorrow.\n", value);
            return R_ERROR;
        }

        *result = mktime(&parsed);
    }

    if(*result == (time_t)-1) {
        log_error("Failed converting date '%s'.\n", value);
        return R_ERROR;
    }

    return R_OK;
}

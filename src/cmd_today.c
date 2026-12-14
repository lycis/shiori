#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cli.h"
#include "cmd_shared.h"
#include "color.h"
#include "common.h"
#include "config.h"
#include "logging.h"
#include "markdown.h"
#include "note.h"
#include "todo.h"
#include "todo_list.h"

static int build_dashboard_heading(char *buffer, size_t size, time_t *date) {
    struct tm local_time;
    if(localtime_s(&local_time, date) != 0) {
        log_error("Failed to get local time.");
        return R_ERROR;
    }

    char date_str[50];
    if(strftime(date_str, sizeof(date_str), "%A, %Y-%m-%d", &local_time) == 0) {
        log_critical("Failed to format local date.");
        return R_ERROR;
    }

    int written = snprintf(buffer, size, "📅 %s", date_str);
    if(written < 0 || written >= (int)size) {
        log_critical("Daily heading buffer too small.");
        return R_ERROR;
    }

    return R_OK;
}

static int print_todo_due_suffix(const struct todo *item) {
    if(item->due == 0) {
        return R_OK;
    }

    char due_date[11];
    if(format_date(item->due, due_date, sizeof(due_date)) != R_OK) {
        return R_ERROR;
    }

    printf(
        "  %s📅 %s%s",
        color_style_sequence(COLOR_STYLE_DUE_DATE),
        due_date,
        color_style_sequence(COLOR_STYLE_RESET)
    );

    return R_OK;
}

static void free_dashboard_todo_lists(
    struct todo_list *all,
    struct todo_list *overdue,
    struct todo_list *today,
    struct todo_list *deferred,
    struct todo_list *in_progress,
    struct todo_list *open
) {
    todo_list_free(overdue);
    todo_list_free(today);
    todo_list_free(deferred);
    todo_list_free(in_progress);
    todo_list_free(open);
    todo_list_free(all);
}

int command_today(int argc, char *argv[]) {
    if(has_switch(argc, argv, "--help", false) || has_switch(argc, argv, "-h", false)) {

        printf(
            "Usage:\n"
            "  %s today [options]\n"
            "\n"
            "Shows a daily dashboard with notes and active todos.\n"
            "\n"
            "Options:\n"
            "  %-20s Show the dashboard for a specific date\n"
            "  %-20s Show this help\n"
            "\n"
            "Examples:\n"
            "  %s today\n"
            "  %s today --date 2026-08-12\n"
            "  %s today --date yesterday\n",
            APP_NAME,
            "--date YYYY-MM-DD|yesterday|tomorrow|today",
            "-h, --help",
            APP_NAME,
            APP_NAME,
            APP_NAME
        );

        return R_OK;
    }

    // get the selected day
    time_t selected_date = time(nullptr);

    for(int i = 0; i < argc; ++i) {
        if(strcmp(argv[i], "--date") == 0) {
            if(i + 1 >= argc) {
                log_error("--date requires a date in YYYY-MM-DD format.\n");
                return R_ERROR;
            }

            if(parse_date_arg(argv[i + 1], &selected_date) != R_OK) {
                return R_ERROR;
            }

            i++;
        }
    }

    struct tm local_time;
    char date_str[11];

    if(localtime_s(&local_time, &selected_date) == 0 &&
       strftime(date_str, sizeof(date_str), "%Y-%m-%d", &local_time) > 0) {
        log_debug("Creating daily dashboard for %s.\n", date_str);
    } else {
        log_debug("Creating daily dashboard.\n");
    }

    // Heading
    char heading[DEFAULT_BUFFER_SIZE];
    if(build_dashboard_heading(heading, sizeof(heading), &selected_date) != R_OK) {
        return R_ERROR;
    }

    printf(
        "%s%s%s%s\n",
        color_style_sequence(COLOR_STYLE_BOLD),
        color_style_sequence(COLOR_STYLE_HEADING),
        heading,
        color_style_sequence(COLOR_STYLE_RESET)
    );
    print_divider(60);
    printf("\n");

    // Today's notes
    printf(
        "  %s%s%s%s\n",
        color_style_sequence(COLOR_STYLE_BOLD),
        color_style_sequence(COLOR_STYLE_NOTES),
        "🗒️ Notes",
        color_style_sequence(COLOR_STYLE_RESET)
    );
    struct note_list note_list;
    note_list_init(&note_list);
    if(read_notes_for_date(g_config.notes_filename, selected_date, &note_list) != R_OK) {
        note_list_free(&note_list);
        return R_ERROR;
    }

    for(size_t i = 0; i < note_list.count; ++i) {
        char topic[DEFAULT_BUFFER_SIZE];
        if(strlen(note_list.items[i].topic) > 0) {
            sprintf(
                topic,
                "%s 🏷️ %s%s",
                color_style_sequence(COLOR_STYLE_TOPIC),
                note_list.items[i].topic,
                color_style_sequence(COLOR_STYLE_RESET)
            );
        } else {
            sprintf(topic, "");
        }

        printf(
            "%s   %s %s",
            color_style_sequence(COLOR_STYLE_NOTE_ID),
            note_list.items[i].id,
            color_style_sequence(COLOR_STYLE_RESET)
        );
        markdown_print(stdout, note_list.items[i].text, COLOR_STYLE_RESET);
        printf("%s\n", topic);
    }

    note_list_free(&note_list);

    // get all todos for today
    struct todo_list todo_list;
    todo_list_init(&todo_list);
    if(read_todos(g_config.todo_filename, &todo_list) != R_OK) {
        todo_list_free(&todo_list);
        return R_ERROR;
    }

    // sort todos into in_progress and open buckets
    struct todo_list in_progress_todos;
    todo_list_init(&in_progress_todos);

    struct todo_list open_todos;
    todo_list_init(&open_todos);

    struct todo_list overdue_todos;
    todo_list_init(&overdue_todos);

    struct todo_list today_todos;
    todo_list_init(&today_todos);

    struct todo_list deferred_todos;
    todo_list_init(&deferred_todos);

    for(size_t i = 0; i < todo_list.count; ++i) {
        log_debug(
            "Found todo (%llu) with status %s.\n",
            todo_list.items[i].id,
            todo_status_string(todo_list.items[i].status)
        );

        struct todo *item = &todo_list.items[i];

        if(item->status == DONE || item->status == CANCELLED) {
            continue; // Terminal states are not part of the active dashboard.
        }

        if(item->status == DEFERRED) {
            if(todo_list_add(&deferred_todos, item) != R_OK) {
                log_error("Failed building today overview.\n");
                todo_list_free(&deferred_todos);
                todo_list_free(&overdue_todos);
                todo_list_free(&today_todos);
                todo_list_free(&in_progress_todos);
                todo_list_free(&open_todos);
                todo_list_free(&todo_list);
                return R_ERROR;
            }
            continue;
        }

        struct todo_list *target = nullptr;

        if(item->due != 0) {
            // we have a due date, so it could land in one of our due-buckets
            int due_cmp = compare_dates(item->due, selected_date);
            if(due_cmp < 0) {
                target = &overdue_todos;
            } else if(due_cmp == 0) {
                target = &today_todos;
            }
        }

        if(target == nullptr) {
            if(item->status == IN_PROGRESS) {
                target = &in_progress_todos;
            } else if(item->status == OPEN) {
                target = &open_todos;
            }
        }

        if(target != nullptr && todo_list_add(target, item) != R_OK) {
            log_error("Failed building today overview.\n");
            todo_list_free(&deferred_todos);
            todo_list_free(&overdue_todos);
            todo_list_free(&today_todos);
            todo_list_free(&in_progress_todos);
            todo_list_free(&open_todos);
            todo_list_free(&todo_list);
            return R_ERROR;
        }
    }

    printf("\n");

    // overdue tasks
    if(overdue_todos.count > 0) {
        printf(
            "  %s%s%s\n",
            color_style_sequence(COLOR_STYLE_ERROR),
            "⚠️ Overdue",
            color_style_sequence(COLOR_STYLE_RESET)
        );
        for(size_t i = 0; i < overdue_todos.count; ++i) {
            struct todo *item = &overdue_todos.items[i];
            printf(
                "    %s%s %4llu%s  ",
                color_style_sequence(COLOR_STYLE_ERROR),
                todo_status_simple_icon(item->status),
                item->id,
                color_style_sequence(COLOR_STYLE_RESET)
            );
            markdown_print(stdout, item->text, COLOR_STYLE_RESET);
            if(print_todo_due_suffix(item) != R_OK) {
                free_dashboard_todo_lists(
                    &todo_list,
                    &overdue_todos,
                    &today_todos,
                    &deferred_todos,
                    &in_progress_todos,
                    &open_todos
                );
                return R_ERROR;
            }
            print_todo_priority_suffix(item);
            print_todo_topic_suffix(item);
            printf("\n");
        }
        printf("\n");
    }
    todo_list_free(&overdue_todos);

    // today due tasks
    printf(
        "  %s%s%s\n",
        color_style_sequence(COLOR_STYLE_TODOS),
        "📅 Due Today",
        color_style_sequence(COLOR_STYLE_RESET)
    );
    if(today_todos.count > 0) {
        for(size_t i = 0; i < today_todos.count; ++i) {
            struct todo *item = &today_todos.items[i];
            printf(
                "    %s%s %4llu%s  ",
                color_style_sequence(COLOR_STYLE_TODOS),
                todo_status_simple_icon(item->status),
                item->id,
                color_style_sequence(COLOR_STYLE_RESET)
            );
            markdown_print(stdout, item->text, COLOR_STYLE_RESET);
            if(print_todo_due_suffix(item) != R_OK) {
                free_dashboard_todo_lists(
                    &todo_list,
                    &overdue_todos,
                    &today_todos,
                    &deferred_todos,
                    &in_progress_todos,
                    &open_todos
                );
                return R_ERROR;
            }
            print_todo_priority_suffix(item);
            print_todo_topic_suffix(item);
            printf("\n");
        }
    } else {
        printf(
            "%s    All clear 👍\n%s",
            color_style_sequence(COLOR_STYLE_SUCCESS),
            color_style_sequence(COLOR_STYLE_RESET)
        );
    }
    printf("\n");
    todo_list_free(&today_todos);

    // Deferred tasks are suspended and therefore do not appear as due or overdue.
    printf(
        "  %s%s%s%s\n",
        color_style_sequence(COLOR_STYLE_BOLD),
        color_style_sequence(COLOR_STYLE_INFO),
        "⏸️ Deferred",
        color_style_sequence(COLOR_STYLE_RESET)
    );
    for(size_t i = 0; i < deferred_todos.count; ++i) {
        struct todo *item = &deferred_todos.items[i];
        printf(
            "    %s» %4llu%s  ",
            color_style_sequence(COLOR_STYLE_INFO),
            item->id,
            color_style_sequence(COLOR_STYLE_RESET)
        );
        markdown_print(stdout, item->text, COLOR_STYLE_RESET);
        if(print_todo_due_suffix(item) != R_OK) {
            free_dashboard_todo_lists(
                &todo_list,
                &overdue_todos,
                &today_todos,
                &deferred_todos,
                &in_progress_todos,
                &open_todos
            );
            return R_ERROR;
        }
        print_todo_priority_suffix(item);
        print_todo_topic_suffix(item);
        printf("\n");
    }
    todo_list_free(&deferred_todos);
    printf("\n");

    // print active todos
    printf(
        "  %s%s%s%s\n",
        color_style_sequence(COLOR_STYLE_BOLD),
        color_style_sequence(COLOR_STYLE_WARNING),
        "🚧 In Progress",
        color_style_sequence(COLOR_STYLE_RESET)
    );
    for(size_t i = 0; i < in_progress_todos.count; ++i) {
        struct todo *item = &in_progress_todos.items[i];

        printf(
            "    %s› %4llu%s  ",
            color_style_sequence(COLOR_STYLE_BOLD),
            item->id,
            color_style_sequence(COLOR_STYLE_RESET)
        );
        markdown_print(stdout, item->text, COLOR_STYLE_RESET);
        if(print_todo_due_suffix(item) != R_OK) {
            free_dashboard_todo_lists(
                &todo_list,
                &overdue_todos,
                &today_todos,
                &deferred_todos,
                &in_progress_todos,
                &open_todos
            );
            return R_ERROR;
        }
        print_todo_priority_suffix(item);
        print_todo_topic_suffix(item);
        printf("\n");
    }
    todo_list_free(&in_progress_todos);
    printf("\n");

    // print open todos
    printf(
        "  %s%s%s%s\n",
        color_style_sequence(COLOR_STYLE_BOLD),
        color_style_sequence(COLOR_STYLE_OPEN),
        "📌 Open",
        color_style_sequence(COLOR_STYLE_RESET)
    );
    for(size_t i = 0; i < open_todos.count; ++i) {
        struct todo *item = &open_todos.items[i];

        printf(
            "    %s· %4llu%s  ",
            color_style_sequence(COLOR_STYLE_OPEN),
            item->id,
            color_style_sequence(COLOR_STYLE_RESET)
        );
        markdown_print(stdout, item->text, COLOR_STYLE_RESET);
        if(print_todo_due_suffix(item) != R_OK) {
            free_dashboard_todo_lists(
                &todo_list,
                &overdue_todos,
                &today_todos,
                &deferred_todos,
                &in_progress_todos,
                &open_todos
            );
            return R_ERROR;
        }
        print_todo_priority_suffix(item);
        print_todo_topic_suffix(item);
        printf("\n");
    }
    todo_list_free(&open_todos);

    todo_list_free(&todo_list);

    printf("\n");
    print_divider(60);

    return R_OK;
}

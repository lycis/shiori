#include <stdio.h>
#include <string.h>

#include "cmd_shared.h"
#include "todo.h"

bool g_debug_enabled = false;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if(!(condition)) {                                                                                             \
            fprintf(stderr, "Failed at line %d\n", __LINE__);                                                          \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while(false)

int main(void) {
    time_t first, second, third;
    CHECK(parse_date_arg("2025-03-29", &first) == R_OK);
    CHECK(parse_date_arg("2025-03-30", &second) == R_OK);
    CHECK(parse_date_arg("2025-03-31", &third) == R_OK);
    for(int from = OPEN; from <= DEFERRED; ++from) {
        for(int to = OPEN; to <= DEFERRED; ++to) {
            struct todo item = {
                .status = (todo_status)from,
                .started = first,
                .completed = from == DONE ? second : 0,
                .created = first,
                .due = third
            };
            struct todo before = item;
            int result = transition_todo(&item, (todo_status)to, third);
            if(from == to) {
                CHECK(result == R_ERROR);
                CHECK(memcmp(&item, &before, sizeof(item)) == 0);
            } else {
                CHECK(result == R_OK);
                CHECK(item.status == (todo_status)to);
                CHECK(item.started == first);
                CHECK(item.completed == (to == DONE ? third : 0));
                CHECK(item.created == first && item.due == third);
            }
        }
    }
    struct todo item = {.status = OPEN};
    CHECK(transition_todo(&item, IN_PROGRESS, first) == R_OK);
    CHECK(item.started == first && item.completed == 0);
    CHECK(transition_todo(&item, DONE, second) == R_OK);
    CHECK(item.completed == second);
    CHECK(transition_todo(&item, OPEN, second) == R_OK);
    CHECK(item.started == first && item.completed == 0);
    CHECK(transition_todo(&item, IN_PROGRESS, third) == R_OK);
    CHECK(item.started == first);
    CHECK(transition_todo(&item, DONE, third) == R_OK);
    CHECK(item.completed == third);
    item = (struct todo){.status = OPEN};
    CHECK(transition_todo(&item, DONE, second) == R_OK);
    CHECK(item.started == 0 && item.completed == second);
    item = (struct todo){.status = OPEN, .started = third};
    struct todo before = item;
    CHECK(transition_todo(&item, DONE, first) == R_ERROR);
    CHECK(transition_todo(&item, DONE, 0) == R_ERROR);
    CHECK(transition_todo(&item, DONE, (time_t)-1) == R_ERROR);
    CHECK(transition_todo(&item, (todo_status)99, third) == R_ERROR);
    CHECK(transition_todo(nullptr, DONE, third) == R_ERROR);
    CHECK(memcmp(&item, &before, sizeof(item)) == 0);
    return 0;
}

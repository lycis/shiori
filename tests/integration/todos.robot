*** Settings ***
Resource         resources/shiori.resource
Test Setup       Prepare Todo Workspace
Test Teardown    Remove Isolated Test Workspace

*** Keywords ***
Prepare Todo Workspace
    Create Isolated Test Workspace
    Use Working Directory As Data Directory
    Write Shiori Config

*** Test Cases ***
Todo Can Move Through Lifecycle
    ${add}=    Run Shiori    todo    add    Ship release
    Shiori Should Succeed    ${add}
    Data File Should Contain    TODOS.md    last_id: 1
    Data File Should Contain    TODOS.md    * [ ] Ship release \#shiori/id/0

    ${start}=    Run Shiori    todo    start    0
    Shiori Should Succeed    ${start}
    Data File Should Contain    TODOS.md    * [/] Ship release

    ${done}=    Run Shiori    todo    done    0
    Shiori Should Succeed    ${done}
    Data File Should Contain    TODOS.md    * [x] Ship release

    ${reopen}=    Run Shiori    todo    reopen    0
    Shiori Should Succeed    ${reopen}
    Data File Should Contain    TODOS.md    * [ ] Ship release
    No Rewrite Artifacts Should Remain

Todo Can Be Cancelled And Deferred
    ${add}=    Run Shiori    todo    add    Flexible task
    Shiori Should Succeed    ${add}

    ${cancel}=    Run Shiori    todo    cancel    0
    Shiori Should Succeed    ${cancel}
    Data File Should Contain    TODOS.md    * [-] Flexible task
    ${show_cancelled}=    Run Shiori    todo    show    0
    Shiori Should Succeed    ${show_cancelled}
    Should Contain    ${show_cancelled.stdout}    Status: CANCELLED

    ${reopen}=    Run Shiori    todo    reopen    0
    Shiori Should Succeed    ${reopen}
    Data File Should Contain    TODOS.md    * [ ] Flexible task

    ${defer}=    Run Shiori    todo    defer    0
    Shiori Should Succeed    ${defer}
    Data File Should Contain    TODOS.md    * [>] Flexible task
    ${show_deferred}=    Run Shiori    todo    show    0
    Shiori Should Succeed    ${show_deferred}
    Should Contain    ${show_deferred.stdout}    Status: DEFERRED

    ${start}=    Run Shiori    todo    start    0
    Shiori Should Succeed    ${start}
    Data File Should Contain    TODOS.md    * [/] Flexible task
    No Rewrite Artifacts Should Remain

Rejected Todo Transition Leaves Storage Unchanged
    ${add}=    Run Shiori    todo    add    Already open
    Shiori Should Succeed    ${add}
    ${before}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8

    ${result}=    Run Shiori    todo    reopen    0
    Shiori Should Fail    ${result}
    Combined Output Should Contain    ${result}    already OPEN

    ${after}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
    Should Be Equal    ${after}    ${before}
    No Rewrite Artifacts Should Remain

Todo Topic Is Stored Displayed And Preserved
    ${add}=    Run Shiori    todo    add    --topic    Release Planning    Ship release
    Shiori Should Succeed    ${add}
    Data File Should Contain    TODOS.md    Ship release \#shiori/id/0
    Data File Should Contain    TODOS.md    \#shiori/topic/Release%20Planning

    ${show}=    Run Shiori    todo    show    0
    Shiori Should Succeed    ${show}
    Should Contain    ${show.stdout}    Topic: Release Planning

    ${list}=    Run Shiori    todo    list
    Shiori Should Succeed    ${list}
    Should Contain    ${list.stdout}    Ship release
    Should Contain    ${list.stdout}    🪧 Release Planning

    ${start}=    Run Shiori    todo    start    0
    Shiori Should Succeed    ${start}
    Data File Should Contain    TODOS.md    \#shiori/topic/Release%20Planning

    ${rewrite}=    Run Shiori    todo    rewrite    0    Ship final release
    Shiori Should Succeed    ${rewrite}
    Data File Should Contain    TODOS.md    \#shiori/topic/Release%20Planning

Todo Show Prints Complete Script Friendly Details
    ${today}=    Evaluate    str(datetime.date.today())    modules=datetime
    ${add}=    Run Shiori    todo    add    --due    2030-04-05    Ship release #work #urgent
    Shiori Should Succeed    ${add}
    ${start}=    Run Shiori    todo    start    0
    Shiori Should Succeed    ${start}

    ${show}=    Run Shiori    todo    show    0
    Shiori Should Succeed    ${show}
    Should Contain    ${show.stdout}    ID: 0
    Should Contain    ${show.stdout}    Status: IN PROGRESS
    Should Contain    ${show.stdout}    Text: Ship release #work #urgent
    Should Contain    ${show.stdout}    Created: ${today}
    Should Contain    ${show.stdout}    Due: 2030-04-05
    Should Contain    ${show.stdout}    Tags: work, urgent
    Should Contain    ${show.stdout}    🚧 Todo 0
    Should Contain    ${show.stdout}    🚦 Status:
    Should Contain    ${show.stdout}    📝 Text:
    Should Contain    ${show.stdout}    ⏰ Due:
    Should Contain    ${show.stdout}    🏷️ Tags:
    Output Should Not Contain ANSI Sequence    ${show.stdout}

Todo Show Prints None For Optional Details
    ${add}=    Run Shiori    todo    add    Untagged task
    Shiori Should Succeed    ${add}

    ${show}=    Run Shiori    todo    show    0
    Shiori Should Succeed    ${show}
    Should Contain    ${show.stdout}    Due: none
    Should Contain    ${show.stdout}    Tags: none

Invalid Todo Show Requests Leave Storage Unchanged
    ${add}=    Run Shiori    todo    add    Existing task
    Shiori Should Succeed    ${add}
    ${before}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8

    ${missing}=    Run Shiori    todo    show
    Shiori Should Fail    ${missing}
    Combined Output Should Contain    ${missing}    exactly one todo ID

    ${malformed}=    Run Shiori    todo    show    12x
    Shiori Should Fail    ${malformed}
    Combined Output Should Contain    ${malformed}    Invalid todo ID

    ${negative}=    Run Shiori    todo    show    -1
    Shiori Should Fail    ${negative}
    Combined Output Should Contain    ${negative}    Invalid todo ID

    ${unknown}=    Run Shiori    todo    show    999
    Shiori Should Fail    ${unknown}
    Combined Output Should Contain    ${unknown}    Todo 999 not found

    ${after}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
    Should Be Equal    ${after}    ${before}
    No Rewrite Artifacts Should Remain

Todo Due Date Can Be Rewritten And Removed
    ${add}=    Run Shiori    todo    add    --due    2030-04-05    Dated task
    Shiori Should Succeed    ${add}
    Data File Should Contain    TODOS.md    \#shiori/due/2030-04-05

    ${rewrite}=    Run Shiori    todo    rewrite    0    --due    2031-06-07    Renamed task
    Shiori Should Succeed    ${rewrite}
    Data File Should Contain    TODOS.md    Renamed task
    Data File Should Contain    TODOS.md    \#shiori/due/2031-06-07

    ${clear}=    Run Shiori    todo    rewrite    0    --due    none
    Shiori Should Succeed    ${clear}
    Data File Should Not Contain    TODOS.md    \#shiori/due/

Todo List Filters Status And Tags
    ${open}=    Run Shiori    todo    add    Open #work
    Shiori Should Succeed    ${open}
    ${done}=    Run Shiori    todo    add    Done #work #urgent
    Shiori Should Succeed    ${done}
    ${mark_done}=    Run Shiori    todo    done    1
    Shiori Should Succeed    ${mark_done}

    ${default}=    Run Shiori    todo    list
    Shiori Should Succeed    ${default}
    Should Contain        ${default.stdout}    Open #work
    Should Not Contain    ${default.stdout}    Done #work #urgent

    ${filtered}=    Run Shiori    todo    list    --done    --tag    work    --tag    urgent
    Shiori Should Succeed    ${filtered}
    Should Contain        ${filtered.stdout}    Done #work #urgent
    Should Not Contain    ${filtered.stdout}    Open #work

Todo List Filters Cancelled And Deferred Statuses
    ${open}=    Run Shiori    todo    add    Open task
    Shiori Should Succeed    ${open}
    ${cancelled}=    Run Shiori    todo    add    Cancelled task
    Shiori Should Succeed    ${cancelled}
    ${deferred}=    Run Shiori    todo    add    Deferred task
    Shiori Should Succeed    ${deferred}
    ${mark_cancelled}=    Run Shiori    todo    cancel    1
    Shiori Should Succeed    ${mark_cancelled}
    ${mark_deferred}=    Run Shiori    todo    defer    2
    Shiori Should Succeed    ${mark_deferred}

    ${default}=    Run Shiori    todo    list
    Shiori Should Succeed    ${default}
    Should Contain        ${default.stdout}    Open task
    Should Contain        ${default.stdout}    Deferred task
    Should Not Contain    ${default.stdout}    Cancelled task

    ${cancelled_only}=    Run Shiori    todo    list    --cancelled
    Shiori Should Succeed    ${cancelled_only}
    Should Contain        ${cancelled_only.stdout}    Cancelled task
    Should Not Contain    ${cancelled_only.stdout}    Deferred task

    ${deferred_only}=    Run Shiori    todo    list    --deferred
    Shiori Should Succeed    ${deferred_only}
    Should Contain        ${deferred_only.stdout}    Deferred task
    Should Not Contain    ${deferred_only.stdout}    Open task

    ${all}=    Run Shiori    todo    list    --all
    Shiori Should Succeed    ${all}
    Should Contain    ${all.stdout}    Open task
    Should Contain    ${all.stdout}    Cancelled task
    Should Contain    ${all.stdout}    Deferred task

Todo Help And Completion Include New Status Commands
    ${help}=    Run Shiori    todo    help
    Shiori Should Succeed    ${help}
    Should Contain    ${help.stdout}    cancel
    Should Contain    ${help.stdout}    defer

    ${list_help}=    Run Shiori    todo    list    --help
    Shiori Should Succeed    ${list_help}
    Should Contain    ${list_help.stdout}    --cancelled
    Should Contain    ${list_help.stdout}    --deferred

    ${completion}=    Run Shiori    util    completion    powershell
    Shiori Should Succeed    ${completion}
    Should Contain    ${completion.stdout}    'cancel'
    Should Contain    ${completion.stdout}    'defer'

Todo List Filters Due Date With Calendar Boundaries
    ${today}=          Evaluate    datetime.date.today()    modules=datetime
    ${weekday}=        Evaluate    $today.weekday()
    ${monday}=         Evaluate    $today - datetime.timedelta(days=$weekday)    modules=datetime
    ${sunday}=         Evaluate    $monday + datetime.timedelta(days=6)    modules=datetime
    ${before_week}=    Evaluate    $monday - datetime.timedelta(days=1)    modules=datetime
    ${after_week}=     Evaluate    $sunday + datetime.timedelta(days=1)    modules=datetime
    ${today_text}=     Evaluate    str($today)
    ${monday_text}=    Evaluate    str($monday)
    ${sunday_text}=    Evaluate    str($sunday)
    ${before_text}=    Evaluate    str($before_week)
    ${after_text}=     Evaluate    str($after_week)

    ${result}=    Run Shiori    todo    add    --due    ${before_text}    Before week #work
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    add    --due    ${monday_text}    Monday boundary #work
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    add    --due    ${today_text}    Due today #work
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    add    --due    ${sunday_text}    Sunday boundary #work
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    add    --due    ${after_text}    After week #work
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    add    Unscheduled #work
    Shiori Should Succeed    ${result}

    ${today_result}=    Run Shiori    todo    list    --due-today
    Shiori Should Succeed    ${today_result}
    Should Contain        ${today_result.stdout}    Due today #work
    Should Not Contain    ${today_result.stdout}    Unscheduled #work

    ${overdue_result}=    Run Shiori    todo    list    --overdue
    Shiori Should Succeed    ${overdue_result}
    Should Contain        ${overdue_result.stdout}    Before week #work
    Should Not Contain    ${overdue_result.stdout}    Due today #work

    ${week_result}=    Run Shiori    todo    list    --due-this-week
    Shiori Should Succeed    ${week_result}
    Should Contain        ${week_result.stdout}    Monday boundary #work
    Should Contain        ${week_result.stdout}    Sunday boundary #work
    Should Not Contain    ${week_result.stdout}    Before week #work
    Should Not Contain    ${week_result.stdout}    After week #work

    ${none_result}=    Run Shiori    todo    list    --no-due-date
    Shiori Should Succeed    ${none_result}
    Should Contain        ${none_result.stdout}    Unscheduled #work
    Should Not Contain    ${none_result.stdout}    Due today #work

    ${conflicting}=    Run Shiori    todo    list    --overdue    --due-today
    Shiori Should Fail    ${conflicting}
    Combined Output Should Contain    ${conflicting}    Date filters are mutually exclusive

Todo Date Filters Compose With Status And Tags
    ${yesterday}=         Evaluate    str(datetime.date.today() - datetime.timedelta(days=1))    modules=datetime
    ${result}=    Run Shiori    todo    add    --due    ${yesterday}    Open overdue #work
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    add    --due    ${yesterday}    Done overdue #work #urgent
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    done    1
    Shiori Should Succeed    ${result}

    ${default}=    Run Shiori    todo    list    --overdue
    Shiori Should Succeed    ${default}
    Should Contain        ${default.stdout}    Open overdue #work
    Should Not Contain    ${default.stdout}    Done overdue #work #urgent

    ${combined}=    Run Shiori    todo    list    --done    --overdue    --tag    work    --tag    urgent
    Shiori Should Succeed    ${combined}
    Should Contain        ${combined.stdout}    Done overdue #work #urgent
    Should Not Contain    ${combined.stdout}    Open overdue #work

Prune Requires Force And Preserves Id Counter
    ${completed}=    Run Shiori    todo    add    Completed
    Shiori Should Succeed    ${completed}
    ${done}=    Run Shiori    todo    done    0
    Shiori Should Succeed    ${done}
    ${open}=    Run Shiori    todo    add    Still open
    Shiori Should Succeed    ${open}
    ${before}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8

    ${preview}=    Run Shiori    todo    prune
    Shiori Should Succeed    ${preview}
    ${unchanged}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
    Should Be Equal    ${unchanged}    ${before}

    ${prune}=    Run Shiori    todo    prune    --force
    Shiori Should Succeed    ${prune}
    Data File Should Not Contain    TODOS.md    Completed
    Data File Should Contain        TODOS.md    Still open
    Data File Should Contain        TODOS.md    last_id: 2

Prune Renumber Preserves Survivor Data And Storage Order
    ${before}=    Catenate    SEPARATOR=\n
    ...    ---
    ...    version: 1
    ...    last_id: 20
    ...    ---
    ...    ${EMPTY}
    ...    * [ ] Open #work \#shiori/id/8 \#shiori/created/2026-01-01 \#shiori/due/2026-12-01 \#shiori/topic/team%20work \#shiori/priority/high
    ...    * [x] Completed \#shiori/id/1 \#shiori/created/2026-01-02
    ...    * [/] Started \#shiori/id/4 \#shiori/created/2026-01-03
    ...    * [-] Cancelled \#shiori/id/0 \#shiori/created/2026-01-04
    ...    * [>] Deferred \#shiori/id/10 \#shiori/created/2026-01-05
    Create File    ${TEST_DATA}${/}TODOS.md    ${before}${\n}    encoding=UTF-8
    ${preview}=    Run Shiori    todo    prune    --renumber
    Shiori Should Succeed    ${preview}
    Combined Output Should Contain    ${preview}    todo prune --force --renumber
    Data File Should Equal    TODOS.md    ${before}${\n}

    ${prune}=    Run Shiori    todo    prune    --force    --renumber
    Shiori Should Succeed    ${prune}
    Combined Output Should Contain    ${prune}    Renumbered todo 8 -> 0
    Combined Output Should Contain    ${prune}    Renumbered todo 4 -> 1
    Combined Output Should Contain    ${prune}    Renumbered todo 0 -> 2
    Combined Output Should Contain    ${prune}    Renumbered todo 10 -> 3
    Data File Should Not Contain    TODOS.md    Completed
    ${expected}=    Catenate    SEPARATOR=\n
    ...    ---
    ...    version: 1
    ...    last_id: 4
    ...    ---
    ...    ${EMPTY}
    ...    * [ ] Open #work \#shiori/id/0 \#shiori/created/2026-01-01 \#shiori/due/2026-12-01 \#shiori/topic/team%20work \#shiori/priority/high
    ...    * [/] Started \#shiori/id/1 \#shiori/created/2026-01-03
    ...    * [-] Cancelled \#shiori/id/2 \#shiori/created/2026-01-04
    ...    * [>] Deferred \#shiori/id/3 \#shiori/created/2026-01-05
    Data File Should Equal    TODOS.md    ${expected}\n
    No Rewrite Artifacts Should Remain
    ${again}=    Run Shiori    todo    prune    --renumber    --force
    Shiori Should Succeed    ${again}
    Data File Should Equal    TODOS.md    ${expected}\n
    ${add}=    Run Shiori    todo    add    Next task
    Shiori Should Succeed    ${add}
    Data File Should Contain    TODOS.md    Next task \#shiori/id/4

Prune Renumber Compacts Holes Without Completed Todos
    ${add}=    Run Shiori    todo    add    Removed
    Shiori Should Succeed    ${add}
    ${add}=    Run Shiori    todo    add    Survivor
    Shiori Should Succeed    ${add}
    ${remove}=    Run Shiori    todo    remove    0
    Shiori Should Succeed    ${remove}
    ${before}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
    ${preview}=    Run Shiori    todo    prune    --renumber
    Shiori Should Succeed    ${preview}
    Data File Should Equal    TODOS.md    ${before}
    ${prune}=    Run Shiori    todo    prune    --renumber    --force
    Shiori Should Succeed    ${prune}
    Data File Should Contain    TODOS.md    Survivor \#shiori/id/0
    Data File Should Contain    TODOS.md    last_id: 1

Prune Renumber Resets Counter After All Todos Are Completed
    ${add}=    Run Shiori    todo    add    Completed
    Shiori Should Succeed    ${add}
    ${done}=    Run Shiori    todo    done    0
    Shiori Should Succeed    ${done}
    ${prune}=    Run Shiori    todo    prune    --force    --renumber
    Shiori Should Succeed    ${prune}
    Data File Should Not Contain    TODOS.md    Completed
    Data File Should Contain    TODOS.md    last_id: 0
    ${again}=    Run Shiori    todo    prune    --force    --renumber
    Shiori Should Succeed    ${again}
    ${add}=    Run Shiori    todo    add    Restarted
    Shiori Should Succeed    ${add}
    Data File Should Contain    TODOS.md    Restarted \#shiori/id/0

Prune Renumber Repairs Counter Without Changing Compact Ids
    ${before}=    Catenate    SEPARATOR=\n
    ...    ---
    ...    version: 1
    ...    last_id: 9
    ...    ---
    ...    ${EMPTY}
    ...    * [ ] Compact \#shiori/id/0 \#shiori/created/2026-01-01
    Create File    ${TEST_DATA}${/}TODOS.md    ${before}${\n}    encoding=UTF-8
    ${preview}=    Run Shiori    todo    prune    --renumber
    Shiori Should Succeed    ${preview}
    Data File Should Equal    TODOS.md    ${before}${\n}
    ${prune}=    Run Shiori    todo    prune    --force    --renumber
    Shiori Should Succeed    ${prune}
    Data File Should Contain    TODOS.md    last_id: 1
    Data File Should Contain    TODOS.md    Compact \#shiori/id/0
    ${output}=    Catenate    SEPARATOR=\n    ${prune.stdout}    ${prune.stderr}
    Should Not Contain    ${output}    Renumbered todo

Prune Renumber Does Not Report Changes When Saving Fails
    ${add}=    Run Shiori    todo    add    Completed
    Shiori Should Succeed    ${add}
    ${done}=    Run Shiori    todo    done    0
    Shiori Should Succeed    ${done}
    ${add}=    Run Shiori    todo    add    Survivor
    Shiori Should Succeed    ${add}
    ${before}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
    Create Directory    ${TEST_DATA}${/}TODOS.md.tmp
    ${prune}=    Run Shiori    todo    prune    --force    --renumber
    Shiori Should Fail    ${prune}
    Data File Should Equal    TODOS.md    ${before}
    ${output}=    Catenate    SEPARATOR=\n    ${prune.stdout}    ${prune.stderr}
    Should Not Contain    ${output}    Renumbered todo
    Should Not Contain    ${output}    Next todo ID:

Prune Preview Does Not Initialize Missing Metadata
    ${raw}=    Catenate    SEPARATOR=\n
    ...    * [x] Completed \#shiori/id/2 \#shiori/created/2026-01-01
    ...    * [ ] Survivor \#shiori/id/5 \#shiori/created/2026-01-02
    Create File    ${TEST_DATA}${/}TODOS.md    ${raw}${\n}    encoding=UTF-8
    ${preview}=    Run Shiori    todo    prune    --renumber
    Shiori Should Succeed    ${preview}
    Data File Should Equal    TODOS.md    ${raw}${\n}
    ${plain}=    Run Shiori    todo    prune
    Shiori Should Succeed    ${plain}
    Data File Should Equal    TODOS.md    ${raw}${\n}
    No Rewrite Artifacts Should Remain

Prune Preview Does Not Initialize Empty File
    Create File    ${TEST_DATA}${/}TODOS.md    ${EMPTY}    encoding=UTF-8
    ${preview}=    Run Shiori    todo    prune    --renumber
    Shiori Should Succeed    ${preview}
    Data File Should Equal    TODOS.md    ${EMPTY}
    ${plain}=    Run Shiori    todo    prune
    Shiori Should Succeed    ${plain}
    Data File Should Equal    TODOS.md    ${EMPTY}
    No Rewrite Artifacts Should Remain

Prune Rejects Unknown Arguments Without Changing Todos
    ${add}=    Run Shiori    todo    add    Keep
    Shiori Should Succeed    ${add}
    ${before}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
    ${invalid}=    Run Shiori    todo    prune    --force    --renumber    --unknown
    Shiori Should Fail    ${invalid}
    Data File Should Equal    TODOS.md    ${before}

Todo Mutations Honor Configured Base Directory
    Set Test Variable    ${TEST_DATA}    ${TEST_ROOT}${/}data
    Write Shiori Config
    ${add}=    Run Shiori    todo    add    Stored outside cwd
    Shiori Should Succeed    ${add}
    File Should Exist        ${TEST_DATA}${/}TODOS.md
    File Should Not Exist    ${TEST_CWD}${/}TODOS.md

    ${start}=    Run Shiori    todo    start    0
    Shiori Should Succeed    ${start}
    Data File Should Contain    TODOS.md    * [/] Stored outside cwd

    ${rewrite}=    Run Shiori    todo    rewrite    0    Rewritten outside cwd
    Shiori Should Succeed    ${rewrite}
    Data File Should Contain    TODOS.md    Rewritten outside cwd

    ${done}=    Run Shiori    todo    done    0
    Shiori Should Succeed    ${done}
    Data File Should Contain    TODOS.md    * [x] Rewritten outside cwd

    ${remove}=    Run Shiori    todo    remove    0
    Shiori Should Succeed    ${remove}
    Data File Should Not Contain    TODOS.md    Rewritten outside cwd
    File Should Not Exist    ${TEST_CWD}${/}TODOS.md
    No Rewrite Artifacts Should Remain

New Todo File Uses Current Format Version
    ${result}=    Run Shiori    todo    add    Versioned task
    Shiori Should Succeed    ${result}
    Data File Should Contain    TODOS.md    version: 1

Status Change For Missing Todo Fails
    ${seed}=    Run Shiori    todo    add    Existing task
    Shiori Should Succeed    ${seed}
    ${result}=    Run Shiori    todo    start    999
    Shiori Should Fail    ${result}

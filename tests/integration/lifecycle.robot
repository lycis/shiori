*** Settings ***
Resource         resources/shiori.resource
Test Setup       Prepare Lifecycle Workspace
Test Teardown    Remove Isolated Test Workspace

*** Keywords ***
Prepare Lifecycle Workspace
    Create Isolated Test Workspace
    Use Working Directory As Data Directory
    Write Shiori Config

Write Lifecycle Todo
    [Arguments]    ${mark}    ${metadata}=${EMPTY}
    ${content}=    Catenate    SEPARATOR=\n    ---    version: 1    last_id: 1    ---    * [${mark}] Existing \#shiori/id/0 \#shiori/created/2025-01-01 \#shiori/due/2030-01-01 ${metadata}
    Create File    ${TEST_DATA}${/}TODOS.md    ${content}${\n}    encoding=UTF-8

*** Test Cases ***
Lifecycle Dates Are Recorded And Survive Rewrites
    ${today}=    Evaluate    str(datetime.date.today())    modules=datetime
    ${result}=    Run Shiori    todo    add    --due    2030-01-01    Existing
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    show    0
    Should Contain    ${result.stdout}    Started: none
    Should Contain    ${result.stdout}    Completed: none
    FOR    ${command}    IN    start    done
        ${result}=    Run Shiori    todo    ${command}    0
        Shiori Should Succeed    ${result}
    END
    ${result}=    Run Shiori    todo    rewrite    0    Changed
    Shiori Should Succeed    ${result}
    Data File Should Contain    TODOS.md    \#shiori/started/${today}
    Data File Should Contain    TODOS.md    \#shiori/completed/${today}
    ${result}=    Run Shiori    todo    show    0
    Should Contain    ${result.stdout}    Started: ${today}
    Should Contain    ${result.stdout}    Completed: ${today}
    Should Contain    ${result.stdout}    Created: ${today}
    Should Contain    ${result.stdout}    Due: 2030-01-01
    ${result}=    Run Shiori    todo    list    --done
    Should Contain    ${result.stdout}    Started: ${today}
    Should Contain    ${result.stdout}    Completed: ${today}

Leaving Done Clears Completion And Preserves First Start
    ${today}=    Evaluate    str(datetime.date.today())    modules=datetime
    FOR    ${command}    IN    reopen    start    cancel    defer
        Write Lifecycle Todo    x    \#shiori/started/2025-02-01 \#shiori/completed/2025-03-01
        ${result}=    Run Shiori    todo    ${command}    0
        Shiori Should Succeed    ${result}
        ${result}=    Run Shiori    todo    show    0
        Should Contain    ${result.stdout}    Started: 2025-02-01
        Should Contain    ${result.stdout}    Completed: none
        ${result}=    Run Shiori    todo    done    0
        Shiori Should Succeed    ${result}
        Data File Should Contain    TODOS.md    \#shiori/completed/${today}
    END

Legacy Todos Remain Unknown Until A Transition
    FOR    ${mark}    IN    ${SPACE}    /    x    -    >
        Write Lifecycle Todo    ${mark}
        ${result}=    Run Shiori    todo    show    0
        Shiori Should Succeed    ${result}
        Should Contain    ${result.stdout}    Started: none
        Should Contain    ${result.stdout}    Completed: none
        ${result}=    Run Shiori    todo    rewrite    0    Changed
        Shiori Should Succeed    ${result}
    END
    Write Lifecycle Todo    ${SPACE}
    ${result}=    Run Shiori    todo    done    0
    Shiori Should Succeed    ${result}
    ${result}=    Run Shiori    todo    show    0
    Should Contain    ${result.stdout}    Started: none

Repeated Transitions And Explicit Dates Leave Storage Unchanged
    FOR    ${mark}    ${command}    IN    ${SPACE}    reopen    /    start    x    done    -    cancel    >    defer
        Write Lifecycle Todo    ${mark}
        ${before}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
        ${result}=    Run Shiori    todo    ${command}    0
        Shiori Should Fail    ${result}
        ${after}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
        Should Be Equal    ${before}    ${after}
    END
    FOR    ${command}    IN    start    done    reopen    cancel    defer
        ${result}=    Run Shiori    todo    ${command}    0    --date    2025-01-01
        Shiori Should Fail    ${result}
        ${after}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
        Should Be Equal    ${before}    ${after}
    END

Invalid Lifecycle Metadata Prevents Rewrites
    FOR    ${metadata}    IN
    ...    \#shiori/started/2025-02-30
    ...    \#shiori/started/2025-01-01-extra
    ...    \#shiori/started/today
    ...    \#shiori/started/
    ...    \#shiori/started/2025-01-01 \#shiori/started/2025-01-02
    ...    \#shiori/completed/2025-02-30
    ...    \#shiori/completed/2025-01-01-extra
    ...    \#shiori/completed/2025-01-01 \#shiori/completed/2025-01-02
    ...    \#shiori/started/2025-03-01 \#shiori/completed/2025-02-01
        Write Lifecycle Todo    x    ${metadata}
        ${before}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
        ${result}=    Run Shiori    todo    rewrite    0    Changed
        Shiori Should Fail    ${result}
        ${after}=    Get File    ${TEST_DATA}${/}TODOS.md    encoding=UTF-8
        Should Be Equal    ${before}    ${after}
        No Rewrite Artifacts Should Remain
    END
    FOR    ${mark}    IN    ${SPACE}    /    -    >
        Write Lifecycle Todo    ${mark}    \#shiori/completed/2025-01-01
        ${result}=    Run Shiori    todo    show    0
        Shiori Should Fail    ${result}
    END

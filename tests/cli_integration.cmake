function(run_cli_case case_name expected_result)
    execute_process(
        COMMAND "${SEARCH_ENGINE}" ${ARGN}
        WORKING_DIRECTORY "${CLI_TEST_DIR}"
        RESULT_VARIABLE actual_result
        OUTPUT_VARIABLE standard_output
        ERROR_VARIABLE standard_error
    )

    if(NOT actual_result EQUAL expected_result)
        message(FATAL_ERROR
            "${case_name}: expected exit code ${expected_result}, got ${actual_result}\n"
            "stdout:\n${standard_output}\n"
            "stderr:\n${standard_error}"
        )
    endif()

    set("${case_name}_stdout" "${standard_output}" PARENT_SCOPE)
    set("${case_name}_stderr" "${standard_error}" PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE "${CLI_TEST_DIR}")
file(MAKE_DIRECTORY "${CLI_TEST_DIR}/docs")
file(MAKE_DIRECTORY "${CLI_TEST_DIR}/docs/nested")
file(MAKE_DIRECTORY "${CLI_TEST_DIR}/external")
file(MAKE_DIRECTORY "${CLI_TEST_DIR}/escape-docs")
file(MAKE_DIRECTORY "${CLI_TEST_DIR}/replacement-docs")
file(WRITE "${CLI_TEST_DIR}/docs/cache.txt" "distributed cache systems\n")
file(WRITE "${CLI_TEST_DIR}/replacement-docs/replacement.txt" "replacementtoken database\n")

set(saved_index "${CLI_TEST_DIR}/search.mse")
set(invalid_index "${CLI_TEST_DIR}/invalid.mse")
set(invalid_output "${CLI_TEST_DIR}/external/not-an-index.mse")

run_cli_case(help 0 --help)
if(NOT help_stdout MATCHES "Usage:")
    message(FATAL_ERROR "help: expected usage text on stdout")
endif()

run_cli_case(invalid_top 2 --docs docs --query cache --top invalid)
if(NOT invalid_top_stderr MATCHES "Invalid value for --top")
    message(FATAL_ERROR "invalid_top: expected validation error on stderr")
endif()

run_cli_case(unknown_option 2 --unknown)
if(NOT unknown_option_stderr MATCHES "Unknown argument")
    message(FATAL_ERROR "unknown_option: expected unknown-argument error on stderr")
endif()

run_cli_case(
    missing_directory
    1
    --docs "${CMAKE_CURRENT_BINARY_DIR}/directory-that-does-not-exist"
    --query cache
)
if(NOT missing_directory_stderr MATCHES "does not exist")
    message(FATAL_ERROR "missing_directory: expected filesystem error on stderr")
endif()

run_cli_case(
    ordinary_ascii_output
    0
    --docs "${CLI_TEST_DIR}/docs"
    --query absenttoken
)
set(
    expected_ordinary_ascii_stdout
    "Mini Search Engine started\n\nLoaded documents 1\n\nNo results found\n"
)
if(NOT ordinary_ascii_output_stdout STREQUAL expected_ordinary_ascii_stdout)
    message(FATAL_ERROR
        "ordinary_ascii_output: ordinary output changed\n"
        "expected:\n${expected_ordinary_ascii_stdout}\n"
        "actual:\n${ordinary_ascii_output_stdout}"
    )
endif()
if(NOT ordinary_ascii_output_stderr STREQUAL "")
    message(FATAL_ERROR "ordinary_ascii_output: expected empty stderr")
endif()

run_cli_case(
    save_index
    0
    --docs "${CLI_TEST_DIR}/docs"
    --save-index "${saved_index}"
)
if(NOT EXISTS "${saved_index}")
    message(FATAL_ERROR "save_index: expected index file to be created")
endif()
if(NOT save_index_stdout MATCHES "Saved index to")
    message(FATAL_ERROR "save_index: expected save confirmation on stdout")
endif()
set(
    expected_save_index_stdout
    "Mini Search Engine started\n\nLoaded documents 1\n\nSaved index to \"${saved_index}\"\n\n"
)
if(NOT save_index_stdout STREQUAL expected_save_index_stdout)
    message(FATAL_ERROR "save_index: ordinary ASCII path rendering changed")
endif()

run_cli_case(
    load_index
    0
    --index "${saved_index}"
    --query cache
)
if(NOT load_index_stdout MATCHES "Loaded index")
    message(FATAL_ERROR "load_index: expected index load confirmation on stdout")
endif()
if(NOT load_index_stdout MATCHES "cache.txt")
    message(FATAL_ERROR "load_index: expected search result from persisted index")
endif()
string(
    CONCAT
    expected_load_index_stdout
    "Mini Search Engine started\n\nLoaded index ${saved_index}\n\n"
    "cache.txt 0.287682\ndistributed cache systems\n"
)
if(NOT load_index_stdout STREQUAL expected_load_index_stdout)
    message(FATAL_ERROR "load_index: ordinary ASCII result rendering changed")
endif()

string(ASCII 7 terminal_bell)
string(ASCII 27 terminal_escape)
set(visible_bell [=[\x07]=])
set(visible_escape [=[\x1B]=])

function(assert_no_raw_terminal_controls case_name)
    foreach(stream_name IN ITEMS stdout stderr)
        set(output_variable "${case_name}_${stream_name}")
        string(FIND "${${output_variable}}" "${terminal_escape}" raw_escape_position)
        string(FIND "${${output_variable}}" "${terminal_bell}" raw_bell_position)

        if(NOT raw_escape_position EQUAL -1 OR NOT raw_bell_position EQUAL -1)
            message(FATAL_ERROR
                "${case_name}: ${stream_name} contains a raw terminal control"
            )
        endif()
    endforeach()
endfunction()

set(malicious_filename "evil${terminal_escape}[31m.txt")
file(
    WRITE
    "${CLI_TEST_DIR}/escape-docs/${malicious_filename}"
    "cache ${terminal_escape}]0;owned${terminal_bell} content"
)

run_cli_case(
    malicious_document_output
    0
    --docs "${CLI_TEST_DIR}/escape-docs"
    --query cache
)
assert_no_raw_terminal_controls(malicious_document_output)
string(FIND "${malicious_document_output_stdout}" "${terminal_escape}" malicious_stdout_escape)
string(FIND "${malicious_document_output_stdout}" "${terminal_bell}" malicious_stdout_bell)
string(FIND "${malicious_document_output_stdout}" "${visible_escape}" visible_stdout_escape)
string(FIND "${malicious_document_output_stdout}" "${visible_bell}" visible_stdout_bell)
if(NOT malicious_stdout_escape EQUAL -1 OR NOT malicious_stdout_bell EQUAL -1)
    message(FATAL_ERROR "malicious_document_output: stdout contains a raw terminal control")
endif()
if(visible_stdout_escape EQUAL -1 OR visible_stdout_bell EQUAL -1)
    message(FATAL_ERROR "malicious_document_output: expected visible control escapes")
endif()

set(malicious_index "${CLI_TEST_DIR}/external/saved${terminal_escape}X.mse")
run_cli_case(
    malicious_save_path
    0
    --docs "${CLI_TEST_DIR}/escape-docs"
    --save-index "${malicious_index}"
)
assert_no_raw_terminal_controls(malicious_save_path)
if(NOT EXISTS "${malicious_index}")
    message(FATAL_ERROR "malicious_save_path: expected index file")
endif()
string(FIND "${malicious_save_path_stdout}" "${terminal_escape}" malicious_save_stdout_escape)
string(FIND "${malicious_save_path_stdout}" "${visible_escape}" visible_save_stdout_escape)
if(NOT malicious_save_stdout_escape EQUAL -1 OR visible_save_stdout_escape EQUAL -1)
    message(FATAL_ERROR "malicious_save_path: save path was not safely escaped")
endif()

run_cli_case(
    malicious_loaded_output
    0
    --index "${malicious_index}"
    --query cache
)
assert_no_raw_terminal_controls(malicious_loaded_output)
string(FIND "${malicious_loaded_output_stdout}" "${terminal_escape}" malicious_load_stdout_escape)
string(FIND "${malicious_loaded_output_stdout}" "${terminal_bell}" malicious_load_stdout_bell)
string(FIND "${malicious_loaded_output_stdout}" "${visible_escape}" visible_load_stdout_escape)
if(NOT malicious_load_stdout_escape EQUAL -1 OR NOT malicious_load_stdout_bell EQUAL -1)
    message(FATAL_ERROR "malicious_loaded_output: stdout contains a raw terminal control")
endif()
if(visible_load_stdout_escape EQUAL -1)
    message(FATAL_ERROR "malicious_loaded_output: expected escaped persisted output")
endif()

set(malicious_missing_path "${CLI_TEST_DIR}/missing${terminal_escape}X")
run_cli_case(
    malicious_path_error
    1
    --docs "${malicious_missing_path}"
    --query cache
)
assert_no_raw_terminal_controls(malicious_path_error)
string(FIND "${malicious_path_error_stderr}" "${terminal_escape}" malicious_path_stderr_escape)
string(FIND "${malicious_path_error_stderr}" "${visible_escape}" visible_path_stderr_escape)
if(NOT malicious_path_stderr_escape EQUAL -1 OR visible_path_stderr_escape EQUAL -1)
    message(FATAL_ERROR "malicious_path_error: stderr path was not safely escaped")
endif()

set(malicious_option "--unknown${terminal_escape}[2J")
run_cli_case(malicious_parse_error 2 "${malicious_option}")
assert_no_raw_terminal_controls(malicious_parse_error)
string(FIND "${malicious_parse_error_stderr}" "${terminal_escape}" malicious_parse_stderr_escape)
string(FIND "${malicious_parse_error_stderr}" "${visible_escape}" visible_parse_stderr_escape)
if(NOT malicious_parse_stderr_escape EQUAL -1 OR visible_parse_stderr_escape EQUAL -1)
    message(FATAL_ERROR "malicious_parse_error: stderr error was not safely escaped")
endif()

run_cli_case(
    text_index_output
    1
    --docs "${CLI_TEST_DIR}/docs"
    --save-index "${CLI_TEST_DIR}/external/search.txt"
)
if(NOT text_index_output_stderr MATCHES "must use the .mse extension")
    message(FATAL_ERROR "text_index_output: expected .mse extension error on stderr")
endif()
string(
    FIND
    "${text_index_output_stderr}"
    "${CLI_TEST_DIR}/external/search.txt"
    text_output_path_position
)
if(text_output_path_position EQUAL -1)
    message(FATAL_ERROR "text_index_output: expected rejected path on stderr")
endif()
if(EXISTS "${CLI_TEST_DIR}/external/search.txt")
    message(FATAL_ERROR "text_index_output: rejected output file was created")
endif()

run_cli_case(
    markdown_index_output
    1
    --docs "${CLI_TEST_DIR}/docs"
    --save-index "${CLI_TEST_DIR}/external/search.md"
)
if(NOT markdown_index_output_stderr MATCHES "must use the .mse extension")
    message(FATAL_ERROR "markdown_index_output: expected .mse extension error on stderr")
endif()
if(EXISTS "${CLI_TEST_DIR}/external/search.md")
    message(FATAL_ERROR "markdown_index_output: rejected output file was created")
endif()

run_cli_case(
    normalized_relative_external_output
    0
    --docs "./docs"
    --save-index "./external/../relative.mse"
)
if(NOT EXISTS "${CLI_TEST_DIR}/relative.mse")
    message(FATAL_ERROR
        "normalized_relative_external_output: expected normalized external index file"
    )
endif()
run_cli_case(
    load_normalized_relative_external_output
    0
    --index "./relative.mse"
    --query cache
)
if(NOT load_normalized_relative_external_output_stdout MATCHES "cache.txt")
    message(FATAL_ERROR
        "load_normalized_relative_external_output: expected persisted corpus search result"
    )
endif()

file(WRITE "${invalid_output}" "not-an-index")
run_cli_case(
    existing_non_index_output
    1
    --docs "${CLI_TEST_DIR}/docs"
    --save-index "${invalid_output}"
)
if(NOT existing_non_index_output_stderr MATCHES "not a valid index")
    message(FATAL_ERROR "existing_non_index_output: expected non-index replacement error")
endif()
string(
    FIND
    "${existing_non_index_output_stderr}"
    "${invalid_output}"
    invalid_output_path_position
)
if(invalid_output_path_position EQUAL -1)
    message(FATAL_ERROR "existing_non_index_output: expected rejected path on stderr")
endif()
file(READ "${invalid_output}" invalid_output_after)
if(NOT invalid_output_after STREQUAL "not-an-index")
    message(FATAL_ERROR "existing_non_index_output: existing file was modified")
endif()

run_cli_case(
    replace_valid_external_index
    0
    --docs "${CLI_TEST_DIR}/replacement-docs"
    --save-index "${saved_index}"
)
run_cli_case(
    load_replaced_index
    0
    --index "${saved_index}"
    --query replacementtoken
)
if(NOT load_replaced_index_stdout MATCHES "replacement.txt")
    message(FATAL_ERROR "load_replaced_index: expected replacement corpus search result")
endif()

file(WRITE "${invalid_index}" "NOTINDEX")
run_cli_case(
    invalid_index
    1
    --index "${invalid_index}"
    --query cache
)
if(NOT invalid_index_stderr MATCHES "Invalid index magic")
    message(FATAL_ERROR "invalid_index: expected format error on stderr")
endif()

run_cli_case(
    conflicting_sources
    2
    --docs "${CLI_TEST_DIR}/docs"
    --index "${saved_index}"
    --query cache
)
if(NOT conflicting_sources_stderr MATCHES "Exactly one of --docs or --index")
    message(FATAL_ERROR "conflicting_sources: expected mode validation error on stderr")
endif()

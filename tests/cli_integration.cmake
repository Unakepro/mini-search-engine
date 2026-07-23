function(run_cli_case case_name expected_result)
    execute_process(
        COMMAND "${SEARCH_ENGINE}" ${ARGN}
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
file(WRITE "${CLI_TEST_DIR}/docs/cache.txt" "distributed cache systems\n")

set(saved_index "${CLI_TEST_DIR}/search.mse")
set(invalid_index "${CLI_TEST_DIR}/invalid.mse")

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

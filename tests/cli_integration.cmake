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

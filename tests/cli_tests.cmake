# Exercise the actual executable through stdin/stdout, without a test framework.
if(NOT DEFINED CLI OR NOT DEFINED TEST_WORK_DIR)
    message(FATAL_ERROR "CLI and TEST_WORK_DIR must be supplied")
endif()
file(MAKE_DIRECTORY "${TEST_WORK_DIR}")

function(check_case name input expected_results expected_rejections expected_indexes)
    set(input_path "${TEST_WORK_DIR}/${name}.txt")
    file(WRITE "${input_path}" "${input}")
    execute_process(
        COMMAND "${CLI}"
        INPUT_FILE "${input_path}"
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        RESULT_VARIABLE result
        TIMEOUT 10
    )
    if(NOT "${result}" STREQUAL "0" OR NOT "${error}" STREQUAL "")
        message(FATAL_ERROR "${name}: exit=${result}, stderr=${error}")
    endif()

    # Compare the complete sequence of query results, independently of prompts.
    string(REGEX MATCHALL "Broj pojavljivanja: [0-9]+\nPozicije: \\[[0-9, ]*\\]" actual_results "${output}")
    if(NOT "${actual_results}" STREQUAL "${expected_results}")
        message(FATAL_ERROR "${name}: unexpected results.\nExpected: ${expected_results}\nOutput: ${output}")
    endif()
    string(REGEX MATCHALL "Obrazac mora sadrzavati barem jedan bajt[.]" rejections "${output}")
    list(LENGTH rejections rejection_count)
    if(NOT rejection_count EQUAL expected_rejections)
        message(FATAL_ERROR "${name}: wrong number of rejected empty patterns")
    endif()
    string(REGEX MATCHALL "Indeks je izgradjen[.]" indexes "${output}")
    list(LENGTH indexes index_count)
    if(NOT index_count EQUAL expected_indexes)
        message(FATAL_ERROR "${name}: index should be built exactly ${expected_indexes} times")
    endif()
    if(NOT output MATCHES "Kraj rada[.]\n$")
        message(FATAL_ERROR "${name}: missing clean EOF termination")
    endif()
endfunction()

check_case(banana "BANANA\nANA\nNA\nXYZ\n\nBANANA\n"
    "Broj pojavljivanja: 2\nPozicije: [1, 3];Broj pojavljivanja: 2\nPozicije: [2, 4];Broj pojavljivanja: 0\nPozicije: [];Broj pojavljivanja: 1\nPozicije: [0]" 1 1)
check_case(mujo "MUJOIFATA\nATA\n"
    "Broj pojavljivanja: 1\nPozicije: [6]" 0 1)
check_case(overlaps "AAAAA\nAAA\nAA\nAAAAAA\n"
    "Broj pojavljivanja: 3\nPozicije: [0, 1, 2];Broj pojavljivanja: 4\nPozicije: [0, 1, 2, 3];Broj pojavljivanja: 0\nPozicije: []" 0 1)
check_case(spaces "a a \n \na \n  \n"
    "Broj pojavljivanja: 2\nPozicije: [1, 3];Broj pojavljivanja: 2\nPozicije: [0, 2];Broj pojavljivanja: 0\nPozicije: []" 0 1)
check_case(empty_text "\nA\n\n \n"
    "Broj pojavljivanja: 0\nPozicije: [];Broj pojavljivanja: 0\nPozicije: []" 1 1)
check_case(eof_before_text "" "" 0 0)
check_case(eof_after_text "BANANA\n" "" 0 1)
check_case(no_final_newline "BANANA\nANA"
    "Broj pojavljivanja: 2\nPozicije: [1, 3]" 0 1)
check_case(utf8 "čšćđž č\nč\nšć\nČ\n \n"
    "Broj pojavljivanja: 2\nPozicije: [0, 11];Broj pojavljivanja: 1\nPozicije: [2];Broj pojavljivanja: 0\nPozicije: [];Broj pojavljivanja: 1\nPozicije: [10]" 0 1)
check_case(no_reserved_exit_word "exitexit\nexit\n"
    "Broj pojavljivanja: 2\nPozicije: [0, 4]" 0 1)

message(STATUS "Passed 10 CLI input/output scenarios")

file(MAKE_DIRECTORY "${TEST_WORK_DIR}")
set(document "${TEST_WORK_DIR}/primjer č & test.TXT")
# CMake writes platform line endings on Windows; explicit CRLF here would
# produce CR-CR-LF. Raw newline variants are covered by the C++ binary tests.
file(WRITE "${document}" "BANANA\nč\nANA\n")
file(WRITE "${TEST_WORK_DIR}/queries.txt" "ANA\nč\nXYZ\n")
execute_process(COMMAND "${CLI}" --file "${document}"
    INPUT_FILE "${TEST_WORK_DIR}/queries.txt"
    OUTPUT_VARIABLE output ERROR_VARIABLE error RESULT_VARIABLE result TIMEOUT 10)
if(NOT result EQUAL 0 OR NOT error STREQUAL "" OR
   NOT output MATCHES "Pozicije: \\[1, 3, 10\\]" OR
   NOT output MATCHES "Pozicije: \\[7\\]" OR
   NOT output MATCHES "Broj pojavljivanja: 0" OR
   NOT output MATCHES "Kraj rada")
    message(FATAL_ERROR "TXT CLI failed: ${result} ${error} ${output}")
endif()
execute_process(COMMAND "${CLI}" --help
    OUTPUT_VARIABLE output RESULT_VARIABLE result TIMEOUT 10)
if(NOT result EQUAL 0 OR NOT output MATCHES "--file")
    message(FATAL_ERROR "CLI help failed")
endif()
execute_process(COMMAND "${CLI}" --timing "${document}"
    OUTPUT_VARIABLE output ERROR_VARIABLE error RESULT_VARIABLE result TIMEOUT 10)
if(NOT result EQUAL 0 OR NOT error STREQUAL "" OR
   NOT output MATCHES "Niti \\(OpenMP\\): [0-9]+" OR
   NOT output MATCHES "Sufiksni niz: +[0-9.]+ s" OR
   NOT output MATCHES "Rank \\(Occ\\): +[0-9.]+ s" OR
   NOT output MATCHES "Ukupno izgradnja: +[0-9.]+ s" OR
   NOT output MATCHES "Duzina teksta: 14 bajtova")
    message(FATAL_ERROR "CLI timing failed: ${result} ${error} ${output}")
endif()
function(reject)
    execute_process(COMMAND "${CLI}" ${ARGN} RESULT_VARIABLE result
        OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
    if(result EQUAL 0 OR error STREQUAL "" OR output MATCHES "Indeks je izgradjen")
        message(FATAL_ERROR "Expected rejection before indexing: ${ARGN}")
    endif()
endfunction()
reject(--file)
reject(--timing)
reject(--unknown)
reject(--file "${document}" extra)
reject(--file "${TEST_WORK_DIR}/missing.txt")
string(ASCII 255 invalid_utf8)
file(WRITE "${TEST_WORK_DIR}/bad.txt" "${invalid_utf8}")
reject(--file "${TEST_WORK_DIR}/bad.txt")
file(WRITE "${TEST_WORK_DIR}/word.docx" "unsupported")
reject(--file "${TEST_WORK_DIR}/word.docx")
file(WRITE "${TEST_WORK_DIR}/empty.txt" "")
execute_process(COMMAND "${CLI}" --file "${TEST_WORK_DIR}/empty.txt"
    INPUT_FILE "${TEST_WORK_DIR}/queries.txt"
    OUTPUT_VARIABLE output RESULT_VARIABLE result TIMEOUT 10)
if(NOT result EQUAL 0 OR NOT output MATCHES "Duzina teksta: 0 bajtova")
    message(FATAL_ERROR "Empty TXT CLI failed")
endif()
message(STATUS "TXT CLI integration checks passed")

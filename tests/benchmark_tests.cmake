file(MAKE_DIRECTORY "${TEST_WORK_DIR}")
set(common --min 128 --max 128 --pattern 4 --data random
    --warmups 0 --repeats 2 --min-batch-ms 0.01)

function(run_ok program)
    execute_process(COMMAND "${program}" ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Benchmark failed: ${error}")
    endif()
    set(output "${output}" PARENT_SCOPE)
endfunction()

run_ok("${TIMING}" ${common})
if(NOT output MATCHES "FM-index construction" OR
   NOT output MATCHES "count median" OR NOT output MATCHES "locate median" OR
   output MATCHES "suffix-array|FINAL COMPARISON")
    message(FATAL_ERROR "Compact timing output does not match the public operations")
endif()

run_ok("${TIMING}" ${common} --detailed)
if(NOT output MATCHES "suffix-array" OR NOT output MATCHES "backward-search")
    message(FATAL_ERROR "Detailed timing omitted component measurements")
endif()

run_ok("${MEMORY}" ${common})
if(NOT output MATCHES "Retained MiB" OR NOT output MATCHES "B/B" OR
   NOT output MATCHES "Peak MiB" OR output MATCHES "suffix-array|FINAL MEMORY")
    message(FATAL_ERROR "Compact memory output is missing index metrics")
endif()

run_ok("${MEMORY}" ${common} --detailed)
if(NOT output MATCHES "suffix-array" OR NOT output MATCHES "extract\\+sort")
    message(FATAL_ERROR "Detailed memory omitted component measurements")
endif()

# Machine-readable output joins timing and heap measurements in one report.
run_ok("${TIMING}" ${common} --report-tsv "${TEST_WORK_DIR}/time.tsv")
file(READ "${TEST_WORK_DIR}/time.tsv" timing_report)
run_ok("${MEMORY}" ${common} --report-tsv "${TEST_WORK_DIR}/memory.tsv")
file(READ "${TEST_WORK_DIR}/memory.tsv" memory_report)
foreach(operation IN ITEMS "FM-index" "suffix-array" "BWT" "C-table"
    "checkpoint-rank" "rank()" "backward-search" "extract+sort" "count()" "locate()")
    string(FIND "${timing_report}" "\t${operation}\t" timing_position)
    string(FIND "${memory_report}" "\t${operation}\t" memory_position)
    if(timing_position LESS 0 OR memory_position LESS 0)
        message(FATAL_ERROR "Missing paired measurements for ${operation}")
    endif()
endforeach()

# A real file is used as-is, including newlines, rather than repeated to size.
set(corpus "${TEST_WORK_DIR}/corpus.txt")
file(WRITE "${corpus}" "BANANA\nABRACADABRA\nBANANA\n")
run_ok("${TIMING}" --text-file "${corpus}" --min 8 --max 16 --pattern 2
    --warmups 0 --repeats 2 --min-batch-ms 0.01)
if(NOT output MATCHES "Dataset: file" OR output MATCHES "Dataset: random")
    message(FATAL_ERROR "File input was not selected")
endif()
run_ok("${MEMORY}" --text-file "${corpus}" --min 8 --max 16)

foreach(program IN ITEMS "${TIMING}" "${MEMORY}")
    execute_process(COMMAND "${program}" --text-file "${corpus}" --min 8 --max 128
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(status EQUAL 0 OR NOT error MATCHES "at least --max bytes")
        message(FATAL_ERROR "Short corpus must be rejected instead of repeated")
    endif()
endforeach()

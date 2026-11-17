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
foreach(label IN ITEMS "TOTAL MEASUREMENTS" "INDIVIDUAL ALGORITHMS" "Index/text (B/B)" "Median (ms)" "Retained (MiB)" "Peak (B)")
    string(FIND "${output}" "${label}" position)
    if(position LESS 0)
        message(FATAL_ERROR "Combined table omitted ${label}")
    endif()
endforeach()

# Machine-readable output joins timing and heap measurements in one report.
run_ok("${TIMING}" ${common} --report-tsv "${TEST_WORK_DIR}/time.tsv" --memory-report-tsv "${TEST_WORK_DIR}/memory.tsv")
file(READ "${TEST_WORK_DIR}/time.tsv" timing_report)
file(READ "${TEST_WORK_DIR}/memory.tsv" memory_report)
foreach(operation IN ITEMS "FM-index" "suffix-array" "BWT" "C-table"
    "checkpoint-rank" "rank()" "backward-search" "extract+sort" "count()" "locate()")
    string(FIND "${timing_report}" "\t${operation}\t" timing_position)
    string(FIND "${memory_report}" "\t${operation}\t" memory_position)
    if(timing_position LESS 0 OR memory_position LESS 0)
        message(FATAL_ERROR "Missing paired measurements for ${operation}")
    endif()
endforeach()

# Timing-only mode records every retained run and avoids the second construction pass.
run_ok("${TIMING}" ${common} --timing-only
    --report-tsv "${TEST_WORK_DIR}/timing-only.tsv"
    --runs-report-tsv "${TEST_WORK_DIR}/runs.tsv")
file(READ "${TEST_WORK_DIR}/runs.tsv" runs_report)
string(ASCII 9 tab)
if(NOT output MATCHES "Timing-only run completed" OR
   NOT runs_report MATCHES "Dataset${tab}TextBytes${tab}Operation" OR
   NOT runs_report MATCHES "${tab}FM-index${tab}")
    message(FATAL_ERROR "Timing-only/raw-run reporting is incomplete")
endif()

# A real file is used as-is, including newlines, rather than repeated to size.
set(corpus "${TEST_WORK_DIR}/corpus.txt")
file(WRITE "${corpus}" "BANANA\nABRACADABRA\nBANANA\n")
run_ok("${TIMING}" --text-file "${corpus}" --min 8 --max 16 --pattern 2
    --warmups 0 --repeats 2 --min-batch-ms 0.01)
if(NOT output MATCHES "[|] file" OR output MATCHES "[|] random")
    message(FATAL_ERROR "File input was not selected")
endif()


foreach(program IN ITEMS "${TIMING}")
    execute_process(COMMAND "${program}" --text-file "${corpus}" --min 8 --max 128
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(status EQUAL 0 OR NOT error MATCHES "at least --max bytes")
        message(FATAL_ERROR "Short corpus must be rejected instead of repeated")
    endif()
endforeach()

set(header "map_seed,game_seed,leader,start,x,y,distance,horses,iron")
function(check_csv expected)
    execute_process(COMMAND "${CLI}" scan ${ARGN} --roster fixed --leader victoria --mode secret-societies RESULT_VARIABLE status
        OUTPUT_VARIABLE actual OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT status EQUAL 0 OR NOT actual STREQUAL expected)
        message(FATAL_ERROR "Incorrect search results for ${ARGN}\n${actual}")
    endif()
endfunction()

# Computed from complete Python maps via tests/check_scan.py, using BFS for distances.
set(hits "${header}
4,0,victoria,698,38,11,30,1,0
9,0,victoria,827,47,13,4,0,0
11,0,victoria,750,30,12,33,1,0")
check_csv("${hits}" 0 --count 13 --threads 1)
check_csv("${hits}" 0 --count 13 --threads 4)
check_csv("${header}\n9,0,victoria,827,47,13,4,0,0" 0 --count 13 --max-distance 4 --threads 2)
check_csv("${header}\n1223,1222,victoria,1907,47,31,1,2,1"
          1223 --count 1 --game-seed 1222 --max-distance 1 --min-horses 2 --min-iron 1)
check_csv("${header}" 1223 --count 1 --min-iron 2)

# A 74-column map exercises the CSV coordinate conversion and the shared
# checkpoint. Both paths must report the same seed pair in the two search modes.
set(continents "${header}\n12343,12344,LEADER_SUNDIATA_KEITA,2551,35,34,26,0,0")
foreach(command scan scan-games)
    execute_process(COMMAND "${CLI}" ${command} 12343 --game-seed 12344 --map continents
        --size small --mode secret-societies --count 1 --threads 2
        RESULT_VARIABLE status OUTPUT_VARIABLE actual OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT status EQUAL 0 OR NOT actual STREQUAL continents)
        message(FATAL_ERROR "unexpected small continents ${command} result\n${actual}")
    endif()
endforeach()

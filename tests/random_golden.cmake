# Hash the exact fields independently available from resolve() and Session.run().
# Omit CLI metadata and the intermediate plots, which Session.run does not expose.
function(random_map seed game human expected)
    execute_process(COMMAND "${CLI}" lakes "${seed}" --game-seed "${game}" --leader "${human}" --resource-set ley-lines
        OUTPUT_VARIABLE json RESULT_VARIABLE status OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Generation failed for ${seed} ${game} ${human}")
    endif()
    foreach(key majors temperature calls plots terrain)
        string(FIND "${json}" "\"${key}\":" ${key})
    endforeach()
    math(EXPR n "${temperature}-${majors}")
    string(SUBSTRING "${json}" ${majors} ${n} roster)
    math(EXPR n "${plots}-${calls}")
    string(SUBSTRING "${json}" ${calls} ${n} streams)
    string(LENGTH "${json}" size)
    math(EXPR n "${size}-${terrain}-1")
    string(SUBSTRING "${json}" ${terrain} ${n} grids)
    string(SHA256 actual "${roster}${streams}${grids}")
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR "Reference mismatch for ${seed} ${game} ${human}: ${actual}")
    endif()
endfunction()

random_map(1223 1222 LEADER_VICTORIA_ALT d8849da2ec45a7feb671804989a938b392196d696484070438ab62c25fbf6545)
random_map(1223 0 LEADER_VICTORIA_ALT 0f8e5d54e23f55f144c781b403d49459d4112bd36f0bb186899b28770a2bca76)
random_map(1223 2 LEADER_VICTORIA_ALT a31cc7cb5ec38d491d7c4286f050d299b39adfe57ba899605007b242f7f06748)
random_map(2040225286 2040225285 random 1fc287de63536627a8aa0a5a1408d2cd8d09a44fb6000f436de9f8ca6fc633fe)
random_map(2040225286 -2147483648 random a1b5eca3c2ca545529571984e58f0a78c62ca83ed2bb269560f10fdfd30fc6c0)
random_map(0 -1 LEADER_KUPE bbc56b709b992271c685d72e64e7bc4c9f0db0a9fd0435cb7fd388d855560990)
random_map(4 22 LEADER_ELEANOR_ENGLAND 30bdc7eca72e1580726ecc6cdd492140d3d0291fd7a98c286660d467198ff331)
random_map(23 23 LEADER_ELEANOR_FRANCE a39354ec77250303dcb1df35281f7b6ba35eec9c65ce191004abc70fadd69c3a)
random_map(22 22 LEADER_KUBLAI_KHAN_CHINA 3b1fa75e4f36b965fbcd93c87eeba0a04683d475826e69da4a266472925c2bbf)
random_map(1983 1982 LEADER_KUPE b316cbf729963bd78a6a3f16c6c80df1a00f9adb39ba165b79d70e90a00674c4)
random_map(12016 12015 LEADER_KUPE 41355367bcbdb1f9c993cca351e48e68efa5b5581078795b13981d0b262607f2)
random_map(12341 12340 LEADER_KUPE ca8667b18b0919e309da09268de1ff640ad3cb880eb08643821a5799d1f6ad35)

set(expected "map_seed,game_seed,leader,start,x,y,distance,horses,iron
1223,0,victoria,1907,47,31,1,2,1
1223,2,victoria,1907,47,31,1,2,1
1223,9,victoria,1907,47,31,1,2,1
1223,12,victoria,1907,47,31,1,2,1")
foreach(threads 1 4)
    execute_process(COMMAND "${CLI}" scan-games 1223 --game-seed 0 --count 14 --threads ${threads}
        --leader victoria --mode secret-societies --max-distance 1 --min-horses 2 --min-iron 1
        OUTPUT_VARIABLE actual RESULT_VARIABLE status OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT status EQUAL 0 OR NOT actual STREQUAL expected)
        message(FATAL_ERROR "Game-seed search mismatch: ${actual}")
    endif()
endforeach()

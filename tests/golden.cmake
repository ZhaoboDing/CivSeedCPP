# Offline baselines from research/fractal/test_portable.py (original API captures).
# Hash the raw unsigned bytes with CMake, independent of Python and game files.
function(check request calls state digest)
    file(WRITE "request.txt" "${request}\n")
    execute_process(COMMAND "${PROBE}" --golden INPUT_FILE "request.txt"
                    OUTPUT_FILE "actual.bin" ERROR_VARIABLE rng RESULT_VARIABLE code)
    file(SHA256 "actual.bin" actual)
    if(NOT code EQUAL 0 OR NOT rng STREQUAL "${calls} ${state}" OR NOT actual STREQUAL digest)
        message(FATAL_ERROR "${request}\nexpected ${calls} ${state} ${digest}\nactual ${rng} ${actual}")
    endif()
endfunction()

# F seed width height grain flags xe ye rift ridge plates flags ridge_weight field_weight
check("F 2040225286 60 38 3 1 6 5 0 0 0 0 0 0" 2112 179427526 f87652f3e329e13e6a3ac2aec682ed8da036484762e7fcb3e1f625343ae819b5)
check("F -1 60 38 3 1 -1 -1 0 1 13 1 10 5" 114899 144226074 afe083eadc5467c1ddfcf261a35262ab3caacd7c49181e234f11dbcdaa688044)
check("F 0 84 54 3 9 6 5 1 1 4 0 1 2" 4281 511128385 a09bb1b46b996e89592ee19a01ea5a46cd8a7b98b615bdf3b948da7afccaa4ff)
check("F 123456789 106 66 3 1 -1 -1 1 1 6 1 1 2" 65895 2470184836 2f0196e9708051eb71774d6871dbe6dc8fb46a2f9666b1ef66f8776bdb7e5c5f)
check("F 345 60 38 2 63 6 5 1 0 0 0 0 0" 4193 2154058046 b30e9fbc62d0167c5860cc0cd900a967243847b529fdee0472296cea395c7c9d)
check("F 2 32 16 3 0 6 5 0 1 4 1 1 0" 10361 843799835 e2915a7e8f8c0715011096192f6a4bdb940c9e6d16c994b53166fc897bd89568)
check("F 2147483648 44 26 2 8 6 5 0 0 0 0 0 0" 2145 586605785 a9d66595eec6848066188fdc2c973a28b25a056827cb943c9d655aa66a8d606e)

# L seed layer
check("L 2040225286 1" 248544 987811238 c75a458c3992194c2e4fcea705a8940832624e54833eb4b2e79c43b53b7b7bb7)
check("L 2040225286 2" 248544 987811238 c4c69a647c69c61cb30911981b20ca3a0a617c5dba4659feadcf3b5b835ab401)
check("L 2040225286 3" 248544 987811238 1e2240bb41389041191bcf2afc1979f085bdb8d04bb44410cbd1c61e55274bc4)
check("L 2040225286 4" 248544 987811238 8140e995a5a1c13dfbe64b9a97128079f6115a1fdf925be430716f5a57c6b68d)
check("L 2040225286 5" 248544 987811238 03a8f06acc3798c6e63d9b0469b161a139d01db6017b3fbc437344696c5a9ca3)

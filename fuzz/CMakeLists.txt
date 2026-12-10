# The libFuzzer harnesses.
#
# They are only built when the project was configured with
#   -DFTORRENT_BUILD_FUZZERS=ON -DFTORRENT_SANITIZE=address,undefined
# and a Clang compiler (libFuzzer is part of Clang). Run one as
#   ./fuzz/fuzz_search_parse -max_total_time=60 corpus/search_parse
# or use scripts/linux/tests/fuzz.sh, which builds and runs them all.

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR
        "FTORRENT_BUILD_FUZZERS needs Clang: libFuzzer ships with it")
endif()

# fuzzer supplies main() and the mutation loop; the project-wide
# FTORRENT_SANITIZE already adds address,undefined to every target.
set(FTORRENT_FUZZ_FLAGS -fsanitize=fuzzer -fno-omit-frame-pointer -g)

foreach(fuzz_target search_parse magnet_decoder archive_windows security_analyzer)
    add_executable(fuzz_${fuzz_target} ${fuzz_target}.cpp)
    target_link_libraries(fuzz_${fuzz_target} PRIVATE ftorrent_core)
    target_compile_options(fuzz_${fuzz_target} PRIVATE ${FTORRENT_FUZZ_FLAGS})
    target_link_options(fuzz_${fuzz_target} PRIVATE ${FTORRENT_FUZZ_FLAGS})
endforeach()

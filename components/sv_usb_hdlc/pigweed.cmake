# Compile the same upstream codec in the application and in factory Recovery.
# FetchContent caches the pinned archive in the build tree and accepts
# FETCHCONTENT_SOURCE_DIR_SV_PIGWEED for offline builds.
include(FetchContent)
FetchContent_Declare(sv_pigweed
    URL https://codeload.github.com/google/pigweed/tar.gz/45888a761c1961f7db2341d7aa62c1f88c0ba7bf
    URL_HASH SHA256=fb4bcfbe3750e49cd39d56fc8a369347a21e78ab3a05845707d2389d62dfb896
    SOURCE_SUBDIR pw_hdlc_screen_unused)
FetchContent_MakeAvailable(sv_pigweed)

foreach(module pw_assert pw_bytes pw_checksum pw_containers pw_enum pw_hdlc pw_log pw_log_null
               pw_memory pw_polyfill pw_preprocessor pw_result pw_span pw_status pw_stream pw_varint)
    target_include_directories(${sv_hdlc_target} SYSTEM PRIVATE ${sv_pigweed_SOURCE_DIR}/${module}/public)
endforeach()
foreach(backend pw_assert/print_and_abort_assert_public_overrides
                pw_assert/print_and_abort_check_public_overrides pw_log_null/public_overrides
                third_party/fuchsia/repo/sdk/lib/stdcompat/include)
    target_include_directories(${sv_hdlc_target} SYSTEM PRIVATE ${sv_pigweed_SOURCE_DIR}/${backend})
endforeach()
foreach(source pw_hdlc/encoder.cc pw_hdlc/decoder.cc pw_stream/memory_stream.cc
               pw_status/status.cc pw_checksum/crc32.cc pw_varint/varint.cc)
    target_sources(${sv_hdlc_target} PRIVATE ${sv_pigweed_SOURCE_DIR}/${source})
endforeach()
target_compile_features(${sv_hdlc_target} PRIVATE cxx_std_20)

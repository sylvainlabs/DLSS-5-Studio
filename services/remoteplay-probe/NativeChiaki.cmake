add_executable(studio_remoteplay_native_probe "${CMAKE_CURRENT_LIST_DIR}/native_main.cpp")
target_compile_features(studio_remoteplay_native_probe PRIVATE cxx_std_20)
target_compile_definitions(studio_remoteplay_native_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(studio_remoteplay_native_probe PRIVATE studio_remoteplay_chiaki chiaki-lib)
add_test(NAME rp.native_core_initialization COMMAND studio_remoteplay_native_probe)
set_tests_properties(rp.native_core_initialization PROPERTIES TIMEOUT 30 LABELS "native-core;not-ps5")

# Optional source regressions link the production adapter and real FFmpeg.
set(STUDIO_RP_FFMPEG_ROOT "" CACHE PATH "Existing DLSS 5 Studio FFmpeg installation")
if(STUDIO_RP_FFMPEG_ROOT)
    add_executable(studio_remoteplay_source_tests
        "${STUDIO_ROOT}/tests/remoteplay/SourceTests.cpp"
        "${STUDIO_ROOT}/src/source/RemotePlaySource.cpp"
        "${STUDIO_ROOT}/src/base/Log.cpp")
    target_compile_features(studio_remoteplay_source_tests PRIVATE cxx_std_20)
    target_compile_definitions(studio_remoteplay_source_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(studio_remoteplay_source_tests SYSTEM PRIVATE "${STUDIO_RP_FFMPEG_ROOT}/include")
    target_link_libraries(studio_remoteplay_source_tests PRIVATE studio_remoteplay_chiaki d3d12
        "${STUDIO_RP_FFMPEG_ROOT}/lib/avcodec.lib"
        "${STUDIO_RP_FFMPEG_ROOT}/lib/avutil.lib"
        "${STUDIO_RP_FFMPEG_ROOT}/lib/avformat.lib")
endif()

add_executable(studio_remoteplay_profile_tests "${STUDIO_ROOT}/tests/remoteplay/ProfileStoreTests.cpp")
target_compile_features(studio_remoteplay_profile_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_remoteplay_profile_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(studio_remoteplay_profile_tests PRIVATE studio_remoteplay_chiaki)
add_test(NAME rp.dpapi_profile COMMAND studio_remoteplay_profile_tests)
set_tests_properties(rp.dpapi_profile PROPERTIES TIMEOUT 30)

option(STUDIO_RP_BUILD_PSN_TESTS "Build PSN OAuth service tests with Qt" OFF)
if(STUDIO_RP_BUILD_PSN_TESTS)
    include("${STUDIO_ROOT}/cmake/StudioPsnService.cmake")
endif()

# Compile the exact patched holepunch implementation into a lifetime regression
# executable so it can exercise an unopened websocket worker without PSN I/O.
add_executable(studio_remoteplay_psn_cancellation_tests
    "${STUDIO_ROOT}/tests/remoteplay/PsnCancellationTests.c")
target_compile_definitions(studio_remoteplay_psn_cancellation_tests PRIVATE
    MINIUPNP_STATICLIB
    "STUDIO_CHIAKI_HOLEPUNCH_SOURCE=\"${STUDIO_RP_CHIAKI_SOURCE_DIR}/lib/src/remote/holepunch.c\"")
target_include_directories(studio_remoteplay_psn_cancellation_tests PRIVATE
    "$<TARGET_PROPERTY:chiaki-lib,INCLUDE_DIRECTORIES>")
target_link_libraries(studio_remoteplay_psn_cancellation_tests PRIVATE chiaki-lib)
add_test(NAME rp.psn_cancellation COMMAND studio_remoteplay_psn_cancellation_tests)
set_tests_properties(rp.psn_cancellation PROPERTIES TIMEOUT 30 LABELS "native-core;offline;not-ps5")

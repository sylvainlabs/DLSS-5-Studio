cmake_minimum_required(VERSION 3.24)

project(studio VERSION 2.2.7 LANGUAGES C CXX)

# The Windows runtime needs the resource compiler; Linux does not have one.
if(WIN32)
  enable_language(RC)
endif()
# Moonlight/Xbox have C sources independently of the optional PS5 backend.
# Shown in the EXE's version resource and in the package name. CMake versions
# must be numeric, so the beta marker lives here instead.
set(STUDIO_DISPLAY_VERSION "${PROJECT_VERSION}" CACHE STRING "Human-readable version string")
# The cache keeps the first value it ever saw, so a release that bumps
# project(VERSION) used to ship an EXE still stamped with the previous display
# string. Re-align it whenever the cached label does not start with the project
# version; an explicit matching label (e.g. "1.4.0beta") is still honoured.
if(NOT STUDIO_DISPLAY_VERSION MATCHES "^${PROJECT_VERSION}")
  message(STATUS "STUDIO_DISPLAY_VERSION ${STUDIO_DISPLAY_VERSION} does not match project ${PROJECT_VERSION}; using ${PROJECT_VERSION}")
  set(STUDIO_DISPLAY_VERSION "${PROJECT_VERSION}" CACHE STRING "Human-readable version string" FORCE)
endif()

# DLSS 5 Studio has versions of its own: shown in the window, in the file properties, and
# compared with the releases of its repository. PROJECT_VERSION stays the version of the
# project it is built on, which data migrations and the GameSub updater rely on.
set(STUDIO_VERSION_MAJOR 1)
set(STUDIO_VERSION_MINOR 0)
set(STUDIO_VERSION_PATCH 0)
set(STUDIO_VERSION "${STUDIO_VERSION_MAJOR}.${STUDIO_VERSION_MINOR}.${STUDIO_VERSION_PATCH}")

# ---------------------------------------------------------------------------
# Linux: the OBS filter module only. Every target below is COM / D3D11 / D3D12
# / Win32 bound, so the portable part of the pipeline lives in linux/ instead
# of growing ifdefs through 100k lines of Windows code. See docs/OBS_FILTER.md.
# ---------------------------------------------------------------------------
if(NOT WIN32)
  add_subdirectory(linux/obs)
  return()
endif()
add_subdirectory(src/virtualcam)

# Ninja matches the localized /showIncludes prefix against the compiler's
# piped output. Keep the bytes as emitted, which may differ from the console
# code page.
# CMake cannot write a prefix that is not UTF-8 (a French compiler emits 0xFF for the
# no-break space): such a build turns the probe off and sets the raw bytes in rules.ninja.
option(STUDIO_RAW_INCLUDE_PREFIX "Keep the compiler's /showIncludes prefix bytes" ON)
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja" AND STUDIO_RAW_INCLUDE_PREFIX)
  set(STUDIO_INCLUDE_PROBE "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/studio-include-probe")
  file(WRITE "${STUDIO_INCLUDE_PROBE}.h" "// Dependency parser probe\n")
  file(WRITE "${STUDIO_INCLUDE_PROBE}.cpp" "#include \"studio-include-probe.h\"\n")
  execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /nologo /utf-8 /showIncludes /c /TP "${STUDIO_INCLUDE_PROBE}.cpp" "/Fo${STUDIO_INCLUDE_PROBE}.obj"
    OUTPUT_VARIABLE STUDIO_INCLUDE_OUTPUT ERROR_VARIABLE STUDIO_INCLUDE_OUTPUT
    RESULT_VARIABLE STUDIO_INCLUDE_RESULT ENCODING NONE)
  if(NOT STUDIO_INCLUDE_RESULT EQUAL 0 OR NOT STUDIO_INCLUDE_OUTPUT MATCHES "(^|[\r\n])([^\r\n]*: )[ ]*[A-Za-z]:[^\r\n]*studio-include-probe.h")
    message(FATAL_ERROR "Unable to verify MSVC/Ninja header dependency prefix")
  endif()
  set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_2}")
elseif(MSVC)
  set(CMAKE_CL_SHOWINCLUDES_PREFIX "Note: including file: ")
endif()

# ---------------------------------------------------------------------------
# DLSS 5 Studio cache variables and feature switches (Playbook section 5.1).
# Machine-specific absolute paths are resolved by scripts/build.ps1 at
# configure time; CMakePresets.json stays free of local paths.
# ---------------------------------------------------------------------------
set(STUDIO_DLSS_SDK_ROOT "" CACHE PATH "NVIDIA DLSS SDK root")
set(STUDIO_NVOF_SDK_ROOT "" CACHE PATH "NVIDIA Optical Flow SDK root")
if(NOT STUDIO_NVOF_SDK_ROOT)
  set(STUDIO_NVOF_CANDIDATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/nvidia/Optical_Flow_SDK_5.0.7")
  if(EXISTS "${STUDIO_NVOF_CANDIDATE}/NvOFInterface/nvOpticalFlowCommon.h")
    set(STUDIO_NVOF_SDK_ROOT "${STUDIO_NVOF_CANDIDATE}")
  endif()
endif()
set(STUDIO_RUNTIME_ROOT "" CACHE PATH "Local NVIDIA runtime root")
set(STUDIO_FFMPEG_ROOT "" CACHE PATH "vcpkg-installed x64-windows root with FFmpeg (player deps)")
option(STUDIO_ENABLE_DEINTERLACE "Enable optional LGPL FFmpeg deinterlacing module" ON)
set(STUDIO_CLIP_TOOLS_ROOT "" CACHE PATH "vcpkg-installed x64-windows root with openh264-enabled FFmpeg (clip tooling only)")

option(STUDIO_ENABLE_EXPERIMENTAL_DLSSNR
  "Enable local-only experimental Feature 18 adapter" OFF)
option(STUDIO_ENABLE_REMOTEPLAY "Build PS5 Remote Play with pinned Chiaki source" OFF)
option(STUDIO_ENABLE_MOONLIGHT "Build the Moonlight / Sunshine streaming core (pinned moonlight-common-c)" OFF)
option(STUDIO_ENABLE_XBOX "Build Xbox home streaming (unofficial; libdatachannel from the vcpkg tree)" OFF)
option(STUDIO_ENABLE_DLSS_SR "Enable public DLSS SR backend" OFF)
option(STUDIO_ENABLE_DLSS_FG "Enable public DLSSG backend" OFF)
option(STUDIO_ENABLE_NVOF "Enable NVIDIA Optical Flow guidance" OFF)
option(STUDIO_ENABLE_D3D12_DEBUG "Enable D3D12 debug layer" ON)
set(STUDIO_FIDELITYFX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/FidelityFX-SDK/sdk" CACHE PATH "Local official FidelityFX SDK 1.1.4")
set(STUDIO_XESS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/intel/xess-3.0.2" CACHE PATH "Local Intel XeSS SDK 3.0.2")
set(_studio_fidelityfx_default "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/FidelityFX-SDK-2.4.0/Kits/FidelityFX")
if(NOT EXISTS "${_studio_fidelityfx_default}/api/include/ffx_api_loader.h" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/FidelityFX-SDK-2.3.0/Kits/FidelityFX/api/include/ffx_api_loader.h")
  set(_studio_fidelityfx_default "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/FidelityFX-SDK-2.3.0/Kits/FidelityFX")
endif()
set(STUDIO_FIDELITYFX2_ROOT "${_studio_fidelityfx_default}" CACHE PATH "Local AMD FidelityFX SDK Kits/FidelityFX tree")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(StudioWarnings)
include(StudioShaders)

# NVIDIA's static NGX core shim (nvsdk_ngx_s*.lib) is built against the
# static CRT (MT/MTd); match it for the diagnostic tools that link it.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Moonlight targets come after the runtime setting: they link into the same
# executables as the rest of the engine, so they must use the static CRT too.
if(STUDIO_ENABLE_MOONLIGHT)
  set(STUDIO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
  include(StudioMoonlight)
  studio_apply_warnings(studio_moonlight_protocol)
  add_executable(studio_moonlight_protocol_tests tests/moonlight/ProtocolTests.cpp)
  target_compile_features(studio_moonlight_protocol_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_moonlight_protocol_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_moonlight_protocol_tests PRIVATE studio_moonlight_protocol)
  studio_apply_warnings(studio_moonlight_protocol_tests)
  # The same fake host as a process, for the end-to-end UI check (scripts/moonlight/ui-demo.py).
  add_executable(studio_moonlight_mockhost tests/moonlight/MockHostServer.cpp)
  target_compile_features(studio_moonlight_mockhost PRIVATE cxx_std_20)
  target_compile_definitions(studio_moonlight_mockhost PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_moonlight_mockhost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/moonlight)
  target_link_libraries(studio_moonlight_mockhost PRIVATE studio_moonlight_protocol)
endif()

# ---------------------------------------------------------------------------
# Targets grow phase by phase; only what actually compiles is declared.
# ---------------------------------------------------------------------------
add_library(studio_base STATIC
  src/base/Log.cpp
  src/base/SecretStore.cpp
  src/base/PrivateFrameTrace.cpp
  src/base/NgxResult.cpp
  src/base/FileIdentity.cpp
  src/base/LauncherInstance.cpp
  src/base/InstanceWindow.cpp
  src/base/RuntimePaths.cpp
  src/base/NetworkHistory.cpp
  src/base/ThunkHook.cpp
  src/media/M3uPlaylist.cpp
  # .cube parsing, the runtime LUT store and named colour looks: low level, no
  # D3D12, shared by the ingest pipeline and the settings/import paths.
  src/engine/ColorLut.cpp
  src/engine/ColorLookStore.cpp
)
studio_apply_warnings(studio_base)
target_compile_options(studio_base PUBLIC /utf-8)
target_compile_features(studio_base PUBLIC cxx_std_20)
target_compile_definitions(studio_base PUBLIC
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(studio_base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(studio_base PUBLIC bcrypt wintrust crypt32 version)

add_executable(studio_logger_tests tests/unit/LoggerTests.cpp)
target_compile_features(studio_logger_tests PRIVATE cxx_std_20)
target_link_libraries(studio_logger_tests PRIVATE studio_base)

add_executable(studio_m3u_playlist_tests tests/unit/M3uPlaylistTests.cpp)
target_compile_features(studio_m3u_playlist_tests PRIVATE cxx_std_20)
target_compile_options(studio_m3u_playlist_tests PRIVATE /utf-8)
target_link_libraries(studio_m3u_playlist_tests PRIVATE studio_base)
add_test(NAME studio_m3u_playlist_tests COMMAND studio_m3u_playlist_tests)

# EDID peak luminance parsing. DXGI reports MaxLuminance as a full-scale fill while
# HDR is on, so the panel's own CTA-861 declaration is the only truthful source.
# Pure byte parsing: no Windows API, so the samples are real exported EDIDs.
add_executable(studio_stutter_monitor_tests tests/unit/StutterMonitorTests.cpp)
target_compile_features(studio_stutter_monitor_tests PRIVATE cxx_std_20)
target_include_directories(studio_stutter_monitor_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(studio_stutter_monitor_tests PRIVATE /utf-8)
target_compile_definitions(studio_stutter_monitor_tests PRIVATE NOMINMAX)

add_executable(studio_game_limiter_tests tests/unit/GameLimiterTests.cpp src/ui/GameLimiter.cpp)
target_compile_features(studio_game_limiter_tests PRIVATE cxx_std_20)
target_include_directories(studio_game_limiter_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(studio_game_limiter_tests PRIVATE /utf-8)
target_compile_definitions(studio_game_limiter_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(studio_game_limiter_tests PRIVATE shell32 advapi32 bcrypt)

add_executable(studio_window_range_tests tests/unit/WindowRangeTests.cpp)
target_compile_features(studio_window_range_tests PRIVATE cxx_std_20)
target_include_directories(studio_window_range_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(studio_window_range_tests PRIVATE /utf-8)
target_compile_definitions(studio_window_range_tests PRIVATE NOMINMAX)

add_executable(studio_edid_peak_tests tests/unit/EdidPeakTests.cpp)
target_compile_features(studio_edid_peak_tests PRIVATE cxx_std_20)
target_include_directories(studio_edid_peak_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(studio_edid_peak_tests PRIVATE /utf-8)

# Custom: CM v2.9 / v4.0 trim decoding and CB1's Adaptive HDR Mapping table. Both
# are pure arithmetic on values the pipeline already carries, so they can be checked
# offline without a GPU or a Dolby Vision parser.
add_executable(studio_dovi_cm4_trim_tests tests/unit/DoviCm4TrimTests.cpp)
target_compile_features(studio_dovi_cm4_trim_tests PRIVATE cxx_std_20)
target_include_directories(studio_dovi_cm4_trim_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(studio_dovi_cm4_trim_tests PRIVATE /utf-8)

# Dolby Vision Profile 7 enhancement-layer upsampling (ETSI GS CCM 001 Annex B).
# Pure integer arithmetic, no GPU or FFmpeg needed. The expected values in the test
# are worked out by hand from the spec (weight sums, edge replication, step-wise
# clipping) rather than copied from the implementation.
#
# The test also reads shaders/YuvToLinearRgb.hlsl itself and compares the coefficients
# written there against the spec text - a .dxil cannot run on the GPU offline, so what
# can be verified is that "the .hlsl coefficients equal the spec". The path comes from
# the build system (STUDIO_YUV_SHADER) instead of the test guessing a relative path.
set(STUDIO_YUV_SHADER_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/shaders/YuvToLinearRgb.hlsl")
add_executable(studio_dovi_el_upsample_tests tests/unit/DoviElUpsampleTests.cpp)
target_compile_features(studio_dovi_el_upsample_tests PRIVATE cxx_std_20)
target_include_directories(studio_dovi_el_upsample_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(studio_dovi_el_upsample_tests PRIVATE /utf-8)
target_compile_definitions(studio_dovi_el_upsample_tests PRIVATE
  "STUDIO_YUV_SHADER=\"${STUDIO_YUV_SHADER_SOURCE}\"")
# Recompile the test when the shader changes, otherwise it reads stale logic.
set_property(SOURCE tests/unit/DoviElUpsampleTests.cpp APPEND PROPERTY
  OBJECT_DEPENDS "${STUDIO_YUV_SHADER_SOURCE}")

# Content peak detection (mpv's hdr-compute-peak). Header-only arithmetic: the
# detector is fed luminance samples and returns a percentile, so the whole thing is
# checkable offline without a GPU. Assertions are written against the libplacebo
# semantics the implementation mirrors (percentile, smoothing period, black cutoff,
# scene-change window), not against the implementation itself.
add_executable(studio_content_peak_tests tests/unit/ContentPeakDetectTests.cpp)
target_compile_features(studio_content_peak_tests PRIVATE cxx_std_20)
target_include_directories(studio_content_peak_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(studio_content_peak_tests PRIVATE /utf-8)

add_executable(studio_dovi_enhanced_curve_tests tests/unit/DoviEnhancedCurveTests.cpp)
target_compile_features(studio_dovi_enhanced_curve_tests PRIVATE cxx_std_20)
target_include_directories(studio_dovi_enhanced_curve_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(studio_dovi_enhanced_curve_tests PRIVATE /utf-8)

add_executable(studio_instance_recovery_tests tests/unit/InstanceRecoveryTests.cpp)
target_compile_features(studio_instance_recovery_tests PRIVATE cxx_std_20)
target_link_libraries(studio_instance_recovery_tests PRIVATE studio_base user32)
studio_apply_warnings(studio_logger_tests)

add_executable(studio_private_frame_trace_tests tests/unit/PrivateFrameTraceTests.cpp)
target_compile_features(studio_private_frame_trace_tests PRIVATE cxx_std_20)
target_link_libraries(studio_private_frame_trace_tests PRIVATE studio_base)

# 性能诊断 analysis (docs/PERF_DIAGNOSTICS.md): standard C++ only, shipped as
# studio_frame_analyzer.exe next to the player, which runs it as a child process.
add_library(studio_frame_analysis STATIC
  src/diagnostics/FrameAnalysis.cpp
  src/diagnostics/FrameReport.cpp
  src/diagnostics/FrameAnalysisInternal.h
  src/diagnostics/MiniJson.h
  include/studio/diagnostics/FrameAnalysis.h)
target_compile_features(studio_frame_analysis PUBLIC cxx_std_20)
target_compile_options(studio_frame_analysis PRIVATE /utf-8)
target_compile_definitions(studio_frame_analysis PRIVATE UNICODE _UNICODE NOMINMAX)
target_include_directories(studio_frame_analysis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_executable(studio_frame_analyzer apps/frame-analyzer/main.cpp)
target_compile_options(studio_frame_analyzer PRIVATE /utf-8)
target_compile_definitions(studio_frame_analyzer PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(studio_frame_analyzer PRIVATE studio_frame_analysis)
add_executable(studio_frame_analysis_tests tests/unit/FrameAnalysisTests.cpp)
target_compile_options(studio_frame_analysis_tests PRIVATE /utf-8)
target_compile_definitions(studio_frame_analysis_tests PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(studio_frame_analysis_tests PRIVATE studio_frame_analysis)

# On-screen text reading for live translation (OCR passes, cleanup, line timing),
# with a scripted OCR engine: no GPU, no Windows OCR language needed.
add_executable(studio_screen_text_tests tests/unit/ScreenTextTests.cpp src/engine/ScreenText.cpp)
target_compile_features(studio_screen_text_tests PRIVATE cxx_std_20)
target_link_libraries(studio_screen_text_tests PRIVATE studio_base)

# When each on-screen line's translation is shown (src/ui/CaptionPresenter.h, no Qt).
add_executable(studio_caption_presenter_tests tests/unit/CaptionPresenterTests.cpp)
target_compile_features(studio_caption_presenter_tests PRIVATE cxx_std_20)

add_executable(studio_export_timeline_tests tests/unit/ExportTimelineTests.cpp)
target_compile_features(studio_export_timeline_tests PRIVATE cxx_std_20)
target_link_libraries(studio_export_timeline_tests PRIVATE studio_base)
studio_apply_warnings(studio_export_timeline_tests)

add_executable(studio_dlssg_lite_policy_tests tests/unit/DlssgLitePolicyTests.cpp)
target_compile_features(studio_dlssg_lite_policy_tests PRIVATE cxx_std_20)
target_include_directories(studio_dlssg_lite_policy_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
studio_apply_warnings(studio_dlssg_lite_policy_tests)

add_library(studio_gfx STATIC
  src/gfx/GpuSchedulingPriority.cpp
  src/gfx/NvidiaVrrProfile.cpp
  src/gfx/D3D12DeviceContext.cpp
  src/gfx/CommandSlotRing.cpp
  src/gfx/PresentSink.cpp
  src/gfx/EdidSource.cpp
  src/gfx/GpuKeepWarm.cpp
  src/gfx/XessPresenter.cpp
  src/gfx/XessMfgUnlock.cpp
  src/gfx/XessPacing.cpp
  src/gfx/FsrFgPresenter.cpp
  src/gfx/AmfFrcBackend.cpp
  src/gfx/RifeDmlBackend.cpp
  src/gfx/AmfVideoSrBackend.cpp
  src/gfx/FsrSrBackend.cpp
  src/gfx/XessSrBackend.cpp
  src/gfx/Fsr4SrBackend.cpp
)
studio_apply_warnings(studio_gfx)
target_compile_features(studio_gfx PUBLIC cxx_std_20)
target_link_libraries(studio_gfx PUBLIC studio_base d3d12 dxgi dxguid)

# Isolated driver-profile policy/ABI tests: no NGX, media source or graphics device.
add_executable(studio_vrr_profile_tests tests/unit/NvidiaVrrProfileTests.cpp src/gfx/NvidiaVrrProfile.cpp)
target_compile_features(studio_vrr_profile_tests PRIVATE cxx_std_20)
target_include_directories(studio_vrr_profile_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(studio_vrr_profile_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
studio_apply_warnings(studio_vrr_profile_tests)

add_executable(studio_nvidia_power_profile_tests tests/unit/NvidiaPowerProfileTests.cpp)
target_compile_features(studio_nvidia_power_profile_tests PRIVATE cxx_std_20)
target_compile_options(studio_nvidia_power_profile_tests PRIVATE /utf-8)
target_include_directories(studio_nvidia_power_profile_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(studio_nvidia_power_profile_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
studio_apply_warnings(studio_nvidia_power_profile_tests)
add_test(NAME studio_nvidia_power_profile COMMAND studio_nvidia_power_profile_tests)
if(EXISTS "${STUDIO_XESS_ROOT}/inc/xess_fg/xefg_swapchain_d3d12.h")
  target_include_directories(studio_gfx PRIVATE "${STUDIO_XESS_ROOT}/inc")
  target_compile_definitions(studio_gfx PRIVATE STUDIO_HAS_XESS=1)
endif()
if(EXISTS "${STUDIO_XESS_ROOT}/inc/xess/xess_d3d12.h")
  target_include_directories(studio_gfx PRIVATE "${STUDIO_XESS_ROOT}/inc")
  target_compile_definitions(studio_gfx PRIVATE STUDIO_HAS_XESS_SR=1)
endif()
# AMD AMF SDK headers (MIT) for AMD FRC; the runtime comes with the AMD driver.
set(STUDIO_AMF_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/amd/AMF-SDK-1.5.3" CACHE PATH "AMD AMF SDK (include/core, include/components)")
if(EXISTS "${STUDIO_AMF_SDK_ROOT}/include/components/FRC.h")
  target_include_directories(studio_gfx PRIVATE "${STUDIO_AMF_SDK_ROOT}/include")
  target_compile_definitions(studio_gfx PRIVATE STUDIO_HAS_AMF=1)
  if(EXISTS "${STUDIO_AMF_SDK_ROOT}/include/components/HQScaler.h")
    target_compile_definitions(studio_gfx PRIVATE STUDIO_HAS_AMF_HQ_SCALER=1)
  endif()
  target_link_libraries(studio_gfx PRIVATE ole32)
else()
  message(STATUS "AMF SDK headers not found at ${STUDIO_AMF_SDK_ROOT}; AMD FRC is unavailable in this build")
endif()
# RIFE frame generation: ONNX Runtime (MIT) and DirectML headers only; the
# runtime DLLs and models are loaded from runtime/rife at run time.
set(STUDIO_ORT_DML_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/deps/ort-dml" CACHE PATH "ONNX Runtime DirectML NuGet (ort/build/native/include) and DirectML NuGet (dml/include)")
if(EXISTS "${STUDIO_ORT_DML_ROOT}/ort/build/native/include/dml_provider_factory.h" AND EXISTS "${STUDIO_ORT_DML_ROOT}/dml/include/DirectML.h")
  target_include_directories(studio_gfx PRIVATE "${STUDIO_ORT_DML_ROOT}/ort/build/native/include" "${STUDIO_ORT_DML_ROOT}/dml/include")
  target_compile_definitions(studio_gfx PRIVATE STUDIO_HAS_RIFE_DML=1)
else()
  message(STATUS "ONNX Runtime DirectML headers not found at ${STUDIO_ORT_DML_ROOT}; RIFE is unavailable in this build")
endif()
if(EXISTS "${STUDIO_FIDELITYFX2_ROOT}/framegeneration/include/dx12/ffx_api_framegeneration_dx12.h")
  set(STUDIO_FIDELITYFX2_INCLUDE_DIRS
    "${STUDIO_FIDELITYFX2_ROOT}/api/include"
    "${STUDIO_FIDELITYFX2_ROOT}/framegeneration/include"
    "${STUDIO_FIDELITYFX2_ROOT}/upscalers/include")
  target_include_directories(studio_gfx PRIVATE ${STUDIO_FIDELITYFX2_INCLUDE_DIRS})
  target_compile_definitions(studio_gfx PRIVATE STUDIO_HAS_FSR=1)
endif()
if(STUDIO_ENABLE_D3D12_DEBUG)
  target_compile_definitions(studio_gfx PUBLIC STUDIO_D3D12_DEBUG=1)
endif()

# ---------------------------------------------------------------------------
# studio_ngx: NGX core host + local experimental DLSSNR adapter.
# Compiled only with the explicit experimental switch; missing SDK paths are
# a configure-time failure, never a runtime surprise (Playbook 5.1/8.1).
# ---------------------------------------------------------------------------
if(STUDIO_ENABLE_EXPERIMENTAL_DLSSNR)
  if(NOT STUDIO_DLSS_SDK_ROOT OR NOT EXISTS "${STUDIO_DLSS_SDK_ROOT}/include/nvsdk_ngx.h")
    message(FATAL_ERROR "STUDIO_ENABLE_EXPERIMENTAL_DLSSNR requires STUDIO_DLSS_SDK_ROOT pointing at a local NVIDIA DLSS SDK (include/nvsdk_ngx.h missing)")
  endif()
add_library(studio_ngx STATIC
  src/ngx/NgxCoreHost.cpp
  src/ngx/NgxCoreCache.cpp
  src/ngx/DlssNrRuntimeAdapter.cpp
  src/ngx/NrModelWeights.cpp
  src/ngx/NvapiLifetime.cpp
  src/ngx/DlssSrBackend.cpp
    src/ngx/VideoSrBackend.cpp
    src/ngx/TrueHdrBackend.cpp
  src/ngx/AnrProvider.cpp
  src/ngx/DlssFgBackend.cpp
  src/ngx/FgCompatibilitySession.cpp
  src/ngx/compat/hde/hde64.c
  src/ngx/AdaMfgUnlock.cpp
  src/ngx/AmpereMfgUnlock.cpp
  src/ngx/MfgUnlockUtil.cpp
  src/ngx/NvapiArchSpoof.cpp
  src/ngx/DlssgTransfusion.cpp
)
  set_source_files_properties(src/ngx/compat/hde/hde64.c PROPERTIES LANGUAGE CXX)
  studio_apply_warnings(studio_ngx)
  target_compile_features(studio_ngx PUBLIC cxx_std_20)
  target_link_libraries(studio_ngx PUBLIC studio_base studio_gfx d3d11)
  target_include_directories(studio_ngx PUBLIC
    "${STUDIO_DLSS_SDK_ROOT}/include")
  # NVIDIA ships the static core shim as MT-Release; the _dbg variants match
  # the MDd debug runtime. Pick per configuration to avoid LNK2038.
  target_link_libraries(studio_ngx PRIVATE
    "$<IF:$<CONFIG:Debug>,${STUDIO_DLSS_SDK_ROOT}/lib/Windows_x86_64/x64/nvsdk_ngx_s_dbg.lib,${STUDIO_DLSS_SDK_ROOT}/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib>")
  target_compile_definitions(studio_ngx PUBLIC
    STUDIO_EXPERIMENTAL_LOCAL_DLSSNR=1 STUDIO_HAS_NGX_CORE_CACHE=1 STUDIO_HAS_PAUSED_NR_RESIDUAL_REUSE=1)

  # Diagnostic: exercises the Ada multi-frame unlock against the local DLSS-G
  # runtime image without involving NGX (works on any NVIDIA adapter).
  add_executable(studio_dlssg_unlock_probe tools/dlssg_unlock_probe/main.cpp)
  target_compile_features(studio_dlssg_unlock_probe PRIVATE cxx_std_20)
  target_compile_options(studio_dlssg_unlock_probe PRIVATE /utf-8 /WX-)
  target_compile_definitions(studio_dlssg_unlock_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_dlssg_unlock_probe PRIVATE studio_ngx)

  # Diagnostic: exercises the RTX 30 (sm_86) Ampere unlock against the local
  # DLSS-G runtime image without involving NGX (works on any NVIDIA adapter).
  add_executable(studio_dlssg_ampere_probe tools/dlssg_ampere_probe/main.cpp)
  target_compile_features(studio_dlssg_ampere_probe PRIVATE cxx_std_20)
  target_compile_options(studio_dlssg_ampere_probe PRIVATE /utf-8 /WX-)
  target_compile_definitions(studio_dlssg_ampere_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_dlssg_ampere_probe PRIVATE studio_ngx)
endif()

add_executable(studio_runtime_probe
  tools/runtime_probe/main.cpp
)

# Dolby/DTS endpoint passthrough capability probe (diagnostic, never shipped).
add_executable(studio_bitstream_probe tools/bitstream_audio_probe/main.cpp)
target_compile_features(studio_bitstream_probe PRIVATE cxx_std_20)
target_compile_options(studio_bitstream_probe PRIVATE /utf-8 /WX-)
target_compile_definitions(studio_bitstream_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(studio_bitstream_probe PRIVATE ole32)

# Isolated descriptor/Present diagnosis probe (user directive 2026-09-04 s3).
# No NGX/FFmpeg/NVOF/WASAPI. Uses PresentBlit shaders for cases F/G.
add_executable(studio_descriptor_present_probe
  tools/descriptor_present_probe/main.cpp
)
studio_apply_warnings(studio_descriptor_present_probe)
target_compile_features(studio_descriptor_present_probe PRIVATE cxx_std_20)
target_compile_definitions(studio_descriptor_present_probe PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
target_link_libraries(studio_descriptor_present_probe PRIVATE d3d12 dxgi)
add_dependencies(studio_descriptor_present_probe studio_shader_present_blit)

# Presentation scaler check (2026-11-18): drives PresentBlit offscreen and
# compares the fine path with a CPU model, the old bilinear blit and a
# Lanczos-3 reference, and times each blit. D3D12 only.
add_executable(studio_present_scaling_tests tests/integration/PresentScalingGpuTests.cpp)
studio_apply_warnings(studio_present_scaling_tests)
target_compile_features(studio_present_scaling_tests PRIVATE cxx_std_20)
target_compile_options(studio_present_scaling_tests PRIVATE /utf-8)
target_compile_definitions(studio_present_scaling_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(studio_present_scaling_tests PRIVATE d3d12 dxgi)
add_dependencies(studio_present_scaling_tests studio_shader_present_blit studio_shader_adaptive_blit)
studio_apply_warnings(studio_runtime_probe)
target_compile_features(studio_runtime_probe PRIVATE cxx_std_20)
target_compile_definitions(studio_runtime_probe PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(studio_runtime_probe PRIVATE studio_gfx)

studio_add_compute_shader(studio_shader_parity_encode ParityEncode)
studio_add_compute_shader(studio_shader_parity_decode ParityDecode)
studio_add_compute_shader(studio_shader_rdna3_nr_decode Rdna3NrDecode)
studio_add_compute_shader(studio_shader_hdr_video_sr HdrVideoSrRestore)
studio_add_compute_shader(studio_shader_sr_resolve SrResolve)
studio_add_compute_shader_variant(studio_shader_sr_resolve_2x SrResolve SrResolve2x STUDIO_RESOLVE_2X)
studio_add_compute_shader(studio_shader_hdr_amd_nr_encode HdrAmdNrEncode)
studio_add_compute_shader(studio_shader_hdr_amd_nr_restore HdrAmdNrRestore)
if(STUDIO_ENABLE_EXPERIMENTAL_DLSSNR)
  studio_add_compute_shader(studio_shader_test_pattern GenerateTestPattern)
  add_executable(studio_nr_ampere_tests tests/integration/NrAmpereTests.cpp)
  target_compile_features(studio_nr_ampere_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_nr_ampere_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_nr_ampere_tests PRIVATE studio_gfx studio_ngx)
  add_executable(studio_nvapi_lifetime_tests tests/integration/NvapiLifetimeTests.cpp)
  target_compile_features(studio_nvapi_lifetime_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_nvapi_lifetime_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_nvapi_lifetime_tests PRIVATE studio_ngx)
  add_executable(studio_nr_harness
    tools/nr_harness/main.cpp
    tools/nr_harness/frame_loop.cpp
    tools/nr_harness/harness_util.cpp
    tools/nr_harness/parity_compare.cpp
    tools/nr_harness/sr_test.cpp
  )
  studio_apply_warnings(studio_nr_harness)
  target_compile_features(studio_nr_harness PRIVATE cxx_std_20)
  target_compile_definitions(studio_nr_harness PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_link_libraries(studio_nr_harness PRIVATE studio_gfx studio_ngx studio_parity)
  add_dependencies(studio_nr_harness studio_shader_test_pattern
    studio_shader_parity_encode studio_shader_parity_decode)

  # NR stacking probe: several Feature-18 handles on one snippet session.
  add_executable(studio_nr_probe
    tools/nr_probe/main.cpp
    tools/nr_harness/harness_util.cpp
  )
  studio_apply_warnings(studio_nr_probe)
  target_compile_features(studio_nr_probe PRIVATE cxx_std_20)
  target_compile_definitions(studio_nr_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_link_libraries(studio_nr_probe PRIVATE studio_gfx studio_ngx)

  # Phase 6: DLSSG truth harness + WASAPI audio probe.
  add_executable(studio_fg_harness
    tools/fg_harness/main.cpp
    tools/fg_harness/fg_test.cpp
    tools/fg_harness/audio_test.cpp
    tools/nr_harness/harness_util.cpp
  )
  studio_apply_warnings(studio_fg_harness)
  target_compile_features(studio_fg_harness PRIVATE cxx_std_20)
  target_compile_definitions(studio_fg_harness PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_fg_harness PRIVATE studio_gfx studio_ngx ole32 mmdevapi avrt)
endif()

# YUV→RGB shader is shared between the media pipeline and the harness.
studio_add_compute_shader(studio_shader_yuv_to_rgb YuvToLinearRgb)
studio_add_compute_shader_variant(studio_shader_p210_input YuvToLinearRgb P210ToLinearRgb STUDIO_P210)
studio_add_compute_shader(studio_shader_rgb_to_linear RgbToLinear)
studio_add_compute_shader(studio_shader_color_grade ColorGradePass)
# 纹理 / 清晰度 / 去朦胧: block statistics, blur, apply (ColorDetailPass).
studio_add_compute_shader(studio_shader_color_detail_reduce ColorDetailReduce)
studio_add_compute_shader(studio_shader_color_detail_blur ColorDetailBlur)
studio_add_compute_shader(studio_shader_color_detail_apply ColorDetailApply)
studio_add_compute_shader(studio_shader_yuy2_to_linear Yuy2ToLinear)
studio_add_compute_shader(studio_shader_packed_capture PackedCaptureToLinear)
studio_add_compute_shader_variant(studio_shader_y210_input PackedCaptureToLinear Y210ToLinearRgb STUDIO_Y210)
add_dependencies(studio_shader_rgb_to_linear studio_shader_yuy2_to_linear)
# ScaleBlit: working frame -> swapchain backbuffer (Phase 6 present path).
studio_add_compute_shader(studio_shader_scale_blit ScaleBlit)
# Smart SR: descale (inverse of a source's own bilinear upscale) and render detection probes.
studio_add_compute_shader(studio_shader_smart_sr_reduce SmartSrReduce)
studio_add_compute_shader(studio_shader_smart_sr_probe_reduce SmartSrProbeReduce)
studio_add_compute_shader(studio_shader_smart_sr_probe_residual SmartSrProbeResidual)
studio_add_nis_shaders(studio_shader_nis)
enable_testing()
add_test(NAME studio_dlssg_lite_policy_tests COMMAND studio_dlssg_lite_policy_tests)

add_subdirectory(tests/hdmi-bitstream)
add_subdirectory(tests/screenshot-alpha)
studio_add_compute_shader(studio_shader_effect_exclusion EffectExclusion)
# Live HUD Lock (ported from PushFPS, GPL-3.0-or-later): per-pixel HUD mask and compose.
studio_add_compute_shader(studio_shader_subtitle_hold PushOverlay)
studio_add_compute_shader(studio_shader_subtitle_hold_fill PushOverlayFill)
studio_add_compute_shader(studio_shader_subtitle_hold_compose PushOverlayCompose)
studio_add_compute_shader(studio_shader_hud_lock_update HudLockUpdate)
studio_add_compute_shader(studio_shader_hud_lock_mask HudLockMask)
studio_add_compute_shader(studio_shader_hud_lock_inpaint HudLockInpaint)
studio_add_compute_shader(studio_shader_hud_lock_dynamic HudLockDynamic)
studio_add_compute_shader(studio_shader_hud_lock_fill HudLockFill)
studio_add_compute_shader(studio_shader_hud_lock_compose HudLockCompose)
studio_add_compute_shader(studio_shader_hud_vfg_layout HudLockVfgLayout)
studio_add_compute_shader(studio_shader_hud_vfg_compose HudLockVfgCompose)
studio_add_compute_shader(studio_shader_hud_protect_motion HudProtectMotion)
studio_add_compute_shader(studio_shader_hud_protect_detect HudProtectDetect)
studio_add_compute_shader(studio_shader_hud_protect_repair HudProtectRepair)
studio_add_compute_shader(studio_shader_hud_protect_flow HudProtectFlow)
studio_add_compute_shader(studio_shader_hud_protect_compose HudProtectCompose)
studio_add_compute_shader(studio_shader_border_guard_history BorderGuardHistory)
studio_add_compute_shader(studio_shader_border_guard_fast_luma BorderGuardFastLuma)
studio_add_compute_shader(studio_shader_border_guard_fast_flow BorderGuardFastFlow)
studio_add_compute_shader(studio_shader_border_guard_edge_vel BorderGuardEdgeVel)
studio_add_compute_shader(studio_shader_border_guard_splat BorderGuardSplat)
studio_add_compute_shader(studio_shader_border_guard_resolve BorderGuardResolve)
studio_add_compute_shader(studio_shader_fg_anti_flicker_reduce_real FgAntiFlickerReduceReal)
studio_add_compute_shader(studio_shader_fg_anti_flicker_usm_reduce FgAntiFlickerUsmReduce)
studio_add_compute_shader(studio_shader_fg_anti_flicker_conserve FgAntiFlickerConserve)
# Nv12Upload: byte buffer -> luma/chroma planes (copy-free upload path).
studio_add_compute_shader(studio_shader_nv12_upload Nv12Upload)
# PresentBlit: fullscreen-triangle pixel blit onto flip-model back buffers.
studio_add_graphics_shader_pair(studio_shader_present_blit PresentBlit)
studio_add_graphics_shader_pair(studio_shader_fullscreen_frame_stats FullscreenFrameStats)
studio_add_graphics_shader_pair(studio_shader_overlay_composite OverlayComposite)
studio_add_compute_shader(studio_shader_present_motion PresentMotion)
studio_add_pixel_shader_variant(studio_shader_adaptive_blit PresentBlit PresentAdaptive_ps STUDIO_ADAPTIVE_WIDTH)
studio_add_compute_shader_variant(studio_shader_adaptive_motion PresentMotion PresentAdaptiveMotion STUDIO_ADAPTIVE_WIDTH)
studio_add_compute_shader(studio_shader_hdr_coverage HdrCurveCoverage)
studio_add_compute_shader(studio_shader_console_aim_luma ConsoleAimLuma)
# NvofDensify: SHORT2 S10.5 raw flow -> workingExtent float2 + confidence.
studio_add_compute_shader(studio_shader_nvof_densify NvofDensify)
studio_add_compute_shader(studio_shader_nr_downsample NrDownsample)
studio_add_compute_shader(studio_shader_nr_downsample_encode NrDownsampleEncode)
studio_add_compute_shader(studio_shader_nr_downsample_encode_2x NrDownsampleEncode2x)
studio_add_compute_shader_variant(studio_shader_nr_downsample_encode_3_to_2 NrDownsampleEncode NrDownsampleEncode3To2 STUDIO_REDUCE_3_TO_2)
studio_add_compute_shader(studio_shader_nr_residual NrResidualComposite)
studio_add_compute_shader(studio_shader_nr_temporal NrTemporal)
studio_add_compute_shader(studio_shader_nr_temporal_reduce NrTemporalReduce)
# Stage-5 output stabiliser (anti-flicker, default off).
studio_add_compute_shader(studio_shader_nr_hold NrHold)
# NR inference reuse (realtime preview only, default off).
studio_add_compute_shader(studio_shader_nr_reuse_compose NrReuseCompose)
studio_add_compute_shader(studio_shader_nr_reuse_warp NrReuseWarp)
studio_add_compute_shader(studio_shader_flow_adapt FlowAdapt)
studio_add_compute_shader(studio_shader_flow_refine FlowRefine)
studio_add_compute_shader(studio_shader_flow_fill FlowFill)
studio_add_compute_shader(studio_shader_flow_claim FlowClaim)
# sub-pixel Lucas-Kanade refinement of the refined + filled flow.
studio_add_compute_shader(studio_shader_flow_subpixel FlowSubpixel)
studio_add_compute_shader(studio_shader_nr_motion_median NrMotionMedian)
# VfgShotChange: per-pair shot-change test for VFG (replaces the SDK's automatic one).
studio_add_compute_shader(studio_shader_vfg_shot_change VfgShotChange)
# VFG DirectML + HLSL backend ("性能优化版"; AMD 0x1002 & NVIDIA 0x10DE).
studio_add_compute_shader(studio_shader_vfg_amd_preprocess VfgAmdPreprocess)
studio_add_compute_shader(studio_shader_vfg_amd_window_cross_attn VfgAmdWindowCrossAttn)
studio_add_compute_shader(studio_shader_vfg_amd_flow_mid_warp VfgAmdFlowMidWarp)
studio_add_compute_shader(studio_shader_vfg_amd_final_merge VfgAmdFinalMerge)
studio_add_compute_shader(studio_shader_vfg_amd_shot_change VfgAmdShotChange)
studio_add_compute_shader(studio_shader_vfg_amd_med_preprocess VfgAmdMedPreprocess)
studio_add_compute_shader(studio_shader_vfg_amd_med_mid_warp VfgAmdMedMidWarp)
studio_add_compute_shader(studio_shader_vfg_amd_med_final_warp VfgAmdMedFinalWarp)
studio_add_compute_shader(studio_shader_vfg_amd_med_window_attn VfgAmdMedWindowAttn)
studio_add_compute_shader(studio_shader_vfg_amd_med_exact_gelu VfgAmdMedExactGelu)
studio_add_compute_shader_sm66(studio_shader_vfg_amd_high_dw_gelu VfgAmdHighDwGelu)
studio_add_compute_shader_sm66(studio_shader_vfg_amd_window_cross_attn_compact VfgAmdWindowCrossAttnCompact)
studio_add_compute_shader_sm66(studio_shader_vfg_amd_final_merge_direct VfgAmdFinalMergeDirect)
studio_add_compute_shader_sm66(studio_shader_vfg_amd_flow_mid_warp_slot VfgAmdFlowMidWarpSlot)
studio_add_compute_shader_sm66(studio_shader_vfg_amd_med_window_attn_sm66 VfgAmdMedWindowAttnSm66)
# RIFE (RifeDmlBackend): colour <-> planar model tensors.
studio_add_compute_shader(studio_shader_rife_pack RifePack)
studio_add_compute_shader(studio_shader_rife_unpack RifeUnpack)
studio_add_compute_shader(studio_shader_rife_shot_change RifeShotChange)
studio_add_compute_shader(studio_shader_rgb_nv12 RgbToNv12)
studio_add_compute_shader_variant(studio_shader_record_hud RgbToNv12 RecordHudNv12 STUDIO_RECORD_HUD)
studio_add_compute_shader(studio_shader_virtual_camera_nv12 VirtualCameraNv12)

# ---------------------------------------------------------------------------
# studio_parity: RenoDX-equivalent codec reference (CPU golden + shaders later).
# The CPU reference has no D3D12 dependency, so it builds unconditionally.
# ---------------------------------------------------------------------------
add_library(studio_parity STATIC
  src/parity/RenoDxParityCodec.cpp
)
studio_apply_warnings(studio_parity)
target_compile_features(studio_parity PUBLIC cxx_std_20)
target_link_libraries(studio_parity PUBLIC studio_base)

add_executable(studio_parity_tests
  tests/unit/ParityCpuReference.cpp
)
studio_apply_warnings(studio_parity_tests)
target_compile_features(studio_parity_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_parity_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(studio_parity_tests PRIVATE studio_parity)

add_executable(studio_unified_tests
  tests/unit/UnifiedContractTests.cpp
)
studio_apply_warnings(studio_unified_tests)
target_compile_features(studio_unified_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_unified_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(studio_unified_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(studio_unified_tests PRIVATE d3d12 studio_gfx studio_ngx)

# Guidance product library (Playbook R3/R4): providers produce the unified
# GuidanceFrame. First real member: ZeroGuidanceProvider (honest fallback).
# NvofGuidanceProvider moves in from player_probe during R3.2.
add_library(studio_guidance STATIC
  src/guidance/ZeroGuidanceProvider.cpp
)
studio_apply_warnings(studio_guidance)
target_compile_options(studio_guidance PRIVATE /WX-)
target_compile_features(studio_guidance PRIVATE cxx_std_20)
target_compile_definitions(studio_guidance PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(studio_guidance PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(studio_guidance PUBLIC studio_pipeline studio_gfx studio_base d3d12 dxgi dxguid)

add_executable(studio_guidance_tests
  tests/integration/GuidanceProviderTests.cpp
)
studio_apply_warnings(studio_guidance_tests)
target_compile_options(studio_guidance_tests PRIVATE /WX-)
target_compile_features(studio_guidance_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_guidance_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(studio_guidance_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(studio_guidance_tests PRIVATE studio_guidance)

# Pipeline product library (Playbook R2/R3): data contracts + reset coordinator.
# Grows in R3 as the real GPU graph migrates out of the probes.
add_library(studio_pipeline STATIC
  src/pipeline/ResetCoordinator.cpp
  src/pipeline/ColorGradeTables.cpp
  src/pipeline/ColorGradeInstance.cpp
  src/pipeline/ColorDetailPass.cpp
  src/pipeline/AntiAliasPass.cpp
  src/pipeline/SmaaLookupTables.cpp
  src/pipeline/NrInstance.cpp
  src/pipeline/AmdHipPreflight.cpp
  src/pipeline/LmxxfNrBackend.cpp
  src/pipeline/Rdna3NrBackend.cpp
  src/pipeline/VfgBackend.cpp
  src/pipeline/VfgAmdDmlBackend.cpp
  src/pipeline/VfgDmlGraphBuilder.cpp
  src/pipeline/VfgEma32OnnxBuilder.cpp
  src/pipeline/VfgMediumOnnxBuilder.cpp
  src/pipeline/VfgAmpereCompat.cpp
  src/pipeline/VfgFlowScalePatch.cpp
  src/pipeline/VfxSrBackend.cpp
)
studio_apply_warnings(studio_pipeline)
# FFmpeg/NVOF headers are third-party: /WX stays off for this target.
target_compile_options(studio_pipeline PRIVATE /WX-)
target_compile_features(studio_pipeline PRIVATE cxx_std_20)
target_compile_definitions(studio_pipeline PUBLIC
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
target_include_directories(studio_pipeline PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(STUDIO_CUDA_DRIVER_INCLUDE_DIR "" CACHE PATH "External CUDA driver headers for native VFG (never vendored)")
if(EXISTS "${STUDIO_CUDA_DRIVER_INCLUDE_DIR}/cuda.h")
  target_include_directories(studio_pipeline PRIVATE "${STUDIO_CUDA_DRIVER_INCLUDE_DIR}")
  target_compile_definitions(studio_pipeline PRIVATE STUDIO_HAVE_CUDA_DRIVER_HEADERS=1)
endif()
if(EXISTS "${STUDIO_ORT_DML_ROOT}/ort/build/native/include/dml_provider_factory.h" AND EXISTS "${STUDIO_ORT_DML_ROOT}/dml/include/DirectML.h")
  target_include_directories(studio_pipeline PRIVATE "${STUDIO_ORT_DML_ROOT}/ort/build/native/include" "${STUDIO_ORT_DML_ROOT}/dml/include")
  target_compile_definitions(studio_pipeline PRIVATE STUDIO_HAS_VFG_AMD_DML=1)
else()
  message(STATUS "ONNX Runtime DirectML headers not found at ${STUDIO_ORT_DML_ROOT}; AMD VFG DirectML is unavailable in this build")
endif()
target_link_libraries(studio_pipeline PUBLIC studio_base studio_gfx d3d12 dxgi dxguid d3dcompiler bcrypt)
add_dependencies(studio_pipeline studio_shader_rdna3_nr_decode)

# Optional independent RX7000 network worker. All third-party source and runtime
# assets remain external; only our host and reproducible preparation script live here.
set(STUDIO_RDNA3_NETWORK_SOURCE_DIR "" CACHE PATH "Prepared external RedDuke network source (MIT)")
if(EXISTS "${STUDIO_RDNA3_NETWORK_SOURCE_DIR}/runtime/core/network.cpp")
  add_executable(studio_amd_nr_worker src/pipeline/Rdna3NrWorker.cpp "${STUDIO_RDNA3_NETWORK_SOURCE_DIR}/runtime/core/network.cpp")
  target_include_directories(studio_amd_nr_worker PRIVATE include "${STUDIO_RDNA3_NETWORK_SOURCE_DIR}")
  target_compile_features(studio_amd_nr_worker PRIVATE cxx_std_20)
  target_compile_definitions(studio_amd_nr_worker PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
  target_compile_options(studio_amd_nr_worker PRIVATE /utf-8 /WX-)
  target_link_libraries(studio_amd_nr_worker PRIVATE d3d12 dxgi dxguid version)
endif()
add_executable(studio_amd_nr_test_worker src/pipeline/Rdna3NrWorker.cpp)
add_executable(studio_rdna3_worker_diagnostics_tests tests/integration/Rdna3WorkerDiagnosticsTests.cpp)
target_include_directories(studio_rdna3_worker_diagnostics_tests PRIVATE include)
target_compile_features(studio_rdna3_worker_diagnostics_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_rdna3_worker_diagnostics_tests PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
add_executable(studio_rdna3_hip_devices_tests tests/integration/Rdna3HipDevicesTests.cpp)
target_include_directories(studio_rdna3_hip_devices_tests PRIVATE include)
target_compile_features(studio_rdna3_hip_devices_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_rdna3_hip_devices_tests PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_link_libraries(studio_rdna3_hip_devices_tests PRIVATE dxgi)
target_include_directories(studio_amd_nr_test_worker PRIVATE include)
target_compile_features(studio_amd_nr_test_worker PRIVATE cxx_std_20)
target_compile_definitions(studio_amd_nr_test_worker PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN STUDIO_RDNA3_CONTRACT_WORKER=1)
target_compile_options(studio_amd_nr_test_worker PRIVATE /utf-8 /WX-)
target_link_libraries(studio_amd_nr_test_worker PRIVATE d3d12 dxgi dxguid)
add_executable(studio_rdna3_nr_contract_tests tests/integration/Rdna3NrContractTests.cpp)
target_include_directories(studio_rdna3_nr_contract_tests PRIVATE include)
target_compile_features(studio_rdna3_nr_contract_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_rdna3_nr_contract_tests PRIVATE NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
target_link_libraries(studio_rdna3_nr_contract_tests PRIVATE studio_pipeline studio_parity)
add_dependencies(studio_rdna3_nr_contract_tests studio_shader_rdna3_nr_decode)
add_library(studio_lmxxf_fake_runtime SHARED tests/unit/LmxxfNrFakeRuntime.cpp)
target_compile_features(studio_lmxxf_fake_runtime PRIVATE cxx_std_20)
target_compile_definitions(studio_lmxxf_fake_runtime PRIVATE LMXXF_NR_RUNTIME_EXPORTS NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(studio_lmxxf_fake_runtime PRIVATE d3d12 dxgi dxguid)
set_target_properties(studio_lmxxf_fake_runtime PROPERTIES OUTPUT_NAME LmxxfNrRuntime RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lmxxf-test-runtime")
add_library(studio_lmxxf_fake_original_runtime SHARED tests/unit/LmxxfNrFakeRuntime.cpp)
target_compile_features(studio_lmxxf_fake_original_runtime PRIVATE cxx_std_20)
target_compile_definitions(studio_lmxxf_fake_original_runtime PRIVATE LMXXF_NR_RUNTIME_EXPORTS NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_TEST_MODEL_MODE=1)
target_link_libraries(studio_lmxxf_fake_original_runtime PRIVATE d3d12 dxgi dxguid)
set_target_properties(studio_lmxxf_fake_original_runtime PROPERTIES OUTPUT_NAME LmxxfNrRuntime-Original RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lmxxf-test-runtime")
add_executable(studio_lmxxf_nr_tests tests/unit/LmxxfNrTests.cpp)
target_compile_features(studio_lmxxf_nr_tests PRIVATE cxx_std_20)
target_link_libraries(studio_lmxxf_nr_tests PRIVATE studio_pipeline)
add_dependencies(studio_lmxxf_nr_tests studio_lmxxf_fake_runtime studio_lmxxf_fake_original_runtime)
# Issue 88: the AMD HIP self-test child, its class ladder and its result lines.
add_executable(studio_amd_hip_preflight_tests tests/unit/AmdHipPreflightTests.cpp)
target_compile_features(studio_amd_hip_preflight_tests PRIVATE cxx_std_20)
target_link_libraries(studio_amd_hip_preflight_tests PRIVATE studio_pipeline)
add_executable(studio_lmxxf_runtime_metadata_tests tests/integration/LmxxfNrRuntimeMetadataTests.cpp)
target_compile_features(studio_lmxxf_runtime_metadata_tests PRIVATE cxx_std_20)
target_link_libraries(studio_lmxxf_runtime_metadata_tests PRIVATE studio_pipeline)
add_dependencies(studio_pipeline studio_shader_color_grade studio_shader_color_detail_reduce studio_shader_color_detail_blur studio_shader_color_detail_apply)
# Spatial anti-aliasing (#53): FXAA / SMAA / MLAA ported from SAOG0721/Magpie
# d687997 (sources and notices: THIRD_PARTY_NOTICES.md). Quality tiers of one
# source are separate .dxil variants.
studio_add_compute_shader(studio_shader_video_denoise VideoDenoise)
add_dependencies(studio_pipeline studio_shader_video_denoise)
studio_add_compute_shader(studio_shader_aa_luma AaLuma)
studio_add_compute_shader_variant(studio_shader_aa_fxaa3 AaFxaa AaFxaa3 FXAA_PRESET=3)
studio_add_compute_shader_variant(studio_shader_aa_fxaa4 AaFxaa AaFxaa4 FXAA_PRESET=4)
studio_add_compute_shader_variant(studio_shader_aa_fxaa5 AaFxaa AaFxaa5 FXAA_PRESET=5)
studio_add_compute_shader(studio_shader_aa_smaa_edges AaSmaaEdges)
studio_add_compute_shader_variant(studio_shader_aa_smaa_weights_low AaSmaaWeights AaSmaaWeightsLow SMAA_PRESET_LOW)
studio_add_compute_shader_variant(studio_shader_aa_smaa_weights_medium AaSmaaWeights AaSmaaWeightsMedium SMAA_PRESET_MEDIUM)
studio_add_compute_shader_variant(studio_shader_aa_smaa_weights_high AaSmaaWeights AaSmaaWeightsHigh SMAA_PRESET_HIGH)
studio_add_compute_shader_variant(studio_shader_aa_smaa_weights_ultra AaSmaaWeights AaSmaaWeightsUltra SMAA_PRESET_ULTRA)
studio_add_compute_shader(studio_shader_aa_smaa_blend AaSmaaBlend)
studio_add_compute_shader(studio_shader_aa_temporal AaTemporalResolve)
studio_add_compute_shader(studio_shader_aa_mlaa_edges AaMlaaEdges)
studio_add_compute_shader(studio_shader_aa_mlaa_counts AaMlaaCounts)
studio_add_compute_shader(studio_shader_aa_mlaa_blend AaMlaaBlend)
# DLAA in HDR: adds the input's out-of-BT.709 part back to the DLSS result.
studio_add_compute_shader(studio_shader_dlaa_hdr_restore DlaaHdrRestore)
studio_add_compute_shader(studio_shader_amd_pyr_luma AmdPyrLuma)
studio_add_compute_shader(studio_shader_amd_pyr_down AmdPyrDown)
studio_add_compute_shader(studio_shader_amd_phase_fft AmdPhaseFft)
studio_add_compute_shader(studio_shader_amd_phase_cross AmdPhaseCross)
studio_add_compute_shader(studio_shader_amd_phase_argmax AmdPhaseArgmax)
studio_add_compute_shader(studio_shader_amd_win_search AmdWinSearch)
studio_add_compute_shader(studio_shader_amd_flow_final AmdFlowFinal)
studio_add_compute_shader(studio_shader_amd_plane_fit AmdPlaneFit)
studio_add_compute_shader(studio_shader_amd_plane_expand AmdPlaneExpand)
studio_add_compute_shader(studio_shader_amd_object_win_search AmdObjectWinSearch)
studio_add_compute_shader(studio_shader_amd_object_flow_final AmdObjectFlowFinal)
studio_add_compute_shader(studio_shader_amd_object_plane_fit AmdObjectPlaneFit)
studio_add_compute_shader(studio_shader_amd_object_plane_expand AmdObjectPlaneExpand)
studio_add_compute_shader(studio_shader_amd_thin_grow AmdThinGrow)
studio_add_compute_shader(studio_shader_amd_motion_blur AmdMotionBlur)
studio_add_compute_shader(studio_shader_amd_xess_depth AmdXessDepth)
add_dependencies(studio_pipeline studio_shader_aa_luma studio_shader_aa_fxaa3 studio_shader_aa_fxaa4 studio_shader_aa_fxaa5
  studio_shader_aa_smaa_edges studio_shader_aa_smaa_weights_low studio_shader_aa_smaa_weights_medium
  studio_shader_aa_smaa_weights_high studio_shader_aa_smaa_weights_ultra studio_shader_aa_smaa_blend studio_shader_aa_temporal
  studio_shader_aa_mlaa_edges studio_shader_aa_mlaa_counts studio_shader_aa_mlaa_blend studio_shader_dlaa_hdr_restore)

# Header-only PCM gain checks do not need audio hardware, Qt or GPU runtimes.
add_executable(studio_audio_gain_tests tests/unit/AudioGainTests.cpp)
target_compile_features(studio_audio_gain_tests PRIVATE cxx_std_20)
target_include_directories(studio_audio_gain_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
studio_apply_warnings(studio_audio_gain_tests)

add_executable(studio_pipeline_tests
  tests/unit/PipelineContractTests.cpp
)
studio_apply_warnings(studio_pipeline_tests)
target_compile_features(studio_pipeline_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_pipeline_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(studio_pipeline_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(studio_pipeline_tests PRIVATE studio_pipeline)
add_executable(studio_vfg_gpu_tests tests/integration/VfgGpuTests.cpp)
target_compile_features(studio_vfg_gpu_tests PRIVATE cxx_std_20)
target_link_libraries(studio_vfg_gpu_tests PRIVATE studio_pipeline)
add_executable(studio_vfg_amd_dml_tests tests/integration/VfgAmdDmlTests.cpp src/engine/PresetLibrary.cpp src/engine/EffectChain.cpp src/engine/PresetStore.cpp)
target_compile_features(studio_vfg_amd_dml_tests PRIVATE cxx_std_20)
target_link_libraries(studio_vfg_amd_dml_tests PRIVATE studio_pipeline)
target_link_options(studio_vfg_amd_dml_tests PRIVATE /STACK:33554432)
target_include_directories(studio_vfg_amd_dml_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(studio_vfg_amd_dml_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
add_executable(studio_vfg_dml_bench tests/integration/VfgDmlBench.cpp)
target_compile_features(studio_vfg_dml_bench PRIVATE cxx_std_20)
target_link_libraries(studio_vfg_dml_bench PRIVATE studio_pipeline)
target_link_options(studio_vfg_dml_bench PRIVATE /STACK:33554432)
target_include_directories(studio_vfg_dml_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(studio_vfg_dml_bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
add_executable(studio_vfg_ampere_tests tests/unit/VfgAmpereTests.cpp)
target_compile_features(studio_vfg_ampere_tests PRIVATE cxx_std_20)
target_compile_options(studio_vfg_ampere_tests PRIVATE /utf-8)
target_link_libraries(studio_vfg_ampere_tests PRIVATE studio_pipeline)

add_executable(studio_scene_tests
  tests/unit/SceneCadenceTests.cpp
  src/core/SceneCadenceAnalyzer.cpp
)
studio_apply_warnings(studio_scene_tests)
target_compile_features(studio_scene_tests PRIVATE cxx_std_20)
target_compile_definitions(studio_scene_tests PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_include_directories(studio_scene_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

# Standalone scene analyzer tool (phase5 gate expects studio_scene_analyzer.exe).
if(STUDIO_FFMPEG_ROOT AND EXISTS "${STUDIO_FFMPEG_ROOT}/include/libavformat/avformat.h")
  add_executable(studio_scene_analyzer
    tools/scene_analyzer/main.cpp
    src/core/SceneCadenceAnalyzer.cpp
  )
  studio_apply_warnings(studio_scene_analyzer)
  target_compile_options(studio_scene_analyzer PRIVATE /WX-)
  target_compile_features(studio_scene_analyzer PRIVATE cxx_std_20)
  target_compile_definitions(studio_scene_analyzer PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(studio_scene_analyzer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_scene_analyzer PRIVATE studio_media studio_base)
endif()

# NVOF probe tool (phase5 gate expects studio_nvof_probe.exe).
set(STUDIO_NVOF_SDK_ROOT "" CACHE PATH "NVIDIA Optical Flow SDK root")
if(STUDIO_NVOF_SDK_ROOT AND EXISTS "${STUDIO_NVOF_SDK_ROOT}/NvOFInterface/nvOpticalFlowCommon.h")
  # Reusable NVOF D3D12 session (Phase 6 motion guidance for DLSSG).
  add_library(studio_nvof STATIC src/ngx/NvOfSession.cpp)
  studio_apply_warnings(studio_nvof)
  target_compile_features(studio_nvof PUBLIC cxx_std_20)
  target_include_directories(studio_nvof PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    "${STUDIO_NVOF_SDK_ROOT}/NvOFInterface"
    "${STUDIO_NVOF_SDK_ROOT}/Common/NvOFBase")
  target_link_libraries(studio_nvof PUBLIC studio_base studio_gfx)

  add_executable(studio_nvof_probe tools/nvof_probe/main.cpp)

  # s9-A3: table-driven null-argument fault injection for NvOfSession.
  add_executable(studio_nvof_fault_inject tools/nvof_fault_inject/main.cpp)
  studio_apply_warnings(studio_nvof_fault_inject)
  target_compile_options(studio_nvof_fault_inject PRIVATE /WX-)
  target_compile_features(studio_nvof_fault_inject PRIVATE cxx_std_20)
  target_compile_definitions(studio_nvof_fault_inject PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_nvof_fault_inject PRIVATE studio_gfx studio_nvof)
  studio_apply_warnings(studio_nvof_probe)
  target_compile_options(studio_nvof_probe PRIVATE /WX-)
  target_compile_features(studio_nvof_probe PRIVATE cxx_std_20)
  target_compile_definitions(studio_nvof_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(studio_nvof_probe PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    "${STUDIO_NVOF_SDK_ROOT}/NvOFInterface"
    "${STUDIO_NVOF_SDK_ROOT}/Common/NvOFBase")
  target_link_libraries(studio_nvof_probe PRIVATE studio_gfx studio_base)
else()
  # Allow AMD / cross-vendor builds without the NVIDIA Optical Flow SDK.
  add_library(studio_nvof STATIC src/ngx/NvOfSessionStub.cpp)
  studio_apply_warnings(studio_nvof)
  target_compile_features(studio_nvof PUBLIC cxx_std_20)
  target_include_directories(studio_nvof PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_nvof PUBLIC studio_base studio_gfx)
endif()

# Resolve FFmpeg before any consumer, including the shared enhancement graph.
if(STUDIO_FFMPEG_ROOT AND EXISTS "${STUDIO_FFMPEG_ROOT}/include/libavformat/avformat.h")
  list(APPEND CMAKE_MODULE_PATH "${STUDIO_FFMPEG_ROOT}/share/ffmpeg")
  find_package(FFMPEG REQUIRED)
endif()

# EnhanceGraph (the real GPU chain) needs the NGX + NVOF backends; wire it
# into studio_pipeline only when both exist so bare contract builds still work.
if(TARGET studio_ngx AND TARGET studio_nvof AND STUDIO_FFMPEG_ROOT)
  target_sources(studio_pipeline PRIVATE src/pipeline/EnhanceGraph.cpp src/pipeline/AmdFlowPyramid.cpp src/pipeline/NisScaler.cpp src/pipeline/HudLock.cpp src/pipeline/SubtitleHold.cpp src/pipeline/HudProtect.cpp src/pipeline/BorderGuard.cpp src/pipeline/FgAntiFlicker.cpp src/pipeline/NrTemporalPass.cpp src/pipeline/NrHoldPass.cpp src/pipeline/NrReusePass.cpp src/core/SceneCadenceAnalyzer.cpp)
  target_include_directories(studio_pipeline PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_pipeline PRIVATE studio_ngx studio_nvof ${FFMPEG_LIBRARIES})
  add_dependencies(studio_pipeline
    studio_shader_yuv_to_rgb studio_shader_rgb_to_linear studio_shader_parity_encode
    studio_shader_parity_decode studio_shader_scale_blit studio_shader_nis studio_shader_smart_sr_reduce studio_shader_smart_sr_probe_reduce studio_shader_smart_sr_probe_residual
    studio_shader_hdr_amd_nr_encode studio_shader_hdr_amd_nr_restore
    studio_shader_nv12_upload studio_shader_nvof_densify studio_shader_packed_capture studio_shader_p210_input studio_shader_y210_input
    studio_shader_amd_pyr_luma studio_shader_amd_pyr_down studio_shader_amd_phase_fft studio_shader_amd_phase_cross
    studio_shader_amd_phase_argmax studio_shader_amd_win_search studio_shader_amd_flow_final studio_shader_amd_plane_fit studio_shader_amd_plane_expand
    studio_shader_amd_object_win_search studio_shader_amd_object_flow_final
    studio_shader_amd_object_plane_fit studio_shader_amd_object_plane_expand
    studio_shader_amd_thin_grow studio_shader_amd_motion_blur studio_shader_amd_xess_depth)
endif()

# ---------------------------------------------------------------------------
# studio_media: FFmpeg demux/decode (Phase 3). Links only the Playbook 3.4
# dependency set from the pinned vcpkg install.
# ---------------------------------------------------------------------------
if(STUDIO_FFMPEG_ROOT AND EXISTS "${STUDIO_FFMPEG_ROOT}/include/libavformat/avformat.h")
  add_library(studio_media STATIC
    src/media/FFmpegDemuxer.cpp
    src/media/DemuxSession.cpp
    src/media/FFmpegVideoDecoder.cpp
    src/media/FFmpegDeinterlacer.cpp
    src/media/FfmpegLog.cpp
  )
  studio_apply_warnings(studio_media)
  # FFmpeg headers are third-party; /WX stays off for this target
  # (Playbook 5.3: never let third-party headers block the build).
  target_compile_options(studio_media PRIVATE /WX-)
  target_compile_features(studio_media PUBLIC cxx_std_20)
  # d3d11: the HEVC hardware path decodes on a private D3D11VA device and shares
  # the surfaces with the D3D12 graph as NT handles.
  target_link_libraries(studio_media PUBLIC studio_base studio_gfx d3d11 bcrypt winhttp)
  if(STUDIO_ENABLE_DEINTERLACE)
    if(NOT EXISTS "${STUDIO_FFMPEG_ROOT}/include/libavfilter/avfilter.h")
      message(FATAL_ERROR "Deinterlacing requires the filter prefix; run scripts/ffmpeg/build-deinterlace-module.py and set STUDIO_FFMPEG_ROOT to its prefix (or explicitly disable STUDIO_ENABLE_DEINTERLACE).")
    endif()
    target_compile_definitions(studio_media PRIVATE STUDIO_ENABLE_DEINTERLACE=1)
    # A reused build tree may retain FFMPEG_INCLUDE_DIRS from the pre-filter
    # prefix. Compile against the prefix whose filter headers we just checked.
    target_include_directories(studio_media BEFORE PRIVATE "${STUDIO_FFMPEG_ROOT}/include")
  endif()
  target_include_directories(studio_media PUBLIC ${FFMPEG_INCLUDE_DIRS})
  target_link_directories(studio_media PUBLIC ${FFMPEG_LIBRARY_DIRS})
  target_link_libraries(studio_media PUBLIC ${FFMPEG_LIBRARIES})
  # libdovi (MIT): parses the RPU payload itself, including streams whose RPU sits
  # in the enhancement layer with no dovi_config record for FFmpeg to follow.
  option(STUDIO_ENABLE_LIBDOVI "Parse Dolby Vision RPU carried in enhancement-layer streams" ON)
  set(STUDIO_LIBDOVI_ROOT "" CACHE PATH "External libdovi prefix; binaries/SDK stay outside source Git")
  if(STUDIO_ENABLE_LIBDOVI)
    find_path(STUDIO_LIBDOVI_INCLUDE libdovi/rpu_parser.h HINTS "${STUDIO_LIBDOVI_ROOT}/include")
    find_library(STUDIO_LIBDOVI_LIBRARY NAMES dolby_vision.dll dovi libdovi HINTS "${STUDIO_LIBDOVI_ROOT}/lib")
    find_file(STUDIO_LIBDOVI_RUNTIME NAMES dolby_vision.dll dovi.dll libdovi.dll HINTS "${STUDIO_LIBDOVI_ROOT}/bin")
    if(NOT STUDIO_LIBDOVI_INCLUDE OR NOT STUDIO_LIBDOVI_LIBRARY OR NOT STUDIO_LIBDOVI_RUNTIME)
      message(FATAL_ERROR "libdovi enabled: provide STUDIO_LIBDOVI_ROOT with matching include/lib/bin; see docs/PR_INTEGRATION_PLAN_2026-11-18.md. Explicitly disable STUDIO_ENABLE_LIBDOVI only for a reduced developer build.")
    endif()
    add_library(studio_libdovi INTERFACE)
    target_include_directories(studio_libdovi INTERFACE "${STUDIO_LIBDOVI_INCLUDE}")
    # Keep link.exe response files free of non-ANSI dependency paths.
    configure_file("${STUDIO_LIBDOVI_LIBRARY}" "${CMAKE_CURRENT_BINARY_DIR}/studio-libdovi.lib" COPYONLY)
    target_link_libraries(studio_libdovi INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/studio-libdovi.lib")
    target_compile_definitions(studio_libdovi INTERFACE STUDIO_HAVE_LIBDOVI=1)
    target_link_libraries(studio_media PUBLIC studio_libdovi)
    message(STATUS "libdovi external runtime: ${STUDIO_LIBDOVI_RUNTIME}")
  endif()

  add_executable(studio_media_probe
    tools/media_probe/main.cpp
    tools/nr_harness/harness_util.cpp
  )
  studio_apply_warnings(studio_media_probe)
  target_compile_options(studio_media_probe PRIVATE /WX-)
  target_compile_features(studio_media_probe PRIVATE cxx_std_20)
  target_compile_definitions(studio_media_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_link_libraries(studio_media_probe PRIVATE studio_media studio_gfx studio_ngx studio_parity psapi)
  add_dependencies(studio_media_probe studio_shader_yuv_to_rgb)

  # studio_sinks: product output sinks (Playbook R3). First member is the
  # WASAPI audio sink extracted verbatim from player_probe; D3D12PresentSink
  # currently lives in studio_gfx and moves here when the migration completes.
  add_library(studio_sinks STATIC
    src/sink/WasapiAudioSink.cpp
    src/sink/CaptureAudioSession.cpp
    src/sink/CaptureAudioDsp.cpp
    src/sink/BitstreamAudio.cpp
    src/sink/BitstreamAudioSink.cpp
    src/sink/HdmiBitstreamOutput.cpp
    src/sink/Iec61937Burst.cpp
    src/sink/ImageExportSink.cpp
    src/sink/NvencD3D12Encoder.cpp
    src/sink/NvencLiveEncoder.cpp
    src/sink/MfVideoEncoder.cpp
    src/sink/RecordingAudioTap.cpp
    src/sink/VideoEncoderFactory.cpp
    src/engine/MicrophoneCapture.cpp
  )
  studio_apply_warnings(studio_sinks)
  target_compile_options(studio_sinks PRIVATE /WX-)
  target_compile_features(studio_sinks PRIVATE cxx_std_20)
  target_compile_definitions(studio_sinks PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  set_source_files_properties(src/sink/HdmiBitstreamOutput.cpp PROPERTIES COMPILE_DEFINITIONS STUDIO_HDMI_BITSTREAM_DIAGNOSTICS)
  target_include_directories(studio_sinks PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_include_directories(studio_sinks PRIVATE ${FFMPEG_INCLUDE_DIRS})
  set(STUDIO_NVENC_HEADERS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party_local/nvidia/nv-codec-headers-13.0" CACHE PATH "NVENC 13.0 ABI headers (nv-codec-headers n13.0.19.1)")
  if(NOT EXISTS "${STUDIO_NVENC_HEADERS_ROOT}/include/ffnvcodec/nvEncodeAPI.h")
    message(FATAL_ERROR "Stage nv-codec-headers n13.0.19.1 at STUDIO_NVENC_HEADERS_ROOT; see THIRD_PARTY_NOTICES.md")
  endif()
  target_include_directories(studio_sinks PRIVATE "${STUDIO_NVENC_HEADERS_ROOT}/include")
  target_compile_definitions(studio_sinks PRIVATE STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  add_dependencies(studio_sinks studio_shader_rgb_nv12 studio_shader_record_hud)
  # studio_media: AudioPipeline reads packets from the shared network demux session (#48).
  target_link_libraries(studio_sinks PUBLIC studio_base studio_gfx studio_media ole32 windowscodecs mmdevapi avrt mfplat mfuuid mf)
  add_subdirectory(third_party/soundtouch EXCLUDE_FROM_ALL)
  target_link_libraries(studio_sinks PRIVATE ${FFMPEG_LIBRARIES} studio_soundtouch)
  if(FFMPEG_INCLUDE_DIRS)
    target_include_directories(studio_sinks PRIVATE ${FFMPEG_INCLUDE_DIRS})
  endif()

  # studio_sources: product input sources (Playbook R3/R7). MediaFileSource
  # composes studio_media; no second decode implementation exists.
  add_dependencies(studio_pipeline studio_shader_subtitle_hold studio_shader_subtitle_hold_fill studio_shader_subtitle_hold_compose studio_shader_effect_exclusion studio_shader_hud_lock_update studio_shader_hud_lock_mask studio_shader_hud_lock_inpaint studio_shader_hud_lock_dynamic studio_shader_hud_lock_fill studio_shader_hud_lock_compose studio_shader_hud_protect_motion studio_shader_hud_protect_detect studio_shader_hud_protect_repair studio_shader_hud_protect_flow studio_shader_hud_protect_compose studio_shader_border_guard_history studio_shader_border_guard_fast_luma studio_shader_border_guard_fast_flow studio_shader_border_guard_edge_vel studio_shader_border_guard_splat studio_shader_border_guard_resolve studio_shader_fg_anti_flicker_reduce_real studio_shader_fg_anti_flicker_usm_reduce studio_shader_fg_anti_flicker_conserve studio_shader_sr_resolve studio_shader_sr_resolve_2x studio_shader_nr_downsample studio_shader_nr_downsample_encode studio_shader_nr_downsample_encode_2x studio_shader_nr_residual studio_shader_nr_temporal studio_shader_nr_temporal_reduce studio_shader_nr_hold studio_shader_nr_reuse_compose studio_shader_nr_reuse_warp studio_shader_flow_adapt studio_shader_flow_refine studio_shader_flow_fill studio_shader_flow_claim studio_shader_flow_subpixel studio_shader_nr_motion_median studio_shader_vfg_shot_change studio_shader_vfg_amd_preprocess studio_shader_vfg_amd_window_cross_attn studio_shader_vfg_amd_flow_mid_warp studio_shader_vfg_amd_final_merge studio_shader_vfg_amd_shot_change studio_shader_vfg_amd_med_preprocess studio_shader_vfg_amd_med_mid_warp studio_shader_vfg_amd_med_final_warp studio_shader_vfg_amd_med_window_attn studio_shader_vfg_amd_med_exact_gelu studio_shader_vfg_amd_high_dw_gelu studio_shader_vfg_amd_window_cross_attn_compact studio_shader_vfg_amd_final_merge_direct studio_shader_vfg_amd_flow_mid_warp_slot studio_shader_vfg_amd_med_window_attn_sm66 studio_shader_rife_pack studio_shader_rife_unpack studio_shader_rife_shot_change)
  add_dependencies(studio_pipeline studio_shader_hud_vfg_layout studio_shader_hud_vfg_compose)
  add_dependencies(studio_pipeline studio_shader_nr_downsample_encode_3_to_2)
  add_library(studio_sources STATIC
    src/source/NativeCaptureSink.cpp
    src/source/MediaFileSource.cpp
    src/source/CaptureCardSource.cpp
    src/source/DeckLinkCapture.cpp
    src/source/DeckLinkDriver.cpp
    src/source/ElgatoHdrControl.cpp
    src/source/ScreenCaptureSource.cpp
    src/source/ProgramAudioTap.cpp
    src/source/VirtualDesktop.cpp
    src/source/AverMediaAudioSwitch.cpp
    src/source/AverMediaVendorAudio.cpp
    src/source/AverMediaAudioCarrier.cpp
    src/source/CaptureCompressedDecoder.cpp
    src/source/WasapiAudioInput.cpp
    src/source/MagewellCapture.cpp
  )
  studio_apply_warnings(studio_sources)
  # Optional external DeckLink SDK. Generate the official COM ABI outside the
  # source tree; Desktop Video supplies the installed COM server at run time.
  set(STUDIO_DECKLINK_SDK_DIR "" CACHE PATH "External DeckLink SDK Win IDL directory")
  if(STUDIO_DECKLINK_SDK_DIR AND NOT EXISTS "${STUDIO_DECKLINK_SDK_DIR}/DeckLinkAPI.idl")
    message(FATAL_ERROR "STUDIO_DECKLINK_SDK_DIR must contain the external Win DeckLinkAPI.idl")
  endif()
  if(STUDIO_DECKLINK_SDK_DIR AND EXISTS "${STUDIO_DECKLINK_SDK_DIR}/DeckLinkAPI.idl")
    find_program(STUDIO_MIDL_EXECUTABLE midl REQUIRED)
    set(STUDIO_DECKLINK_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/decklink-generated")
    file(MAKE_DIRECTORY "${STUDIO_DECKLINK_GENERATED}")
    file(GLOB STUDIO_DECKLINK_IDL_DEPENDS "${STUDIO_DECKLINK_SDK_DIR}/*.idl")
    add_custom_command(OUTPUT "${STUDIO_DECKLINK_GENERATED}/DeckLinkAPI_h.h"
      COMMAND "${STUDIO_MIDL_EXECUTABLE}" /nologo /env x64 /I "${STUDIO_DECKLINK_SDK_DIR}"
        /out "${STUDIO_DECKLINK_GENERATED}" /h DeckLinkAPI_h.h
        /iid DeckLinkAPI_i.c /tlb DeckLinkAPI.tlb /client none /server none
        "${STUDIO_DECKLINK_SDK_DIR}/DeckLinkAPI.idl"
      DEPENDS ${STUDIO_DECKLINK_IDL_DEPENDS} VERBATIM)
    add_custom_target(studio_decklink_abi DEPENDS "${STUDIO_DECKLINK_GENERATED}/DeckLinkAPI_h.h")
    add_dependencies(studio_sources studio_decklink_abi)
    set_source_files_properties(src/source/DeckLinkDriver.cpp PROPERTIES
      COMPILE_DEFINITIONS STUDIO_HAS_DECKLINK=1 INCLUDE_DIRECTORIES "${STUDIO_DECKLINK_GENERATED}")
    message(STATUS "DeckLink native capture ABI: ${STUDIO_DECKLINK_SDK_DIR}")
  else()
    set_source_files_properties(src/source/DeckLinkDriver.cpp PROPERTIES COMPILE_DEFINITIONS STUDIO_HAS_DECKLINK=0)
    message(STATUS "DeckLink native capture: no SDK configured (DirectShow remains available)")
  endif()
  # Magewell Pro Capture low-latency video: compiled against the vendor SDK headers when
  # STUDIO_MAGEWELL_SDK_DIR points at them (kept outside the source tree); LibMWCapture.dll is
  # loaded at run time. Without the headers the feature reports itself unavailable.
  set(STUDIO_MAGEWELL_SDK_DIR "" CACHE PATH "MWCapture SDK root containing Include/LibMWCapture")
  if(STUDIO_MAGEWELL_SDK_DIR AND EXISTS "${STUDIO_MAGEWELL_SDK_DIR}/Include/LibMWCapture/MWCapture.h")
    set_source_files_properties(src/source/MagewellCapture.cpp PROPERTIES
      COMPILE_DEFINITIONS STUDIO_HAS_MAGEWELL=1
      INCLUDE_DIRECTORIES "${STUDIO_MAGEWELL_SDK_DIR}/Include;${STUDIO_MAGEWELL_SDK_DIR}/Include/LibMWCapture")
    message(STATUS "Magewell SDK headers: ${STUDIO_MAGEWELL_SDK_DIR}")
  endif()
  target_compile_options(studio_sources PRIVATE /WX-)
  target_compile_features(studio_sources PRIVATE cxx_std_20)
  target_link_libraries(studio_sources PUBLIC studio_sinks)
  target_compile_definitions(studio_sources PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(studio_sources PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_sources PUBLIC studio_pipeline studio_media studio_base)
  target_link_libraries(studio_sources PRIVATE ${FFMPEG_LIBRARIES} strmiids ole32 oleaut32 d3d12 dxgi cfgmgr32)
  # Matching FFmpeg imports and external libdovi propagate through studio_media.
  target_link_libraries(studio_sources PRIVATE d3d11 windowsapp dwmapi)

  if(STUDIO_ENABLE_REMOTEPLAY)
    set(STUDIO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
    include(cmake/StudioRemotePlay.cmake)
    target_compile_definitions(studio_sources PUBLIC STUDIO_ENABLE_REMOTEPLAY=1)
    target_sources(studio_sources PRIVATE src/source/RemotePlaySource.cpp src/source/RemotePlaySessionSource.cpp)
    target_link_libraries(studio_sources PUBLIC studio_remoteplay_chiaki)
  endif()

  if(STUDIO_ENABLE_MOONLIGHT)
    find_package(Opus CONFIG REQUIRED)
    target_compile_definitions(studio_sources PUBLIC STUDIO_ENABLE_MOONLIGHT=1)
    target_sources(studio_sources PRIVATE src/source/MoonlightSessionSource.cpp)
    target_link_libraries(studio_sources PUBLIC studio_moonlight_protocol studio_moonlight_common_c PRIVATE Opus::opus)
  endif()

  if(STUDIO_ENABLE_XBOX)
    set(STUDIO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
    include(StudioXbox)
    include(cmake/StudioXboxWeb.cmake)
    find_package(Opus CONFIG REQUIRED)
    target_compile_definitions(studio_sources PUBLIC STUDIO_ENABLE_XBOX=1)
    target_sources(studio_sources PRIVATE src/source/XboxSessionSource.cpp src/source/XboxWebSource.cpp)
    target_link_libraries(studio_sources PUBLIC studio_xbox_protocol studio_xbox_web PRIVATE Opus::opus)
  endif()

  add_executable(studio_source_tests
    tests/integration/MediaFileSourceTests.cpp
  )
  studio_apply_warnings(studio_source_tests)
  target_compile_options(studio_source_tests PRIVATE /WX-)
  target_compile_features(studio_source_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_source_tests PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(studio_source_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_source_tests PRIVATE studio_sources)

  add_executable(studio_capture_tests tests/integration/CaptureSourceTests.cpp)
  add_executable(studio_network_interlace_tests tests/integration/NetworkInterlaceTests.cpp)
  target_compile_features(studio_network_interlace_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_network_interlace_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_network_interlace_tests PRIVATE studio_engine)
  # #48: shared demux session, reconnect, buffering, damaged-data tolerance (tests/network).
  add_executable(studio_network_buffer_tests tests/integration/NetworkBufferTests.cpp)
  target_compile_features(studio_network_buffer_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_network_buffer_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_network_buffer_tests PRIVATE studio_engine)
  add_executable(studio_decklink_tests tests/unit/DeckLinkCaptureTests.cpp)
  target_compile_features(studio_decklink_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_decklink_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_decklink_tests PRIVATE studio_sources)
  add_executable(studio_program_audio_tests tests/integration/ProgramAudioTests.cpp)
  target_compile_options(studio_program_audio_tests PRIVATE /utf-8)
  target_link_libraries(studio_program_audio_tests PRIVATE studio_sources studio_sinks)
  add_executable(studio_screen_capture_tests tests/integration/ScreenCaptureTests.cpp)
  target_compile_features(studio_screen_capture_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_screen_capture_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_screen_capture_tests PRIVATE studio_engine dwmapi dxgi)
  add_executable(studio_wasapi_input_tests tests/integration/WasapiInputTests.cpp)
  target_compile_features(studio_wasapi_input_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_wasapi_input_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_wasapi_input_tests PRIVATE studio_sources)
  target_compile_features(studio_capture_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_capture_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_capture_tests PRIVATE studio_sources)

  add_executable(studio_live_timing_tests tests/unit/LivePresentationTimingTests.cpp)
  add_executable(studio_control_paint_tests tests/integration/ControlPaintTests.cpp)
  target_compile_features(studio_control_paint_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_control_paint_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(studio_control_paint_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/apps/studio/ui)
  target_link_libraries(studio_control_paint_tests PRIVATE studio_base comctl32 gdiplus uxtheme gdi32 user32 ole32)
  target_compile_features(studio_live_timing_tests PRIVATE cxx_std_20)
  target_compile_options(studio_live_timing_tests PRIVATE /utf-8)
  target_include_directories(studio_live_timing_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME studio_live_timing COMMAND studio_live_timing_tests)
  add_executable(studio_idle_wake_tests tests/unit/IdleWakeTests.cpp)
  target_compile_features(studio_idle_wake_tests PRIVATE cxx_std_20)
  target_include_directories(studio_idle_wake_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME studio_idle_wake COMMAND studio_idle_wake_tests)
  add_executable(studio_gpu_overlay_tests tests/unit/GpuOverlayTests.cpp)
  target_compile_features(studio_gpu_overlay_tests PRIVATE cxx_std_20)
  target_compile_options(studio_gpu_overlay_tests PRIVATE /utf-8)
  target_include_directories(studio_gpu_overlay_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME studio_gpu_overlay COMMAND studio_gpu_overlay_tests)

  # Frame pacing repair and the adaptive multiplier (ported from PushFPS): header-only logic.
  add_executable(studio_frame_pacing_repair_tests tests/unit/FramePacingRepairTests.cpp)
  target_compile_features(studio_frame_pacing_repair_tests PRIVATE cxx_std_20)
  target_compile_options(studio_frame_pacing_repair_tests PRIVATE /utf-8)
  target_include_directories(studio_frame_pacing_repair_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_adaptive_fg_multiplier_tests tests/unit/AdaptiveFgMultiplierTests.cpp)
  target_compile_features(studio_adaptive_fg_multiplier_tests PRIVATE cxx_std_20)
  target_compile_options(studio_adaptive_fg_multiplier_tests PRIVATE /utf-8)
  target_compile_definitions(studio_adaptive_fg_multiplier_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_adaptive_fg_multiplier_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_adaptive_fg_multiplier_tests PRIVATE studio_base studio_engine ${FFMPEG_LIBRARIES})
  add_executable(studio_adaptive_target_fps_tests tests/unit/AdaptiveTargetFpsTests.cpp)
  target_compile_features(studio_adaptive_target_fps_tests PRIVATE cxx_std_20)
  target_compile_options(studio_adaptive_target_fps_tests PRIVATE /utf-8)
  target_include_directories(studio_adaptive_target_fps_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  # Live HUD Lock on a real D3D12 device (ported from PushFPS).
  add_executable(studio_hud_lock_gpu_tests tests/integration/HudLockGpuTests.cpp)
  add_dependencies(studio_hud_lock_gpu_tests studio_shader_hud_vfg_layout studio_shader_hud_vfg_compose)
  target_compile_features(studio_hud_lock_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(studio_hud_lock_gpu_tests PRIVATE /utf-8)
  target_compile_definitions(studio_hud_lock_gpu_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_hud_lock_gpu_tests PRIVATE studio_pipeline d3d12 dxgi)
  add_dependencies(studio_hud_lock_gpu_tests studio_shader_hud_lock_update studio_shader_hud_lock_mask studio_shader_hud_lock_inpaint studio_shader_hud_lock_dynamic studio_shader_hud_lock_fill studio_shader_hud_lock_compose)
  # NVENC recording tuning (two-pass, psycho-visual AQ; options from PushFPS).
  add_executable(studio_nvenc_tuning_tests tests/integration/NvencTuningTests.cpp)
  target_compile_features(studio_nvenc_tuning_tests PRIVATE cxx_std_20)
  target_compile_options(studio_nvenc_tuning_tests PRIVATE /utf-8)
  target_compile_definitions(studio_nvenc_tuning_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(studio_nvenc_tuning_tests PRIVATE studio_sinks studio_base d3d12 dxgi)
  add_executable(studio_repair_contract_tests tests/unit/RepairContractTests.cpp)
  add_executable(studio_subtitle_loading_tests tests/integration/SubtitleLoadingTests.cpp)
  add_executable(studio_subtitle_text_tests tests/integration/SubtitleTextTests.cpp)
  target_compile_features(studio_subtitle_text_tests PRIVATE cxx_std_20)
  target_compile_options(studio_subtitle_text_tests PRIVATE /utf-8)
  target_link_libraries(studio_subtitle_text_tests PRIVATE studio_engine)
  add_executable(studio_screenshot_combination_tests tests/integration/ScreenshotCombinationTests.cpp)
  target_link_libraries(studio_screenshot_combination_tests PRIVATE studio_engine)
  target_compile_features(studio_screenshot_combination_tests PRIVATE cxx_std_20)
  add_executable(studio_bitmap_subtitle_tests tests/integration/BitmapSubtitleTests.cpp)
  add_executable(studio_subtitle_format_tests tests/integration/SubtitleFormatTests.cpp)
  target_compile_features(studio_subtitle_format_tests PRIVATE cxx_std_20)
  target_compile_options(studio_subtitle_format_tests PRIVATE /utf-8)
  target_link_libraries(studio_subtitle_format_tests PRIVATE studio_engine)
  target_link_libraries(studio_bitmap_subtitle_tests PRIVATE studio_engine)
  target_compile_features(studio_bitmap_subtitle_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_subtitle_loading_tests PRIVATE studio_engine)
  target_compile_features(studio_subtitle_loading_tests PRIVATE cxx_std_20)
  # studio_engine is linked for the subtitle engine (SRT/ASS/VTT parsing +
  # indexed cue lookup); FFmpeg import libraries come from its public surface.
  target_link_libraries(studio_repair_contract_tests PRIVATE studio_base studio_engine ${FFMPEG_LIBRARIES})
  # This suite keeps many EnhancementSettings copies and P5 RPU blobs alive at once;
  # the default 1 MiB stack overflowed after the 2.0.7 test/struct growth (verified: it
  # completes with a larger stack). Same remedy the other suites already use.
  target_link_options(studio_repair_contract_tests PRIVATE /STACK:33554432)

  target_compile_features(studio_repair_contract_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_repair_contract_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_repair_contract_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  # main() holds hundreds of 8 KB EnhancementSettings copies; the 1 MB default stack overflowed partway (2.1.0).
  target_link_options(studio_repair_contract_tests PRIVATE /STACK:33554432)

  add_executable(studio_repair_parameter_tests tests/integration/RepairParameterTests.cpp)
  add_executable(studio_image_dimension_tests tests/integration/ImageDimensionTests.cpp)
  add_executable(studio_capture_color_probe tools/capture_color_probe/main.cpp)
  add_executable(studio_capture_copy_bench tools/capture_copy_bench/main.cpp)
  target_compile_features(studio_capture_copy_bench PRIVATE cxx_std_20)
  target_compile_options(studio_capture_copy_bench PRIVATE /utf-8 /WX-)
  target_compile_definitions(studio_capture_copy_bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_capture_copy_bench PRIVATE studio_engine)
  add_executable(studio_decode_profile_probe tools/decode_profile_probe/main.cpp)
  target_compile_features(studio_decode_profile_probe PRIVATE cxx_std_20)
  target_compile_options(studio_decode_profile_probe PRIVATE /utf-8 /WX-)
  target_compile_definitions(studio_decode_profile_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_decode_profile_probe PRIVATE d3d12 dxgi dxguid)
  # Custom (Dolby Vision profile 5): runs the shipped YuvToLinearRgb.dxil over a
  # decoded frame with the player's own root constants and dumps the working
  # signal, so the profile-5 colour conversion can be diffed against an
  # independent reference decode instead of being taken on trust.
  add_executable(studio_dovi_p5_probe tools/dovi_p5_probe/main.cpp)
  target_compile_features(studio_dovi_p5_probe PRIVATE cxx_std_20)
  target_compile_options(studio_dovi_p5_probe PRIVATE /utf-8 /WX-)
  target_compile_definitions(studio_dovi_p5_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
    STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_include_directories(studio_dovi_p5_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_dovi_p5_probe PRIVATE d3d12 dxgi dxguid ${FFMPEG_LIBRARIES})
  add_dependencies(studio_dovi_p5_probe studio_shader_yuv_to_rgb)
  add_executable(studio_fsr_dispatch_tests tests/integration/FsrFgDispatchTests.cpp)
  target_compile_features(studio_fsr_dispatch_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_fsr_dispatch_tests PRIVATE studio_gfx d3d12 dxgi dxguid)
  add_executable(studio_fsr4_vendor_gate_tests tests/integration/Fsr4VendorGateTests.cpp)
  target_compile_features(studio_fsr4_vendor_gate_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_fsr4_vendor_gate_tests PRIVATE studio_gfx d3d12 dxgi dxguid)
# Everything that touches media headers (NetworkInput, Dovi, the audio tests) needs these.
# Upstream relies on its own build environment exporting them; we add them globally.
include_directories(${FFMPEG_INCLUDE_DIRS})

  # The FSR probes include the FidelityFX SDK headers directly, so they cannot be built
  # without the local SDK tree (same guard as the FSR backend above). They are diagnostic
  # tools only; the player and the tests do not need them.
  if(EXISTS "${STUDIO_FIDELITYFX2_ROOT}/api/include/ffx_api_loader.h")
    add_executable(studio_fsr_probe tools/fsr_probe/main.cpp)
    target_compile_features(studio_fsr_probe PRIVATE cxx_std_20)
    target_compile_options(studio_fsr_probe PRIVATE /utf-8 /WX-)
    target_compile_definitions(studio_fsr_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_include_directories(studio_fsr_probe PRIVATE ${STUDIO_FIDELITYFX2_INCLUDE_DIRS})
    target_compile_definitions(studio_fsr_probe PRIVATE STUDIO_FFX_LOADER=L"${STUDIO_FIDELITYFX2_ROOT}/signedbin/amd_fidelityfx_loader_dx12.dll")
    target_link_libraries(studio_fsr_probe PRIVATE d3d12 dxgi dxguid)
    add_executable(studio_fsr_upscale_probe tools/fsr_upscale_probe/main.cpp)
    target_compile_features(studio_fsr_upscale_probe PRIVATE cxx_std_20)
    target_compile_options(studio_fsr_upscale_probe PRIVATE /utf-8 /WX-)
    target_compile_definitions(studio_fsr_upscale_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_include_directories(studio_fsr_upscale_probe PRIVATE ${STUDIO_FIDELITYFX2_INCLUDE_DIRS})
    target_compile_definitions(studio_fsr_upscale_probe PRIVATE STUDIO_FFX_LOADER=L"${STUDIO_FIDELITYFX2_ROOT}/signedbin/amd_fidelityfx_loader_dx12.dll")
    target_link_libraries(studio_fsr_upscale_probe PRIVATE d3d12 dxgi dxguid)
  endif()
  add_executable(studio_capture_color_tests tests/unit/CaptureColorContractTests.cpp)
  add_executable(studio_capture_format_selection_tests tests/unit/CaptureFormatSelectionTests.cpp)
  target_compile_features(studio_capture_format_selection_tests PRIVATE cxx_std_20)
  target_compile_options(studio_capture_format_selection_tests PRIVATE /utf-8)
  target_include_directories(studio_capture_format_selection_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_definitions(studio_capture_format_selection_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_capture_format_selection_tests PRIVATE ole32 strmiids)
  add_executable(studio_capture_auto_adapt_tests tests/unit/CaptureAutoAdaptTests.cpp)
  target_compile_features(studio_capture_auto_adapt_tests PRIVATE cxx_std_20)
  target_compile_options(studio_capture_auto_adapt_tests PRIVATE /utf-8)
  target_include_directories(studio_capture_auto_adapt_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_definitions(studio_capture_auto_adapt_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_capture_auto_adapt_tests PRIVATE ole32 strmiids)
  add_executable(studio_display_cap_tests tests/unit/DisplayCapTests.cpp)
  target_compile_features(studio_display_cap_tests PRIVATE cxx_std_20)
  target_compile_options(studio_display_cap_tests PRIVATE /utf-8)
  target_include_directories(studio_display_cap_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_compile_definitions(studio_display_cap_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  add_test(NAME studio_display_cap COMMAND studio_display_cap_tests)
  add_executable(studio_xbox_sdp_redaction_tests tests/unit/XboxSdpRedactionTests.cpp)
  target_compile_features(studio_xbox_sdp_redaction_tests PRIVATE cxx_std_20)
  target_compile_options(studio_xbox_sdp_redaction_tests PRIVATE /utf-8)
  target_include_directories(studio_xbox_sdp_redaction_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  add_test(NAME studio_xbox_sdp_redaction COMMAND studio_xbox_sdp_redaction_tests)
  add_executable(studio_borderless_window_tests tests/unit/BorderlessWindowTests.cpp)
  target_compile_features(studio_borderless_window_tests PRIVATE cxx_std_20)
  target_compile_options(studio_borderless_window_tests PRIVATE /utf-8)
  target_include_directories(studio_borderless_window_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_compile_definitions(studio_borderless_window_tests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_borderless_window_tests PRIVATE user32)
  add_test(NAME studio_borderless_window COMMAND studio_borderless_window_tests)
  add_executable(studio_pair_hitch_phase_tests tests/unit/PairHitchPhaseTests.cpp)
  target_compile_features(studio_pair_hitch_phase_tests PRIVATE cxx_std_20)
  target_compile_options(studio_pair_hitch_phase_tests PRIVATE /utf-8)
  target_include_directories(studio_pair_hitch_phase_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_compile_definitions(studio_pair_hitch_phase_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  add_test(NAME studio_pair_hitch_phase COMMAND studio_pair_hitch_phase_tests)
  add_executable(studio_presentation_worker_tests tests/unit/LiveGpuSchedulerTests.cpp)
  add_executable(studio_async_display_query_tests tests/unit/AsyncDisplayQueryTests.cpp)
  add_executable(studio_tearing_detector_tests tests/unit/TearingDetectorTests.cpp)
  target_compile_features(studio_tearing_detector_tests PRIVATE cxx_std_20)
  target_include_directories(studio_tearing_detector_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_compile_features(studio_async_display_query_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_async_display_query_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_async_display_query_tests PRIVATE studio_engine)
  target_compile_features(studio_presentation_worker_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_presentation_worker_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_presentation_worker_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_realtime_preview_tests tests/unit/RealtimePreviewSchedulingTests.cpp)
  target_compile_features(studio_realtime_preview_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_realtime_preview_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(studio_realtime_preview_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  # Its headers carry UTF-8 Chinese literals (CaptureBuffer.h, EnhancementSettings.h).
  target_compile_options(studio_realtime_preview_tests PRIVATE /utf-8)
  add_executable(studio_live_presentation_tests tests/integration/LivePresentationTests.cpp)
  # wmain holds many PlayerSnapshot locals; the default 1 MiB stack overflowed at entry.
  target_link_options(studio_live_presentation_tests PRIVATE /STACK:8388608)
  add_executable(studio_hdr_display_state_tests tests/unit/HdrDisplayStateTests.cpp)
  target_compile_features(studio_hdr_display_state_tests PRIVATE cxx_std_20)
  target_compile_options(studio_hdr_display_state_tests PRIVATE /utf-8)
  target_include_directories(studio_hdr_display_state_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_nr_runtime_switch_tests tests/integration/NrRuntimeSwitchTests.cpp)
  target_compile_features(studio_nr_runtime_switch_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_runtime_switch_tests PRIVATE studio_engine)

  add_executable(studio_nr_model_settings_tests tests/unit/NrModelSettingsTests.cpp)
  target_compile_features(studio_nr_model_settings_tests PRIVATE cxx_std_20)
  target_compile_options(studio_nr_model_settings_tests PRIVATE /utf-8)
  target_link_libraries(studio_nr_model_settings_tests PRIVATE studio_engine)
  target_link_options(studio_nr_model_settings_tests PRIVATE /STACK:33554432)
  add_executable(studio_nr_lab_recipe_tests tests/unit/NrLabRecipeTests.cpp)
  target_compile_options(studio_nr_lab_recipe_tests PRIVATE /utf-8)
  target_link_libraries(studio_nr_lab_recipe_tests PRIVATE studio_engine)
  if(STUDIO_ENABLE_LIBDOVI)
    add_executable(studio_libdovi_bridge_tests tests/unit/LibDoviBridgeTests.cpp)
    target_compile_features(studio_libdovi_bridge_tests PRIVATE cxx_std_20)
    target_include_directories(studio_libdovi_bridge_tests PRIVATE include ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(studio_libdovi_bridge_tests PRIVATE studio_libdovi ${FFMPEG_LIBRARIES})
  endif()
  add_executable(studio_buffering_gate_tests tests/unit/BufferingGateTests.cpp)
  target_compile_features(studio_buffering_gate_tests PRIVATE cxx_std_20)
  target_compile_options(studio_buffering_gate_tests PRIVATE /utf-8)
  target_include_directories(studio_buffering_gate_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_audio_timeline_tests tests/integration/AudioTimelineTests.cpp)
  target_include_directories(studio_audio_timeline_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_features(studio_audio_timeline_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_audio_timeline_tests PRIVATE studio_sinks)
  add_executable(studio_capture_audio_tests tests/integration/CaptureAudioTests.cpp)
  add_test(NAME studio_capture_audio_hdmi_branch COMMAND studio_capture_audio_tests --hdmi-branch)
  add_test(NAME studio_capture_audio_bitstream_reservation COMMAND studio_capture_audio_tests --bitstream-reservation)
  add_test(NAME studio_capture_audio_ps5_startup COMMAND studio_capture_audio_tests --ps5-audio-startup)
  set_tests_properties(studio_capture_audio_hdmi_branch studio_capture_audio_bitstream_reservation
    studio_capture_audio_ps5_startup PROPERTIES SKIP_RETURN_CODE 77)
  target_include_directories(studio_capture_audio_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  add_executable(studio_avermedia_switch_tests tests/unit/AverMediaAudioSwitchTests.cpp)
  target_compile_features(studio_avermedia_switch_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_avermedia_switch_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_avermedia_switch_tests PRIVATE studio_sources)
  add_executable(studio_avermedia_carrier_tests tests/unit/AverMediaCarrierTests.cpp)
  target_compile_features(studio_avermedia_carrier_tests PRIVATE cxx_std_20)
  target_compile_options(studio_avermedia_carrier_tests PRIVATE /utf-8)
  target_compile_definitions(studio_avermedia_carrier_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(studio_avermedia_carrier_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  add_test(NAME studio_avermedia_carrier COMMAND studio_avermedia_carrier_tests)
  target_link_libraries(studio_avermedia_carrier_tests PRIVATE studio_sources ${FFMPEG_LIBRARIES})
  add_library(studio_avermedia_fake_vendor SHARED tests/fixtures/FakeAverMediaVendor.cpp tests/fixtures/FakeAverMediaVendor.def)
  target_compile_features(studio_avermedia_fake_vendor PRIVATE cxx_std_20)
  target_compile_options(studio_avermedia_fake_vendor PRIVATE /utf-8)
  target_compile_definitions(studio_avermedia_fake_vendor PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(studio_avermedia_fake_vendor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_avermedia_fake_vendor PRIVATE ole32)
  add_library(studio_avermedia_fake_missing SHARED tests/fixtures/FakeAverMediaVendor.cpp tests/fixtures/FakeAverMediaVendorMissing.def)
  target_compile_features(studio_avermedia_fake_missing PRIVATE cxx_std_20)
  target_compile_options(studio_avermedia_fake_missing PRIVATE /utf-8)
  target_compile_definitions(studio_avermedia_fake_missing PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(studio_avermedia_fake_missing PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_avermedia_fake_missing PRIVATE ole32)
  add_executable(studio_avermedia_vendor_tests tests/unit/AverMediaVendorAudioTests.cpp)
  target_compile_features(studio_avermedia_vendor_tests PRIVATE cxx_std_20)
  target_compile_options(studio_avermedia_vendor_tests PRIVATE /utf-8)
  target_compile_definitions(studio_avermedia_vendor_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_avermedia_vendor_tests PRIVATE studio_sources)
  foreach(sdk_variant IN ITEMS Full NoGet NoSet)
    string(TOLOWER ${sdk_variant} sdk_variant_lower)
    set(sdk_target studio_avermedia_fake_sdk_${sdk_variant_lower})
    add_library(${sdk_target} SHARED tests/fixtures/FakeAverMediaSdk.cpp tests/fixtures/FakeAverMediaSdk${sdk_variant}.def)
    target_compile_features(${sdk_target} PRIVATE cxx_std_20)
    target_compile_definitions(${sdk_target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  endforeach()
  add_executable(studio_avermedia_passthrough_tests tests/unit/AverMediaPassthroughTests.cpp)
  target_compile_features(studio_avermedia_passthrough_tests PRIVATE cxx_std_20)
  target_compile_options(studio_avermedia_passthrough_tests PRIVATE /utf-8)
  target_compile_definitions(studio_avermedia_passthrough_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_avermedia_passthrough_tests PRIVATE studio_sources)
  add_executable(studio_iec61937_probe_tests tests/unit/Iec61937ProbeTests.cpp)
  target_compile_features(studio_iec61937_probe_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_iec61937_probe_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_iec61937_probe_tests PRIVATE studio_sinks)
  if(STUDIO_FFMPEG_ROOT AND EXISTS "${STUDIO_FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    add_executable(studio_bitstream_audio_test tools/bitstream_audio_test/main.cpp)
    target_compile_features(studio_bitstream_audio_test PRIVATE cxx_std_20)
    target_compile_options(studio_bitstream_audio_test PRIVATE /utf-8 /WX-)
    target_compile_definitions(studio_bitstream_audio_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    target_include_directories(studio_bitstream_audio_test PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(studio_bitstream_audio_test PRIVATE studio_sinks studio_base ${FFMPEG_LIBRARIES})
  endif()
  add_executable(studio_audio_waveform_tests tests/integration/AudioWaveformTests.cpp)
  target_compile_features(studio_audio_waveform_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_audio_waveform_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_audio_waveform_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_audio_waveform_tests PRIVATE studio_sinks ${FFMPEG_LIBRARIES})
  target_compile_features(studio_capture_audio_tests PRIVATE cxx_std_20)
  target_include_directories(studio_capture_audio_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_capture_audio_tests PRIVATE studio_sinks)
  target_compile_features(studio_live_presentation_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_live_presentation_tests PRIVATE studio_engine)
  add_executable(studio_fg_admission_tests tests/integration/FgAdmissionTests.cpp)
  target_compile_features(studio_fg_admission_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_fg_admission_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_fg_admission_tests PRIVATE studio_engine)
  target_compile_features(studio_capture_color_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_capture_color_tests PRIVATE studio_sources)
  add_executable(studio_capture_startup_tests tests/unit/CaptureStartupTests.cpp)
  target_compile_features(studio_capture_startup_tests PRIVATE cxx_std_20)
  target_compile_options(studio_capture_startup_tests PRIVATE /utf-8)
  target_link_libraries(studio_capture_startup_tests PRIVATE studio_sources ole32)
  add_executable(studio_capture_compressed_tests tests/unit/CaptureCompressedDecoderTests.cpp)
  target_compile_features(studio_capture_compressed_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_capture_compressed_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_capture_compressed_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_capture_compressed_tests PRIVATE studio_sources studio_gfx ${FFMPEG_LIBRARIES})
  add_executable(studio_magewell_probe tools/magewell_probe/main.cpp)
  target_compile_features(studio_magewell_probe PRIVATE cxx_std_20)
  target_compile_definitions(studio_magewell_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_magewell_probe PRIVATE studio_sources)
  add_executable(studio_magewell_frame_pump_tests tests/unit/MagewellFramePumpTests.cpp)
  target_compile_features(studio_magewell_frame_pump_tests PRIVATE cxx_std_20)
  target_include_directories(studio_magewell_frame_pump_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/source)
  add_executable(studio_stream_decode_bench tools/stream_decode_bench/main.cpp)
  target_compile_features(studio_stream_decode_bench PRIVATE cxx_std_20)
  target_compile_definitions(studio_stream_decode_bench PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(studio_stream_decode_bench PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_stream_decode_bench PRIVATE studio_sources ${FFMPEG_LIBRARIES} d3d12 dxgi)
  add_executable(studio_yuy2_color_tests tests/integration/Yuy2ColorTests.cpp)
  target_compile_features(studio_yuy2_color_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_yuy2_color_tests PRIVATE studio_engine)
  target_compile_features(studio_capture_color_probe PRIVATE cxx_std_20)
  target_compile_definitions(studio_capture_color_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_capture_color_probe PRIVATE studio_engine)
  target_compile_features(studio_image_dimension_tests PRIVATE cxx_std_20)
  target_include_directories(studio_image_dimension_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_image_dimension_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_image_dimension_tests PRIVATE studio_engine)
  add_executable(studio_preview_geometry_tests tests/integration/PreviewGeometryTests.cpp)
  add_executable(studio_present_sink_lifecycle_tests tests/perf/PresentSinkLifecycleTests.cpp)
  target_compile_features(studio_present_sink_lifecycle_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_present_sink_lifecycle_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_present_sink_lifecycle_tests PRIVATE studio_gfx user32)
  add_executable(studio_settings_transaction_tests tests/integration/SettingsTransactionTests.cpp)
  target_compile_features(studio_settings_transaction_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_settings_transaction_tests PRIVATE studio_engine)
  add_executable(studio_capture_cadence_fg_tests tests/integration/CaptureCadenceFgTests.cpp)
  target_compile_features(studio_capture_cadence_fg_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_capture_cadence_fg_tests PRIVATE studio_engine)
  add_executable(studio_sr_quality_tests tests/integration/SrQualityTests.cpp)
  target_compile_features(studio_sr_quality_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_sr_quality_tests PRIVATE studio_engine)
  add_executable(studio_experimental_backend_tests tests/integration/ExperimentalBackendTests.cpp)
  target_compile_features(studio_experimental_backend_tests PRIVATE cxx_std_20)
  target_include_directories(studio_experimental_backend_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_experimental_backend_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_experimental_backend_tests PRIVATE studio_engine)
  target_compile_features(studio_preview_geometry_tests PRIVATE cxx_std_20)
  target_include_directories(studio_preview_geometry_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_preview_geometry_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_preview_geometry_tests PRIVATE studio_engine)
  target_compile_features(studio_repair_parameter_tests PRIVATE cxx_std_20)
  target_include_directories(studio_repair_parameter_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_repair_parameter_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_repair_parameter_tests PRIVATE studio_pipeline studio_sinks studio_nvof)
  add_executable(studio_repair_fg_tests tests/integration/RepairFgTests.cpp)
  add_executable(studio_export_frame_pool_tests tests/integration/ExportFramePoolTests.cpp)
  add_executable(studio_export_worker_failure_tests tests/integration/ExportWorkerFailureTests.cpp)
  add_executable(studio_export_workflow_tests tests/integration/ExportWorkflowTests.cpp)
  # Diagnostic-only graph variant: an identity-copy C ABI provider is admitted
  # on the actual test adapter. Production graph and hardware policy are unchanged.
  set(STUDIO_AMD_NR_TEST_GRAPH_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/pipeline/EnhanceGraph.cpp" CACHE FILEPATH "Graph snapshot for AMD identity regression only")
  file(READ "${STUDIO_AMD_NR_TEST_GRAPH_SOURCE}" _amd_nr_graph)
  # A pattern that stops matching must stop the build: the fixture then runs on
  # the real adapter, and every AMD case fails with "requires an AMD adapter".
  set(_amd_nr_open "ring_->queue(),context_.adapter().vendorId,instance->model.performance))return false;")
  string(FIND "${_amd_nr_graph}" "${_amd_nr_open}" _amd_nr_open_at)
  if(_amd_nr_open_at EQUAL -1)
    message(FATAL_ERROR "AMD NR identity fixture: the backend open call in EnhanceGraph.cpp changed; update this pattern")
  endif()
  string(REPLACE "${_amd_nr_open}"
    "ring_->queue(),0x1002 /* identity fixture only */,instance->model.performance))return false;" _amd_nr_graph "${_amd_nr_graph}")
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/amd-nr-graph-test")
  file(WRITE "${CMAKE_BINARY_DIR}/amd-nr-graph-test/EnhanceGraph.cpp" "${_amd_nr_graph}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${STUDIO_AMD_NR_TEST_GRAPH_SOURCE}")
  add_executable(studio_amd_nr_graph_tests tests/integration/LmxxfNrGraphTests.cpp src/engine/EffectChain.cpp "${CMAKE_BINARY_DIR}/amd-nr-graph-test/EnhanceGraph.cpp")
  target_compile_features(studio_amd_nr_graph_tests PRIVATE cxx_std_20)
  # The copied graph includes its sibling headers (BorderGuard.h, HudProtect.h) by relative path.
  target_include_directories(studio_amd_nr_graph_tests PRIVATE $<TARGET_PROPERTY:studio_pipeline,INCLUDE_DIRECTORIES> "${CMAKE_CURRENT_SOURCE_DIR}/src/pipeline")
  target_compile_definitions(studio_amd_nr_graph_tests PRIVATE $<TARGET_PROPERTY:studio_pipeline,COMPILE_DEFINITIONS>)
  target_compile_options(studio_amd_nr_graph_tests PRIVATE /utf-8 /WX-)
  target_link_libraries(studio_amd_nr_graph_tests PRIVATE studio_pipeline studio_sinks)
  add_dependencies(studio_amd_nr_graph_tests studio_lmxxf_fake_runtime studio_lmxxf_fake_original_runtime)
  target_compile_features(studio_export_workflow_tests PRIVATE cxx_std_20)
  target_compile_options(studio_export_workflow_tests PRIVATE /utf-8)
  target_link_libraries(studio_export_workflow_tests PRIVATE studio_engine)
  add_executable(studio_export_queue_tests tests/unit/ExportQueueTests.cpp)
  target_compile_features(studio_export_queue_tests PRIVATE cxx_std_20)
  target_compile_options(studio_export_queue_tests PRIVATE /utf-8)
  target_link_libraries(studio_export_queue_tests PRIVATE studio_engine)
  target_compile_features(studio_export_worker_failure_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_export_worker_failure_tests PRIVATE studio_engine)
  add_executable(studio_fg_lifecycle_tests tests/integration/FgLifecycleTests.cpp)
  add_executable(studio_fg_settings_tests tests/integration/FgSettingsTests.cpp)
  add_executable(studio_fg_sustained_tests tests/integration/FgSustainedTests.cpp)
  target_compile_features(studio_fg_sustained_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_fg_sustained_tests PRIVATE studio_engine)
  add_executable(studio_fg_presentation_tests tests/integration/FgPresentationTests.cpp)
  add_executable(studio_amf_frc_tests tests/integration/AmfFrcTests.cpp)
  target_compile_features(studio_amf_frc_tests PRIVATE cxx_std_20)
  target_include_directories(studio_amf_frc_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_amf_frc_tests PRIVATE studio_engine)
  add_executable(studio_fsr_switch_tests tests/integration/FsrFgSwitchTests.cpp)
  target_compile_features(studio_fsr_switch_tests PRIVATE cxx_std_20)
  target_include_directories(studio_fsr_switch_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_fsr_switch_tests PRIVATE studio_engine)
  target_compile_features(studio_fg_presentation_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_fg_presentation_tests PRIVATE STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_fg_presentation_tests PRIVATE studio_engine)
  add_executable(studio_player_tracks_tests tests/integration/PlayerTracksTests.cpp)
  add_executable(studio_scheduling_chain_tests tests/integration/SchedulingChainTests.cpp)
  add_executable(studio_capture_latency_tests tests/integration/CaptureLatencyComparisonTests.cpp)
  target_compile_features(studio_capture_latency_tests PRIVATE cxx_std_20)
  target_compile_options(studio_capture_latency_tests PRIVATE /utf-8)
  target_link_libraries(studio_capture_latency_tests PRIVATE studio_engine)
  add_dependencies(studio_capture_latency_tests studio_shader_present_blit)
  add_executable(studio_presentation_pacing_tests tests/integration/PresentationPacingTests.cpp)
  target_compile_features(studio_presentation_pacing_tests PRIVATE cxx_std_20)
  target_compile_options(studio_presentation_pacing_tests PRIVATE /utf-8)
  target_link_libraries(studio_presentation_pacing_tests PRIVATE studio_engine)
  target_compile_features(studio_scheduling_chain_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_scheduling_chain_tests PRIVATE studio_engine)
  target_compile_features(studio_player_tracks_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_player_tracks_tests PRIVATE studio_engine)
  add_executable(studio_audio_track_output_tests tests/integration/AudioTrackOutputTests.cpp)
  add_executable(studio_audio_playback_rate_tests tests/integration/AudioPlaybackRateTests.cpp)
  target_compile_features(studio_audio_playback_rate_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_audio_playback_rate_tests PRIVATE studio_sinks)
  target_compile_features(studio_audio_track_output_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_audio_track_output_tests PRIVATE studio_engine)
  target_compile_features(studio_fg_settings_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_fg_settings_tests PRIVATE studio_engine)
  target_compile_features(studio_fg_lifecycle_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_fg_lifecycle_tests PRIVATE STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_fg_lifecycle_tests PRIVATE studio_engine)
  target_compile_features(studio_export_frame_pool_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_export_frame_pool_tests PRIVATE STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_export_frame_pool_tests PRIVATE studio_engine)
  add_executable(studio_motion_validation_tests tests/integration/MotionValidationTests.cpp)
  add_executable(studio_depth_response_tests tests/integration/DepthResponseTests.cpp)
  add_executable(studio_srfg_depth_tests tests/integration/SrFgDepthResponseTests.cpp)
  target_compile_features(studio_srfg_depth_tests PRIVATE cxx_std_20)
  target_include_directories(studio_srfg_depth_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_srfg_depth_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_srfg_depth_tests PRIVATE studio_engine)
  add_executable(studio_fg_motion_boundary_tests tests/integration/FgMotionBoundaryTests.cpp)
  target_compile_features(studio_fg_motion_boundary_tests PRIVATE cxx_std_20)
  target_include_directories(studio_fg_motion_boundary_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_fg_motion_boundary_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_fg_motion_boundary_tests PRIVATE studio_engine)
  add_executable(studio_fg_xess_boundary_tests tests/integration/FgXessBoundaryTests.cpp)
  target_compile_features(studio_fg_xess_boundary_tests PRIVATE cxx_std_20)
  target_include_directories(studio_fg_xess_boundary_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_fg_xess_boundary_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_fg_xess_boundary_tests PRIVATE studio_engine d3d11 dxgi)
  add_executable(studio_xess_motion_contract_tests tests/integration/XessMotionContractTests.cpp)
  target_compile_features(studio_xess_motion_contract_tests PRIVATE cxx_std_20)
  target_include_directories(studio_xess_motion_contract_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_xess_motion_contract_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_xess_motion_contract_tests PRIVATE studio_engine)
  add_executable(studio_xess_motion_quality_tests tests/integration/XessMotionQualityTests.cpp)
  target_compile_features(studio_xess_motion_quality_tests PRIVATE cxx_std_20)
  target_include_directories(studio_xess_motion_quality_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_xess_motion_quality_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_xess_motion_quality_tests PRIVATE studio_engine)
  # Qt 6.8.3 is staged under deps/ (the user allowed the latest Qt). The probe is
# opt-in so a normal product build never depends on Qt being present.
option(STUDIO_BUILD_QT_PROBE "Build the Qt + D3D12 host probe" OFF)
option(STUDIO_BUILD_QML_UI "Build the QML front end" OFF)
if(STUDIO_BUILD_QT_PROBE OR STUDIO_BUILD_QML_UI)
  find_package(Qt6 6.8 QUIET COMPONENTS Core Gui Qml Quick QuickControls2 Widgets Network ZlibPrivate)
endif()

# The QML bridge. It is engine code (no QML files), so it compiles into a
# separate small library rather than into studio_engine: the product build must
# never depend on Qt being installed.
if(STUDIO_BUILD_QML_UI AND Qt6_FOUND)
  if(STUDIO_ENABLE_REMOTEPLAY)
    include(cmake/StudioPsnService.cmake)
  endif()
  set(STUDIO_UPDATE_PUBLIC_KEY "" CACHE STRING "Ed25519 release verification key as 64 lowercase hex digits")
  set(STUDIO_UPDATE_TEST_PORT "" CACHE STRING "Local HTTP update fixture port (test builds only)")
  string(LENGTH "${STUDIO_UPDATE_PUBLIC_KEY}" studio_update_key_length)
  if(STUDIO_UPDATE_PUBLIC_KEY AND
     (NOT studio_update_key_length EQUAL 64 OR NOT STUDIO_UPDATE_PUBLIC_KEY MATCHES "^[0-9a-f]+$"))
    message(FATAL_ERROR "STUDIO_UPDATE_PUBLIC_KEY must be a 32-byte Ed25519 public key in lowercase hex")
  endif()
  find_package(OpenSSL 1.1.1 REQUIRED COMPONENTS Crypto)
  add_library(studio_portable_manifest STATIC src/base/PortableUpdateManifest.cpp)
  target_compile_features(studio_portable_manifest PUBLIC cxx_std_20)
  target_compile_definitions(studio_portable_manifest PRIVATE STUDIO_UPDATE_PUBLIC_KEY="${STUDIO_UPDATE_PUBLIC_KEY}")
  if(STUDIO_UPDATE_TEST_PORT)
    if(NOT STUDIO_UPDATE_TEST_PORT MATCHES "^[1-9][0-9]*$" OR STUDIO_UPDATE_TEST_PORT GREATER 65535
       OR NOT STUDIO_DISPLAY_VERSION MATCHES "-.*test")
      message(FATAL_ERROR "The loopback update server requires a valid port and a test display version")
    endif()
    target_compile_definitions(studio_portable_manifest PRIVATE STUDIO_UPDATE_TEST_PORT=${STUDIO_UPDATE_TEST_PORT})
  endif()
  if(STUDIO_UPDATE_TEST_PORT)
    set(studio_update_test_build true)
  else()
    set(studio_update_test_build false)
  endif()
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/portable-update-trust.json"
    CONTENT "{\"publicKey\":\"${STUDIO_UPDATE_PUBLIC_KEY}\",\"testBuild\":${studio_update_test_build}}\n")
  target_include_directories(studio_portable_manifest PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(studio_portable_manifest PUBLIC Qt6::Core PRIVATE OpenSSL::Crypto ws2_32 crypt32)

  add_executable(studio_portable_launcher WIN32 apps/studio-portable/Launcher.cpp src/base/LauncherInstance.cpp)
  target_compile_features(studio_portable_launcher PRIVATE cxx_std_20)
  target_compile_options(studio_portable_launcher PRIVATE /utf-8)
  target_compile_definitions(studio_portable_launcher PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_portable_launcher PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
  target_link_libraries(studio_portable_launcher PRIVATE shell32 user32 bcrypt advapi32)
  add_executable(studio_update_worker apps/studio-portable/UpdateWorker.cpp)
  target_compile_definitions(studio_update_worker PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_update_worker PRIVATE studio_portable_manifest ole32 uuid advapi32)
  add_library(studio_update_checker STATIC src/ui/UpdateChecker.cpp include/studio/ui/UpdateChecker.h
    src/ui/PortableUpdate.cpp include/studio/ui/PortableUpdate.h)
  set_target_properties(studio_update_checker PROPERTIES AUTOMOC ON)
  target_compile_features(studio_update_checker PUBLIC cxx_std_20)
  target_compile_options(studio_update_checker PRIVATE /utf-8)
  target_include_directories(studio_update_checker PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_update_checker
    PUBLIC Qt6::Core Qt6::Gui Qt6::Network studio_portable_manifest
    PRIVATE OpenSSL::Crypto)
  add_library(studio_online_stream STATIC
    src/media/OnlineStream.cpp
    include/studio/media/OnlineStream.h
    src/media/BilibiliStream.cpp
    include/studio/media/BilibiliStream.h
  )
  set_target_properties(studio_online_stream PROPERTIES AUTOMOC ON)
  target_compile_features(studio_online_stream PUBLIC cxx_std_20)
  target_compile_options(studio_online_stream PRIVATE /utf-8)
  target_compile_definitions(studio_online_stream PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  # Qt6Core exports its zlib with a z_ prefix. Another zlib.h can come first (vcpkg puts
  # one next to the FFmpeg headers), so ask for the prefix here.
  target_compile_definitions(studio_online_stream PRIVATE "Z_PREFIX=")
  target_include_directories(studio_online_stream PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_online_stream PUBLIC studio_base Qt6::Core Qt6::Gui Qt6::Network PRIVATE Qt6::ZlibPrivate)

  add_library(studio_qml_bridge STATIC src/ui/QmlExportQueueModel.cpp include/studio/ui/QmlExportQueueModel.h src/ui/QmlPlayerBridge.cpp src/ui/ThumbnailProvider.cpp
    src/ui/PlaylistModel.cpp include/studio/ui/PlaylistModel.h
    src/ui/LiveTranslation.cpp src/ui/LiveTranslation.h
    src/ui/LiveSentences.cpp src/ui/LiveSentences.h
    src/ui/LiveAsr.cpp src/ui/LiveAsr.h
    src/ui/AsrAudioTap.cpp src/ui/AsrAudioTap.h
    src/ui/GameSubUpdates.h
    src/ui/GameSubController.cpp src/ui/GameSubController.h src/ui/GameSubSubtitlePolicy.h src/ui/GameSubDatabase.h
    src/ui/AsrModels.cpp src/ui/AsrModels.h
    src/ui/AsrWorker.cpp src/ui/AsrWorker.h
    src/ui/TranslationAssets.cpp src/ui/TranslationAssets.h
    src/ui/WinCaptionReader.cpp src/ui/WinCaptionReader.h
    include/studio/ui/QmlPlayerBridge.h include/studio/ui/ThumbnailProvider.h
    # Custom: the start-up format badge, same layered-window construction.
    src/media/FormatBadgeWindow.cpp
    # P4-c: the existing subtitle renderer, reused as-is (no second renderer).
    apps/studio/ui/SubtitleOverlay.cpp)
  set_source_files_properties(apps/studio/ui/SubtitleOverlay.cpp PROPERTIES COMPILE_OPTIONS /utf-8)
  # AUTOMOC: QmlPlayerBridge declares Q_OBJECT, so its meta-object has to be
  # generated. Without this the library links but every signal is unresolved.
  # Keep bridge domains explicit: no source glob or duplicate runtime state.
  target_sources(studio_qml_bridge PRIVATE
    src/ui/NvidiaVrrProfileController.cpp
    include/studio/ui/NvidiaVrrProfileController.h
    src/ui/bridge/Hardware.cpp
    src/ui/bridge/Status.cpp
    src/ui/bridge/RenderTune.cpp
    src/ui/bridge/DayNight.cpp
    src/ui/bridge/Stutter.cpp
    src/ui/bridge/Limiter.cpp
    src/ui/GameLimiter.cpp
    src/ui/bridge/Background.cpp
    src/ui/bridge/LastPictures.cpp
    src/ui/bridge/PacingProfile.cpp
    src/ui/bridge/FrameGeneration.cpp
    src/ui/bridge/Colour.cpp
    src/ui/bridge/Preferences.cpp
    src/ui/bridge/AnrDownload.cpp
    src/ui/bridge/RifeDownload.cpp
    src/ui/CaptureProbe.cpp
    src/ui/bridge/Capture.cpp
    src/ui/bridge/VirtualCaptureAudioSetup.cpp
    src/ui/bridge/VirtualCaptureAudioSetup.h
    src/ui/bridge/RemotePlay.cpp
    src/ui/bridge/Export.cpp
    src/ui/bridge/Subtitles.cpp
    src/ui/bridge/Playback.cpp
    src/ui/bridge/OnlineStream.cpp
    src/ui/DanmakuOverlay.cpp
    include/studio/ui/DanmakuOverlay.h
    src/ui/bridge/M3uImport.cpp
    src/ui/bridge/Enhancement.cpp
    src/ui/bridge/Chain.cpp
    src/ui/bridge/Recording.cpp
    src/ui/RecordingHudRenderer.cpp
    src/ui/bridge/VirtualCamera.cpp
    src/ui/bridge/View.cpp
    src/ui/bridge/Hotkeys.cpp
    # Custom (Chrome bridge): local HTTP endpoint the browser extension posts to.
    src/ui/bridge/PlaybackServer.cpp
    include/studio/ui/PlaybackServer.h
    # Local NDJSON IPC server (QLocalServer) for CLI single-instance handoff and external control.
    src/ui/bridge/LocalIpcServer.cpp
    include/studio/ui/LocalIpcServer.h
    # 性能诊断 (设置 → 关于): session, system snapshot and sampler.
    src/ui/bridge/Diagnostics.cpp
    src/ui/PerfDiagnostics.cpp
    include/studio/ui/PerfDiagnostics.h
    src/ui/PerfDiagnosticsSystem.cpp
    src/ui/PerfDiagnosticsSystem.h
    src/ui/QmlPlayerBridge_p.h)
  target_link_libraries(studio_qml_bridge PRIVATE pdh powrprof dxgi)
  set_target_properties(studio_qml_bridge PROPERTIES AUTOMOC ON)
  # Interface language (UiLanguage.h): its own small library so the streaming models,
  # which are tested without the player, translate their messages too.
  add_library(studio_ui_i18n STATIC src/ui/UiLanguage.cpp include/studio/ui/UiLanguage.h)
  target_compile_features(studio_ui_i18n PUBLIC cxx_std_20)
  target_compile_options(studio_ui_i18n PRIVATE /utf-8)
  target_include_directories(studio_ui_i18n PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_ui_i18n PUBLIC studio_base Qt6::Core)
  target_link_libraries(studio_qml_bridge PUBLIC studio_ui_i18n studio_update_checker studio_online_stream)
  add_executable(studio_playback_server_tests tests/unit/PlaybackServerTests.cpp src/ui/bridge/PlaybackServer.cpp include/studio/ui/PlaybackServer.h)
  set_target_properties(studio_playback_server_tests PROPERTIES AUTOMOC ON)
  target_compile_features(studio_playback_server_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_playback_server_tests PRIVATE studio_base Qt6::Core Qt6::Network)
  add_executable(studio_local_ipc_tests tests/unit/LocalIpcServerTests.cpp src/ui/bridge/LocalIpcServer.cpp include/studio/ui/LocalIpcServer.h)
  set_target_properties(studio_local_ipc_tests PROPERTIES AUTOMOC ON)
  target_compile_features(studio_local_ipc_tests PRIVATE cxx_std_20)
  target_compile_options(studio_local_ipc_tests PRIVATE /utf-8)
  target_include_directories(studio_local_ipc_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_local_ipc_tests PRIVATE studio_base Qt6::Core Qt6::Network)
  add_executable(studio_ui_i18n_tests tests/unit/UiLanguageTests.cpp)
  target_compile_options(studio_ui_i18n_tests PRIVATE /utf-8)
  target_link_libraries(studio_ui_i18n_tests PRIVATE studio_ui_i18n)
  qt_add_resources(studio_ui_i18n_tests "studio_i18n_tests" PREFIX "/i18n" BASE "${CMAKE_CURRENT_SOURCE_DIR}/i18n" FILES i18n/catalog.json)
  if(STUDIO_ENABLE_MOONLIGHT OR STUDIO_ENABLE_REMOTEPLAY OR STUDIO_ENABLE_XBOX)
    target_sources(studio_qml_bridge PRIVATE src/ui/StreamInputCapture.cpp include/studio/ui/StreamInputCapture.h)
  endif()
  if(STUDIO_ENABLE_XBOX)
    add_library(studio_xbox_model STATIC src/ui/XboxModel.cpp include/studio/ui/XboxModel.h)
    set_target_properties(studio_xbox_model PROPERTIES AUTOMOC ON)
    target_compile_features(studio_xbox_model PUBLIC cxx_std_20)
    target_include_directories(studio_xbox_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${FFMPEG_INCLUDE_DIRS})
    target_compile_definitions(studio_xbox_model PUBLIC STUDIO_ENABLE_XBOX=1 PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(studio_xbox_model PUBLIC studio_xbox_protocol studio_base studio_ui_i18n Qt6::Core Qt6::Gui)
    target_link_libraries(studio_qml_bridge PUBLIC studio_xbox_model)
  endif()
  if(STUDIO_ENABLE_MOONLIGHT)
    # The PC streaming model (hosts, pairing, apps, settings) is its own small library so it can be
    # tested against the mock host without the whole player.
    add_library(studio_moonlight_model STATIC src/ui/MoonlightModel.cpp include/studio/ui/MoonlightModel.h)
    set_target_properties(studio_moonlight_model PROPERTIES AUTOMOC ON)
    target_compile_features(studio_moonlight_model PUBLIC cxx_std_20)
    target_include_directories(studio_moonlight_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${FFMPEG_INCLUDE_DIRS})
    target_compile_definitions(studio_moonlight_model PUBLIC STUDIO_ENABLE_MOONLIGHT=1 PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(studio_moonlight_model PUBLIC studio_moonlight_protocol studio_base studio_ui_i18n Qt6::Core Qt6::Gui)
    target_link_libraries(studio_qml_bridge PUBLIC studio_moonlight_model)

    add_executable(studio_moonlight_model_tests tests/moonlight/ModelTests.cpp)
    target_compile_features(studio_moonlight_model_tests PRIVATE cxx_std_20)
    target_compile_definitions(studio_moonlight_model_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(studio_moonlight_model_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/moonlight)
    target_link_libraries(studio_moonlight_model_tests PRIVATE studio_moonlight_model)
  endif()
  target_compile_features(studio_qml_bridge PRIVATE cxx_std_20)
  target_include_directories(studio_qml_bridge PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/src ${FFMPEG_INCLUDE_DIRS}
    ${CMAKE_CURRENT_SOURCE_DIR}/apps/studio/ui)
  # Widgets is needed only for QFileDialog: the native file picker is the one
  # piece of the old shell worth keeping, and its own dialog is what users
  # expect from a desktop app. No QWidget UI is created.
  target_link_libraries(studio_qml_bridge PUBLIC studio_engine Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Network PRIVATE Qt6::GuiPrivate shell32 ole32 oleaut32 uiautomationcore iphlpapi ws2_32 ${FFMPEG_LIBRARIES})
  add_executable(studio_gamesub_host_tests tests/unit/GameSubSubtitlePolicyTests.cpp)
  target_compile_features(studio_gamesub_host_tests PRIVATE cxx_std_20)
  target_compile_options(studio_gamesub_host_tests PRIVATE /utf-8)
  target_include_directories(studio_gamesub_host_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_gamesub_paths_tests tests/unit/GameSubPathsTests.cpp)
  target_compile_features(studio_gamesub_paths_tests PRIVATE cxx_std_20)
  target_include_directories(studio_gamesub_paths_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME studio_gamesub_paths COMMAND studio_gamesub_paths_tests "${CMAKE_CURRENT_BINARY_DIR}/gamesub-path-test")
  add_executable(studio_video_overlay_layout_tests tests/unit/VideoOverlayLayoutTests.cpp)
  target_compile_features(studio_video_overlay_layout_tests PRIVATE cxx_std_20)
  target_include_directories(studio_video_overlay_layout_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME studio_video_overlay_layout COMMAND studio_video_overlay_layout_tests)
  add_executable(studio_playlist_tests tests/unit/PlaylistModelTests.cpp src/ui/PlaylistModel.cpp include/studio/ui/PlaylistModel.h)
  set_target_properties(studio_playlist_tests PROPERTIES AUTOMOC ON)
  target_compile_features(studio_playlist_tests PRIVATE cxx_std_20)
  target_compile_options(studio_playlist_tests PRIVATE /utf-8)
  target_include_directories(studio_playlist_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_playlist_tests PRIVATE Qt6::Core studio_base)
  find_package(Qt6 COMPONENTS Test)
  if(TARGET Qt6::Test)
    add_executable(studio_online_stream_tests
      tests/unit/OnlineStreamTests.cpp
      src/ui/DanmakuOverlay.cpp
      include/studio/ui/DanmakuOverlay.h
    )
    set_target_properties(studio_online_stream_tests PROPERTIES AUTOMOC ON)
    target_compile_features(studio_online_stream_tests PRIVATE cxx_std_20)
    target_compile_options(studio_online_stream_tests PRIVATE /utf-8)
    target_compile_definitions(studio_online_stream_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_include_directories(studio_online_stream_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(studio_online_stream_tests PRIVATE studio_online_stream Qt6::Test Qt6::ZlibPrivate)
    target_compile_definitions(studio_online_stream_tests PRIVATE "Z_PREFIX=")
    add_test(NAME studio_online_stream COMMAND studio_online_stream_tests)
    add_executable(studio_live_translation_tests tests/integration/LiveTranslationTests.cpp)
    target_compile_features(studio_live_translation_tests PRIVATE cxx_std_20)
    target_compile_options(studio_live_translation_tests PRIVATE /utf-8)
    target_link_libraries(studio_live_translation_tests PRIVATE studio_qml_bridge Qt6::Test)
    add_executable(studio_audio_volume_bridge_tests tests/integration/AudioVolumeBridgeTests.cpp)
    target_compile_features(studio_audio_volume_bridge_tests PRIVATE cxx_std_20)
    target_compile_options(studio_audio_volume_bridge_tests PRIVATE /utf-8)
    target_link_options(studio_audio_volume_bridge_tests PRIVATE /STACK:8388608)
    target_link_libraries(studio_audio_volume_bridge_tests PRIVATE studio_qml_bridge Qt6::Test)
    add_executable(studio_capture_query_bridge_tests tests/integration/CaptureQueryBridgeTests.cpp)
    target_compile_features(studio_capture_query_bridge_tests PRIVATE cxx_std_20)
    target_compile_options(studio_capture_query_bridge_tests PRIVATE /utf-8)
    target_link_options(studio_capture_query_bridge_tests PRIVATE /STACK:8388608)
    target_include_directories(studio_capture_query_bridge_tests PRIVATE ${FFMPEG_INCLUDE_DIRS} apps/studio/ui)
    target_link_libraries(studio_capture_query_bridge_tests PRIVATE studio_qml_bridge)
    if(STUDIO_ENABLE_REMOTEPLAY)
      add_executable(studio_ps5_form_bridge_tests tests/integration/Ps5FormBridgeTests.cpp)
      target_compile_features(studio_ps5_form_bridge_tests PRIVATE cxx_std_20)
      target_compile_options(studio_ps5_form_bridge_tests PRIVATE /utf-8)
      target_link_options(studio_ps5_form_bridge_tests PRIVATE /STACK:8388608)
      target_include_directories(studio_ps5_form_bridge_tests PRIVATE ${FFMPEG_INCLUDE_DIRS} apps/studio/ui)
      target_link_libraries(studio_ps5_form_bridge_tests PRIVATE studio_qml_bridge)
    endif()
    add_executable(studio_record_multipass_pref_tests tests/integration/RecordMultipassPreferenceTests.cpp)
    target_compile_features(studio_record_multipass_pref_tests PRIVATE cxx_std_20)
    target_compile_options(studio_record_multipass_pref_tests PRIVATE /utf-8)
    target_link_options(studio_record_multipass_pref_tests PRIVATE /STACK:8388608)
    target_link_libraries(studio_record_multipass_pref_tests PRIVATE studio_qml_bridge Qt6::Test)
    add_executable(studio_qml_rife_availability_tests tests/integration/QmlRifeAvailabilityTests.cpp)
    target_compile_features(studio_qml_rife_availability_tests PRIVATE cxx_std_20)
    target_compile_options(studio_qml_rife_availability_tests PRIVATE /utf-8)
    target_link_options(studio_qml_rife_availability_tests PRIVATE /STACK:8388608)
    target_include_directories(studio_qml_rife_availability_tests PRIVATE ${FFMPEG_INCLUDE_DIRS} apps/studio/ui)
    target_link_libraries(studio_qml_rife_availability_tests PRIVATE studio_qml_bridge Qt6::Test)
    add_executable(studio_nr_lab_playback_tests tests/integration/NrLabPlaybackTests.cpp)
    target_compile_features(studio_nr_lab_playback_tests PRIVATE cxx_std_20)
    target_compile_options(studio_nr_lab_playback_tests PRIVATE /utf-8)
    target_link_options(studio_nr_lab_playback_tests PRIVATE /STACK:8388608)
    target_link_libraries(studio_nr_lab_playback_tests PRIVATE studio_qml_bridge)
    add_executable(studio_update_checker_tests tests/unit/UpdateCheckerTests.cpp)
    set_target_properties(studio_update_checker_tests PROPERTIES AUTOMOC ON)
    target_compile_options(studio_update_checker_tests PRIVATE /utf-8)
    target_link_libraries(studio_update_checker_tests PRIVATE studio_update_checker Qt6::Test)
    add_executable(studio_playlist_window_tests tests/qml/PlaylistWindowTests.cpp)
    target_compile_features(studio_playlist_window_tests PRIVATE cxx_std_20)
    target_compile_options(studio_playlist_window_tests PRIVATE /utf-8)
    target_include_directories(studio_playlist_window_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_definitions(studio_playlist_window_tests PRIVATE STUDIO_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    target_link_libraries(studio_playlist_window_tests PRIVATE studio_qml_bridge Qt6::Test)
    # Enhancement hotkeys: bridge actions, persistence and the production shell.
    add_executable(studio_enhancement_hotkey_tests tests/integration/EnhancementHotkeyTests.cpp)
    target_compile_features(studio_enhancement_hotkey_tests PRIVATE cxx_std_20)
    target_compile_options(studio_enhancement_hotkey_tests PRIVATE /utf-8)
    target_link_options(studio_enhancement_hotkey_tests PRIVATE /STACK:8388608)
    target_include_directories(studio_enhancement_hotkey_tests PRIVATE ${FFMPEG_INCLUDE_DIRS} apps/studio/ui)
    target_compile_definitions(studio_enhancement_hotkey_tests PRIVATE STUDIO_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    target_link_libraries(studio_enhancement_hotkey_tests PRIVATE studio_qml_bridge Qt6::Test)
  endif()
  # Wrap rules of the enhancement hotkeys: header-only, no Qt.
  add_executable(studio_screen_pacing_tests tests/unit/ScreenPacingTests.cpp)
  target_compile_features(studio_screen_pacing_tests PRIVATE cxx_std_20)
  target_compile_options(studio_screen_pacing_tests PRIVATE /utf-8)
  target_include_directories(studio_screen_pacing_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_day_night_tests tests/unit/DayNightTests.cpp src/engine/PresetLibrary.cpp src/engine/EffectChain.cpp)
  target_compile_features(studio_day_night_tests PRIVATE cxx_std_20)
  target_compile_options(studio_day_night_tests PRIVATE /utf-8)
  target_link_options(studio_day_night_tests PRIVATE /STACK:33554432)
  target_link_libraries(studio_day_night_tests PRIVATE studio_base)
  add_executable(studio_hotkey_cycle_tests tests/unit/HotkeyCycleTests.cpp)
  target_compile_features(studio_hotkey_cycle_tests PRIVATE cxx_std_20)
  target_compile_options(studio_hotkey_cycle_tests PRIVATE /utf-8)
  # The version the app reports is the same value the resource file uses, so the UI
  # cannot drift from it.
  target_compile_definitions(studio_qml_bridge PRIVATE STUDIO_VERSION="${STUDIO_VERSION}")
  # libass (ISC) + FreeType/FriBidi/HarfBuzz, static, for full ASS/SSA effect
  # subtitles. Local prebuilt tree only (vcpkg x64-windows-static-md); never in
  # source Git. Without it ASS tracks fall back to the built-in styled renderer.
  set(STUDIO_LIBASS_ROOT "" CACHE PATH "libass static install prefix (include/ass/ass.h, lib/ass.lib)")
  if(STUDIO_LIBASS_ROOT AND EXISTS "${STUDIO_LIBASS_ROOT}/include/ass/ass.h")
    target_sources(studio_qml_bridge PRIVATE apps/studio/ui/AssSubtitleRenderer.cpp apps/studio/ui/AssSubtitleRenderer.h)
    set_source_files_properties(apps/studio/ui/AssSubtitleRenderer.cpp PROPERTIES COMPILE_OPTIONS /utf-8)
    target_include_directories(studio_qml_bridge PRIVATE "${STUDIO_LIBASS_ROOT}/include")
    target_compile_definitions(studio_qml_bridge PRIVATE STUDIO_HAS_LIBASS=1)
    foreach(lib ass harfbuzz fribidi freetype libpng16 zs bz2 brotlidec brotlicommon)
      target_link_libraries(studio_qml_bridge PRIVATE "${STUDIO_LIBASS_ROOT}/lib/${lib}.lib")
    endforeach()
    target_link_libraries(studio_qml_bridge PRIVATE gdi32 dwrite)
    message(STATUS "libass: ${STUDIO_LIBASS_ROOT}")
  else()
    message(STATUS "libass: not configured; ASS effects use the built-in styled renderer")
  endif()

  # The QML module is deployed as plain files next to the executable rather
  # than compiled into a resource: the qmldir-based module keeps the .qml
  # editable in a build tree, which matters while the interface is still being
  # worked on. A packaged release can switch to compiling them in.
  # WIN32: a GUI subsystem binary. Without it a console window follows the app
  # around, which is not what a player should look like. Diagnostics still reach
  # the log file through the logger.
  add_executable(studio_qml_ui WIN32 apps/studio-qml/main.cpp apps/studio-qml/ProfileInstance.cpp apps/studio-qml/GameSubSelfTest.cpp
    src/ui/QmlDataDirectory.cpp src/ui/QmlDiskCache.cpp)
  target_compile_definitions(studio_qml_ui PRIVATE STUDIO_GAMESUB_SELFTEST_VERSION="${STUDIO_DISPLAY_VERSION}")
  add_dependencies(studio_qml_ui studio_virtualcam_components)
  # The frame rate limiter games load, for both word sizes (GameLimiter.h).
  add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/game-limiter/game-limiter64.exe"
    COMMAND cmd /c "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build-game-limiter.cmd" "${CMAKE_BINARY_DIR}/game-limiter"
    DEPENDS tools/game_limiter/LimiterDll.cpp tools/game_limiter/LimiterInject.cpp tools/game_limiter/LimiterShared.h scripts/build-game-limiter.cmd VERBATIM)
  add_custom_target(studio_game_limiter DEPENDS "${CMAKE_BINARY_DIR}/game-limiter/game-limiter64.exe")
  add_dependencies(studio_qml_ui studio_game_limiter)
  # The diagnostics dialog runs it from the program folder.
  add_dependencies(studio_qml_ui studio_frame_analyzer)
  if(STUDIO_UPDATE_PUBLIC_KEY)
    add_dependencies(studio_qml_ui studio_portable_launcher studio_update_worker)
  endif()
  if(STUDIO_UPDATE_TEST_PORT)
    target_compile_definitions(studio_qml_ui PRIVATE STUDIO_PORTABLE_UPDATE_TEST=1)
  endif()
  if(STUDIO_ENABLE_LIBDOVI)
    add_custom_target(studio_libdovi_runtime ALL
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${STUDIO_LIBDOVI_RUNTIME}" "$<TARGET_FILE_DIR:studio_qml_ui>")
    add_dependencies(studio_qml_ui studio_libdovi_runtime)
  endif()
  # The QML copy is its own always-run step rather than a POST_BUILD of the link:
  # its two long E:/项目 paths on the link statement pushed that command past
  # CMake's response-file threshold, and link.exe reads response files in the
  # ANSI code page (the UTF-8 Qt library paths then fail to open).
  add_custom_target(studio_qml_files ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/qml ${CMAKE_CURRENT_BINARY_DIR}/qml
    COMMENT "Copying QML")
  add_dependencies(studio_qml_ui studio_qml_files)
  # Interface translations (设置 → 界面语言): one catalog, compiled in so a package
  # cannot ship without it. scripts/i18n/ builds it from the source strings.
  qt_add_resources(studio_qml_ui "studio_i18n" PREFIX "/i18n" BASE "${CMAKE_CURRENT_SOURCE_DIR}/i18n" FILES i18n/catalog.json)
  set(STUDIO_VB_CABLE_PACKAGE "" CACHE FILEPATH "Original VB-Audio Pack46 ZIP to include for optional offline installation")
  if(STUDIO_VB_CABLE_PACKAGE)
    file(SHA256 "${STUDIO_VB_CABLE_PACKAGE}" studio_vb_cable_sha256)
    if(NOT studio_vb_cable_sha256 STREQUAL "bc44e8974191a5a2427d6c979e2dab08dbb09925f3f435dfa2f0ba3e45b6eb90")
      message(FATAL_ERROR "STUDIO_VB_CABLE_PACKAGE must be the original VB-Audio Pack46 ZIP")
    endif()
    set_source_files_properties("${STUDIO_VB_CABLE_PACKAGE}" PROPERTIES QT_RESOURCE_ALIAS "VBCABLE_Driver_Pack46.zip")
    qt_add_resources(studio_qml_ui "studio_optional_vb_cable" PREFIX "/optional-drivers"
      FILES "${STUDIO_VB_CABLE_PACKAGE}" OPTIONS -no-compress)
  endif()
  target_compile_features(studio_qml_ui PRIVATE cxx_std_20)
  # Every thread without an explicit size (UI, engine, export worker) reserves the
  # image default. The 32-node EffectChain is 45 KB and the bridge, preset and
  # engine frames hold several (2026-10-18: bridge constructor 400 KB,
  # EngineController::run 385 KB), so 1 MB no longer leaves a safe margin.
  # Reserve only: pages are committed as they are touched.
  target_link_options(studio_qml_ui PRIVATE /STACK:8388608)
  # Qt6::CorePrivate only for QUnifiedTimer's slow mode behind --slow-animations.
  target_link_libraries(studio_qml_ui PRIVATE studio_qml_bridge studio_engine Qt6::CorePrivate dbghelp ole32)

  add_executable(studio_qml_data_tests tests/unit/QmlDataDirectoryTests.cpp src/ui/QmlDataDirectory.cpp)
  add_executable(studio_game_passthrough_tests tests/integration/GamePassthroughTests.cpp)
  add_executable(studio_game_mode_policy_tests tests/unit/GameModePolicyTests.cpp)
  add_executable(studio_capture_capability_tests tests/unit/CaptureCapabilityTests.cpp)
  add_executable(studio_dshow_format_discovery_tests tests/unit/DirectShowFormatDiscoveryTests.cpp)
  target_compile_features(studio_dshow_format_discovery_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_dshow_format_discovery_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(studio_dshow_format_discovery_tests PRIVATE /utf-8)
  target_include_directories(studio_dshow_format_discovery_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_dshow_format_discovery_tests PRIVATE ole32 oleaut32 strmiids uuid)
  target_compile_features(studio_capture_capability_tests PRIVATE cxx_std_20)
  target_compile_options(studio_capture_capability_tests PRIVATE /utf-8)
  target_include_directories(studio_capture_capability_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_features(studio_game_mode_policy_tests PRIVATE cxx_std_20)
  target_include_directories(studio_game_mode_policy_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_features(studio_game_passthrough_tests PRIVATE cxx_std_20)
  target_compile_options(studio_game_passthrough_tests PRIVATE /utf-8)
  target_link_libraries(studio_game_passthrough_tests PRIVATE studio_qml_bridge)
  add_executable(studio_subtitle_cache_tests tests/integration/SubtitleCacheTests.cpp)
  target_compile_features(studio_subtitle_cache_tests PRIVATE cxx_std_20)
  target_compile_options(studio_subtitle_cache_tests PRIVATE /utf-8)
  target_link_libraries(studio_subtitle_cache_tests PRIVATE studio_engine)
  target_compile_features(studio_qml_data_tests PRIVATE cxx_std_20)
  target_include_directories(studio_qml_data_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  # The per-build QML disk cache folder (QmlDiskCache.h).
  add_executable(studio_qml_cache_tests tests/unit/QmlDiskCacheTests.cpp src/ui/QmlDiskCache.cpp)
  target_compile_features(studio_qml_cache_tests PRIVATE cxx_std_20)
  target_compile_options(studio_qml_cache_tests PRIVATE /utf-8)
  target_include_directories(studio_qml_cache_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_qml_cache_tests PRIVATE Qt6::Core)

  add_executable(studio_portable_cleanup_tests tests/unit/PortableCleanupTests.cpp src/ui/QmlDiskCache.cpp)
  target_compile_features(studio_portable_cleanup_tests PRIVATE cxx_std_20)
  target_compile_options(studio_portable_cleanup_tests PRIVATE /utf-8)
  target_compile_definitions(studio_portable_cleanup_tests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_portable_cleanup_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_portable_cleanup_tests PRIVATE Qt6::Core bcrypt advapi32)

  # G0.6: Theme easing curves read back through QML against the design's CSS curves.
  # Loads qml/ from the source tree; runs offscreen with the Qt bin directory on PATH.
  add_executable(studio_qml_easing_tests tests/qml/QmlEasingTests.cpp)
  target_compile_features(studio_qml_easing_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_qml_easing_tests PRIVATE STUDIO_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
  target_link_libraries(studio_qml_easing_tests PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick)

  # G1.6: component smoke tests (Qt Quick Test), tests/qml/quick/tst_*.qml.
  find_package(Qt6 COMPONENTS QuickTest)
  if(TARGET Qt6::QuickTest)
    add_executable(studio_qml_quick_tests tests/qml/QuickSmokeTests.cpp)
    set_target_properties(studio_qml_quick_tests PROPERTIES AUTOMOC ON)
    target_compile_features(studio_qml_quick_tests PRIVATE cxx_std_20)
    target_compile_definitions(studio_qml_quick_tests PRIVATE
      STUDIO_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
      QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/qml/quick")
    target_link_libraries(studio_qml_quick_tests PRIVATE Qt6::Qml Qt6::Quick Qt6::QuickTest)
    target_include_directories(studio_qml_quick_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    # testLanguage (QuickSmokeTests.cpp): real translations for text-fit checks.
    target_compile_options(studio_qml_quick_tests PRIVATE /utf-8)
    target_link_libraries(studio_qml_quick_tests PRIVATE studio_ui_i18n)
    qt_add_resources(studio_qml_quick_tests "studio_i18n_quick_tests" PREFIX "/i18n" BASE "${CMAKE_CURRENT_SOURCE_DIR}/i18n" FILES i18n/catalog.json)
  endif()
endif()

# Qt + D3D12 host probe (S3.0): answers whether Qt can host the native video
# swapchain window without costing present latency. Diagnostic only.
if(STUDIO_BUILD_QT_PROBE AND Qt6_FOUND)
  add_executable(studio_qt_probe tools/qt_probe/main.cpp)
  target_compile_features(studio_qt_probe PRIVATE cxx_std_20)
  target_link_libraries(studio_qt_probe PRIVATE studio_engine Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2)
endif()

add_executable(studio_sr_reconstruction_tests tests/integration/SrReconstructionTests.cpp)
  target_compile_features(studio_sr_reconstruction_tests PRIVATE cxx_std_20)
  target_include_directories(studio_sr_reconstruction_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_sr_reconstruction_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_sr_reconstruction_tests PRIVATE studio_engine)
  target_compile_features(studio_depth_response_tests PRIVATE cxx_std_20)
  target_include_directories(studio_depth_response_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_definitions(studio_depth_response_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_depth_response_tests PRIVATE studio_engine)
  add_executable(studio_bidirectional_flow_tests tests/integration/BidirectionalFlowTests.cpp)
  target_compile_features(studio_bidirectional_flow_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_bidirectional_flow_tests PRIVATE studio_pipeline studio_nvof)
  # sub-pixel flow refinement (FlowSubpixel.hlsl).
  add_executable(studio_flow_subpixel_tests tests/integration/FlowSubpixelTests.cpp)
  target_compile_features(studio_flow_subpixel_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_flow_subpixel_tests PRIVATE studio_pipeline)
  add_dependencies(studio_flow_subpixel_tests studio_shader_flow_subpixel studio_shader_nr_motion_median)
  target_compile_features(studio_motion_validation_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_motion_validation_tests PRIVATE studio_pipeline)
  add_executable(studio_repair_shader_tests tests/integration/RepairShaderTests.cpp)
  add_executable(studio_nr_downsample_encode_gpu_tests tests/integration/NrDownsampleEncodeGpuTests.cpp)
  target_compile_features(studio_nr_downsample_encode_gpu_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_downsample_encode_gpu_tests PRIVATE studio_pipeline)
  add_executable(studio_nr_temporal_gpu_tests tests/integration/NrTemporalGpuTests.cpp)
  add_executable(studio_nr_correction_gpu_tests tests/integration/NrCorrectionGpuTests.cpp)
  target_compile_features(studio_nr_correction_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(studio_nr_correction_gpu_tests PRIVATE /utf-8)
  target_link_libraries(studio_nr_correction_gpu_tests PRIVATE studio_pipeline)
  # Stage-4 defect-audit assertions: GPU-free checks on the architecture-spoof
  # scope and the Ampere re-label policy (see docs/NR_FG_OPTIMIZATION_PLAN_2026-09-29.md).
  # Stage-6 anti-flicker tier assertions (GPU-free: enum narrowing, flat/list
  # agreement, validation, chain-node carry).
  add_executable(studio_nr_antiflicker_tests tests/integration/NrAntiFlickerTests.cpp)
  target_compile_features(studio_nr_antiflicker_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_antiflicker_tests PRIVATE studio_engine)
  # Stage-5 output-stabiliser acceptance (anti-flicker, default off).
  add_executable(studio_nr_hold_gpu_tests tests/integration/NrHoldGpuTests.cpp)
  target_compile_features(studio_nr_hold_gpu_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_hold_gpu_tests PRIVATE studio_pipeline)
  # NR inference reuse: frame selection, Auto controller and settings (GPU-free),
  # and the reuse pass on real D3D12 dispatches.
  add_executable(studio_nr_reuse_tests tests/unit/NrReuseTests.cpp)
  target_compile_features(studio_nr_reuse_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_reuse_tests PRIVATE studio_engine)
  add_executable(studio_nr_reuse_gpu_tests tests/integration/NrReuseGpuTests.cpp)
  target_compile_features(studio_nr_reuse_gpu_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_reuse_gpu_tests PRIVATE studio_pipeline)
  add_executable(studio_nr_runtime_assertion_tests tests/integration/NrRuntimeAssertionTests.cpp)
  target_compile_features(studio_nr_runtime_assertion_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_runtime_assertion_tests PRIVATE studio_pipeline)
  add_executable(studio_nr_video_quality_probe tests/integration/NrVideoQualityProbe.cpp)
  target_compile_features(studio_nr_video_quality_probe PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_video_quality_probe PRIVATE studio_engine)
  # NR inference reuse against full inference on a real video (offline readbacks).
  add_executable(studio_nr_reuse_quality_probe tests/integration/NrReuseQualityProbe.cpp)
  target_compile_features(studio_nr_reuse_quality_probe PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_reuse_quality_probe PRIVATE studio_engine)
  add_executable(studio_nr_dynamic_size_experiment tests/perf/NrDynamicSizeExperiment.cpp)
  target_compile_features(studio_nr_dynamic_size_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_dynamic_size_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_dynamic_size_experiment PRIVATE studio_ngx)

  add_executable(studio_nr_model_preset_experiment tests/perf/NrModelPresetExperiment.cpp)
  add_executable(studio_nr_model_weight_codec_tests EXCLUDE_FROM_ALL tests/integration/NrModelWeightCodecTests.cpp)
  target_compile_options(studio_nr_model_weight_codec_tests PRIVATE /utf-8)
  target_link_libraries(studio_nr_model_weight_codec_tests PRIVATE studio_ngx)
  target_compile_features(studio_nr_model_preset_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_model_preset_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_model_preset_experiment PRIVATE studio_ngx)
  add_executable(studio_nr_concurrent_create_experiment tests/perf/NrConcurrentCreateExperiment.cpp)
  target_compile_features(studio_nr_concurrent_create_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_concurrent_create_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_concurrent_create_experiment PRIVATE studio_ngx)
  add_executable(studio_nr_rebuild_benchmark tests/perf/NrRebuildBenchmark.cpp)
  target_compile_features(studio_nr_rebuild_benchmark PRIVATE cxx_std_20)
  target_compile_options(studio_nr_rebuild_benchmark PRIVATE /utf-8)
  target_link_libraries(studio_nr_rebuild_benchmark PRIVATE studio_engine)
  add_executable(studio_nr_static_input_experiment tests/perf/NrStaticInputExperiment.cpp)
  target_compile_features(studio_nr_static_input_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_static_input_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_static_input_experiment PRIVATE studio_engine bcrypt)
  add_executable(studio_duplicate_gpu_experiment tests/perf/DuplicateGpuExperiment.cpp)
  target_compile_features(studio_duplicate_gpu_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_duplicate_gpu_experiment PRIVATE /utf-8)
  target_link_libraries(studio_duplicate_gpu_experiment PRIVATE studio_engine d3dcompiler)
  add_executable(studio_nr_paused_residual_experiment tests/perf/NrPausedResidualExperiment.cpp)
  target_compile_features(studio_nr_paused_residual_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_paused_residual_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_paused_residual_experiment PRIVATE studio_engine bcrypt)
  add_executable(studio_paused_present_experiment tests/perf/PausedPresentExperiment.cpp)
  target_compile_features(studio_paused_present_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_paused_present_experiment PRIVATE /utf-8)
  target_link_libraries(studio_paused_present_experiment PRIVATE studio_engine)
  add_executable(studio_nr_gpu_competition_load tests/perf/NrGpuCompetitionLoad.cpp)
  target_compile_features(studio_nr_gpu_competition_load PRIVATE cxx_std_20)
  target_compile_options(studio_nr_gpu_competition_load PRIVATE /utf-8)
  target_link_libraries(studio_nr_gpu_competition_load PRIVATE studio_engine)
  add_executable(studio_nr_recent_cache_experiment tests/perf/NrRecentCacheExperiment.cpp)
  add_executable(studio_nr_prewarm_experiment tests/perf/NrPrewarmExperiment.cpp)
  target_compile_features(studio_nr_prewarm_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_prewarm_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_prewarm_experiment PRIVATE studio_engine)
  add_executable(studio_ngx_compute_queue_experiment tests/perf/NgxComputeQueueExperiment.cpp)
  target_compile_features(studio_ngx_compute_queue_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_ngx_compute_queue_experiment PRIVATE /utf-8)
  target_link_libraries(studio_ngx_compute_queue_experiment PRIVATE studio_engine)
  add_executable(studio_nr_graph_queue_experiment tests/perf/NrGraphQueueExperiment.cpp)
  target_compile_features(studio_nr_graph_queue_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_graph_queue_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_graph_queue_experiment PRIVATE studio_engine)
  add_executable(studio_nr_mixed_resolution_experiment tests/perf/NrMixedResolutionExperiment.cpp)
  target_compile_features(studio_nr_mixed_resolution_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_mixed_resolution_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_mixed_resolution_experiment PRIVATE studio_engine)
  add_executable(studio_nr_auto_controller_tests tests/perf/AutoNrControllerTests.cpp)
  target_compile_features(studio_nr_auto_controller_tests PRIVATE cxx_std_20)
  target_include_directories(studio_nr_auto_controller_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_nr_auto_pool_experiment tests/perf/NrAutoPoolExperiment.cpp)
  target_compile_features(studio_nr_auto_pool_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_auto_pool_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_auto_pool_experiment PRIVATE studio_engine)
  add_executable(studio_nr_letterbox_experiment tests/perf/NrLetterboxExperiment.cpp)
  target_compile_features(studio_nr_letterbox_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_letterbox_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_letterbox_experiment PRIVATE studio_engine)
  add_executable(studio_nr_queue_migration_experiment tests/perf/NrQueueMigrationExperiment.cpp)
  target_compile_features(studio_nr_queue_migration_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_queue_migration_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_queue_migration_experiment PRIVATE studio_engine)
  add_executable(studio_nr_export_pipeline_experiment tests/perf/NrExportPipelineExperiment.cpp)
  target_compile_features(studio_nr_export_pipeline_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_export_pipeline_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_export_pipeline_experiment PRIVATE studio_engine)
  target_compile_features(studio_nr_recent_cache_experiment PRIVATE cxx_std_20)
  target_compile_options(studio_nr_recent_cache_experiment PRIVATE /utf-8)
  target_link_libraries(studio_nr_recent_cache_experiment PRIVATE studio_engine bcrypt)
  add_executable(studio_nr_core_cache_contract_tests tests/perf/NrCoreCacheContractTests.cpp)
  target_compile_features(studio_nr_core_cache_contract_tests PRIVATE cxx_std_20)
  target_compile_options(studio_nr_core_cache_contract_tests PRIVATE /utf-8)
  target_link_libraries(studio_nr_core_cache_contract_tests PRIVATE studio_engine)
  target_compile_features(studio_nr_temporal_gpu_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_nr_temporal_gpu_tests PRIVATE studio_pipeline)
  add_executable(studio_gpu_timing_tests tests/integration/GpuTimingTests.cpp)
  target_compile_features(studio_gpu_timing_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_gpu_timing_tests PRIVATE studio_pipeline)
  target_compile_features(studio_repair_shader_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_repair_shader_tests PRIVATE studio_pipeline)
  target_include_directories(studio_repair_fg_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_compile_features(studio_repair_fg_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_repair_fg_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(studio_repair_fg_tests PRIVATE studio_pipeline studio_sinks studio_nvof)

  # Headless quality-core runner (Playbook R3.3): the phase5 gate's quality
  add_library(studio_engine STATIC src/engine/EngineController.cpp src/engine/EngineWatchdog.cpp src/engine/CaptureDriverWorker.cpp src/engine/PreviewGpuSession.cpp src/engine/CaptureGraphPreparation.cpp src/engine/EngineControllerImage.cpp src/engine/PosterFrame.cpp src/engine/EffectChain.cpp src/engine/PresetLibrary.cpp src/ui/PlayerUiFacade.cpp src/engine/TiledImageProcessor.cpp src/engine/PresetStore.cpp src/engine/VideoPresenter.cpp src/engine/DisplayStateService.cpp src/engine/VideoExportJob.cpp src/engine/ExportStreams.cpp src/engine/ExportQueue.cpp src/engine/ExportJobManager.cpp src/engine/Subtitles.cpp src/engine/FgCompatibilityProbe.cpp src/engine/LiveRecorder.cpp src/engine/LiveScreenshot.cpp src/engine/LastPicture.cpp src/engine/ReplayBuffer.cpp)
  target_sources(studio_pipeline PRIVATE src/guidance/AmdOpticalFlow.cpp
    src/guidance/GpuDisOpticalFlow.cpp third_party/gpu-dis/src/gpu/native_strict_dis_provider.cpp)
  target_include_directories(studio_pipeline PRIVATE third_party/gpu-dis/src/gpu)
  include(cmake/StudioGpuDis.cmake)
  studio_add_compute_shader(studio_shader_gpu_dis_luma GpuDisLuma)
  studio_add_compute_shader(studio_shader_gpu_dis_validate GpuDisValidate)
  add_dependencies(studio_pipeline studio_shader_gpu_dis studio_shader_gpu_dis_luma studio_shader_gpu_dis_validate)
  if(EXISTS "${STUDIO_FIDELITYFX_ROOT}/bin/ffx_sdk/ffx_opticalflow_x64.lib")
    target_compile_definitions(studio_pipeline PRIVATE STUDIO_HAS_AMD_OF=1)
    target_include_directories(studio_pipeline PRIVATE "${STUDIO_FIDELITYFX_ROOT}/include")
    target_link_libraries(studio_pipeline PRIVATE
      "${STUDIO_FIDELITYFX_ROOT}/bin/ffx_sdk/ffx_opticalflow_x64.lib"
      "${STUDIO_FIDELITYFX_ROOT}/bin/ffx_sdk/ffx_backend_dx12_x64.lib")
  endif()
  target_compile_features(studio_engine PUBLIC cxx_std_20)
  target_sources(studio_engine PRIVATE src/engine/NrLabRecipe.cpp)
  target_sources(studio_engine PRIVATE src/engine/GpuOverlayPass.cpp)
  target_sources(studio_engine PRIVATE src/engine/VirtualCamera.cpp src/virtualcam/CameraRegistration.cpp)
  target_link_libraries(studio_engine PUBLIC studio_virtualcam_transport advapi32)
  # On-screen text for live translation: OCR reading logic (portable, ported from
  # VI Translator, MIT) and the Windows OCR reader of the presented picture.
  target_sources(studio_engine PRIVATE src/engine/ScreenText.cpp src/engine/ScreenTextCapture.cpp)
  target_link_libraries(studio_engine PRIVATE windowsapp)
  add_dependencies(studio_engine studio_shader_virtual_camera_nv12)
  target_compile_options(studio_engine PRIVATE /utf-8)
  target_compile_definitions(studio_engine PUBLIC STUDIO_PROJECT_ROOT="${CMAKE_CURRENT_SOURCE_DIR}" STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_link_libraries(studio_engine PUBLIC studio_pipeline studio_sources studio_sinks studio_ngx studio_nvof)
  target_sources(studio_engine PRIVATE src/engine/ConsoleAimReadback.cpp)
  add_executable(studio_vfg_export_probe tests/integration/VfgExportProbe.cpp)
  target_compile_features(studio_vfg_export_probe PRIVATE cxx_std_20)
  target_compile_options(studio_vfg_export_probe PRIVATE /utf-8)
  target_link_libraries(studio_vfg_export_probe PRIVATE studio_engine)
  add_executable(studio_video_ai_export_probe tests/integration/VideoAiExportProbe.cpp)
  target_compile_features(studio_video_ai_export_probe PRIVATE cxx_std_20)
  target_compile_options(studio_video_ai_export_probe PRIVATE /utf-8)
  target_link_libraries(studio_video_ai_export_probe PRIVATE studio_engine)
  add_executable(studio_preset_library_tests tests/unit/PresetLibraryTests.cpp src/engine/PresetLibrary.cpp src/engine/EffectChain.cpp)
target_link_options(studio_preset_library_tests PRIVATE /STACK:33554432) # Preset apply recurses over 21 KB ChainConfiguration frames; the default 1 MB stack is too close to the edge.
add_executable(studio_hdr_tuning_tests tests/unit/HdrOutputTuningTests.cpp src/engine/PresetLibrary.cpp src/engine/EffectChain.cpp)
target_compile_features(studio_hdr_tuning_tests PRIVATE cxx_std_20)
target_include_directories(studio_hdr_tuning_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
# studio_base carries /utf-8 and NOMINMAX (PresetLibrary.cpp has Chinese literals and uses std::max).
target_link_libraries(studio_hdr_tuning_tests PRIVATE studio_base)
target_link_options(studio_hdr_tuning_tests PRIVATE /STACK:33554432)
  target_compile_features(studio_preset_library_tests PRIVATE cxx_std_20)
  target_include_directories(studio_preset_library_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_preset_library_tests PRIVATE studio_base)
  add_executable(studio_anr_settings_tests tests/unit/AnrSettingsTests.cpp src/engine/PresetLibrary.cpp src/engine/PresetStore.cpp src/engine/EffectChain.cpp)
  target_compile_features(studio_anr_settings_tests PRIVATE cxx_std_20)
  target_link_libraries(studio_anr_settings_tests PRIVATE studio_base)
  target_compile_options(studio_anr_settings_tests PRIVATE /utf-8)
  target_compile_definitions(studio_anr_settings_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  add_executable(studio_vfg_settings_tests tests/unit/VfgSettingsTests.cpp src/engine/PresetLibrary.cpp src/engine/PresetStore.cpp src/engine/EffectChain.cpp)
  target_compile_features(studio_vfg_settings_tests PRIVATE cxx_std_20)
  target_compile_options(studio_vfg_settings_tests PRIVATE /utf-8)
  target_compile_definitions(studio_vfg_settings_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_vfg_settings_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_vfg_settings_tests PRIVATE studio_base)
  add_executable(studio_video_ai_settings_tests tests/unit/VideoAiSettingsTests.cpp src/engine/PresetLibrary.cpp src/engine/PresetStore.cpp src/engine/EffectChain.cpp)
  target_compile_features(studio_video_ai_settings_tests PRIVATE cxx_std_20)
  target_compile_options(studio_video_ai_settings_tests PRIVATE /utf-8)
  target_compile_definitions(studio_video_ai_settings_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_video_ai_settings_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_video_ai_settings_tests PRIVATE studio_base)
  target_link_options(studio_video_ai_settings_tests PRIVATE /STACK:33554432)
  add_executable(studio_effect_availability_tests tests/unit/EffectAvailabilityTests.cpp)
  target_compile_features(studio_effect_availability_tests PRIVATE cxx_std_20)
  target_compile_options(studio_effect_availability_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
  target_include_directories(studio_effect_availability_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

  # FSR SR provider version parsing/match/ranking: header-only and pure std, so it
  # needs neither FFX nor the engine.
  add_executable(studio_ffx_version_select_tests tests/unit/FfxVersionSelectTests.cpp)
  target_compile_features(studio_ffx_version_select_tests PRIVATE cxx_std_20)
  target_include_directories(studio_ffx_version_select_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_test(NAME studio_ffx_version_select_tests COMMAND studio_ffx_version_select_tests)

  add_executable(studio_effect_chain_tests tests/unit/EffectChainTests.cpp src/engine/EffectChain.cpp)
  target_compile_features(studio_effect_chain_tests PRIVATE cxx_std_20)
  target_include_directories(studio_effect_chain_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_effect_chain_tests PRIVATE studio_base)
  # Large independent settings/descriptor fixtures, like the preset contracts.
  target_link_options(studio_effect_chain_tests PRIVATE /STACK:33554432)
  add_executable(studio_nr_export_size_tests tests/integration/NrExportSizeTests.cpp)
  target_compile_features(studio_nr_export_size_tests PRIVATE cxx_std_20)
  target_compile_options(studio_nr_export_size_tests PRIVATE /utf-8)
  target_compile_definitions(studio_nr_export_size_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_options(studio_nr_export_size_tests PRIVATE /STACK:33554432)
  target_link_libraries(studio_nr_export_size_tests PRIVATE studio_engine)

  add_executable(studio_repair_preset_tests tests/unit/RepairPresetTests.cpp src/engine/PresetStore.cpp)
  # CPU bake of the colour grade: no GPU, no engine link - the tables the ingest
  # shader reads are pure maths and must be verifiable without a device.
  add_executable(studio_color_grade_tests tests/unit/ColorGradeTableTests.cpp)
  target_compile_features(studio_color_grade_tests PRIVATE cxx_std_20)
  target_compile_options(studio_color_grade_tests PRIVATE /utf-8)
  target_compile_definitions(studio_color_grade_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_color_grade_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_color_grade_tests PRIVATE studio_pipeline)
  # GPU contract for the v4 colour chain: identity when off/neutral, exposure,
  # curve, saturation and hue, all through a real graph and its ingest pass.
  add_executable(studio_color_grade_gpu_tests tests/integration/ColorGradeGpuTests.cpp src/engine/EffectChain.cpp)
  target_compile_features(studio_color_grade_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(studio_color_grade_gpu_tests PRIVATE /utf-8 /WX-)
  target_compile_definitions(studio_color_grade_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_color_grade_gpu_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(studio_color_grade_gpu_tests PRIVATE studio_pipeline studio_sinks)
  # Byte-exact regression for the effect insertion slots (colour today, more
  # effects later): one frame per configuration through the real graph, printed
  # as SHA-256 so a build from before a change can be compared with one after it.
  add_executable(studio_effect_slot_regression_tests tests/integration/EffectSlotRegressionTests.cpp)
  # GPU quality / HDR / temporal / slot / tiled / timing checks of the anti-aliasing effect (#53).
  add_executable(studio_anti_alias_gpu_tests tests/integration/AntiAliasGpuTests.cpp)
  target_compile_features(studio_anti_alias_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(studio_anti_alias_gpu_tests PRIVATE /utf-8)
  target_compile_definitions(studio_anti_alias_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_anti_alias_gpu_tests PRIVATE studio_engine)
  # Beauty node: face detector, passes and their tests.
  include(cmake/StudioBeauty.cmake)
  target_compile_features(studio_effect_slot_regression_tests PRIVATE cxx_std_20)
  target_compile_options(studio_effect_slot_regression_tests PRIVATE /utf-8)
  target_compile_definitions(studio_effect_slot_regression_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_effect_slot_regression_tests PRIVATE studio_engine)
  # Adobe .cube parsing + the runtime LUT store (CPU only).
  add_executable(studio_color_lut_tests tests/unit/ColorLutTests.cpp src/engine/ColorLut.cpp)
  target_compile_features(studio_color_lut_tests PRIVATE cxx_std_20)
  target_compile_options(studio_color_lut_tests PRIVATE /utf-8)
  target_compile_definitions(studio_color_lut_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_color_lut_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_color_lut_tests PRIVATE studio_base bcrypt)
  # Named colour looks + .vpcolor export/import (CPU only).
  add_executable(studio_color_look_tests tests/unit/ColorLookTests.cpp src/engine/ColorLookStore.cpp)
  target_compile_features(studio_color_look_tests PRIVATE cxx_std_20)
  target_compile_options(studio_color_look_tests PRIVATE /utf-8)
  target_compile_definitions(studio_color_look_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_color_look_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_color_look_tests PRIVATE studio_base)
  target_compile_features(studio_repair_preset_tests PRIVATE cxx_std_20)
  target_compile_options(studio_repair_preset_tests PRIVATE /utf-8)
  target_compile_definitions(studio_repair_preset_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_repair_preset_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_replay_buffer_tests tests/unit/ReplayBufferTests.cpp src/engine/ReplayBuffer.cpp src/sink/RecordingAudioTap.cpp)
  add_executable(studio_screen_range_tests tests/integration/ScreenRangeTests.cpp)
  target_compile_features(studio_screen_range_tests PRIVATE cxx_std_20)
  target_compile_options(studio_screen_range_tests PRIVATE /utf-8)
  target_compile_definitions(studio_screen_range_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_screen_range_tests PRIVATE studio_engine d3d11 dxgi)
  add_executable(studio_virtualcam_gpu_tests tests/integration/VirtualCameraGpuTests.cpp)
  target_compile_features(studio_virtualcam_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(studio_virtualcam_gpu_tests PRIVATE /utf-8)
  target_compile_definitions(studio_virtualcam_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_virtualcam_gpu_tests PRIVATE studio_engine)

  add_executable(studio_record_overlay_gpu_tests tests/integration/RecordOverlayGpuTests.cpp)
  target_compile_features(studio_record_overlay_gpu_tests PRIVATE cxx_std_20)
  target_compile_options(studio_record_overlay_gpu_tests PRIVATE /utf-8)
  target_compile_definitions(studio_record_overlay_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_include_directories(studio_record_overlay_gpu_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_record_overlay_gpu_tests PRIVATE studio_pipeline studio_gfx)
  add_dependencies(studio_record_overlay_gpu_tests studio_shader_record_hud)
  target_compile_features(studio_replay_buffer_tests PRIVATE cxx_std_20)
  target_compile_options(studio_replay_buffer_tests PRIVATE /utf-8)
  target_compile_definitions(studio_replay_buffer_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_replay_buffer_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  add_executable(studio_ui_contract_tests tests/unit/UiContractTests.cpp src/engine/PresetStore.cpp)
  target_compile_features(studio_ui_contract_tests PRIVATE cxx_std_20)
  target_compile_options(studio_ui_contract_tests PRIVATE /utf-8)
  target_compile_definitions(studio_ui_contract_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(studio_ui_contract_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_ui_contract_tests PRIVATE advapi32)
  add_executable(studio_popup_selector_tests tests/integration/PopupSelectorTests.cpp)
  add_executable(studio_subtitle_panel_tests tests/integration/SubtitlePanelTests.cpp)
  add_executable(studio_subtitle_overlay_tests tests/integration/SubtitleOverlayTests.cpp)
  target_compile_features(studio_subtitle_overlay_tests PRIVATE cxx_std_20)
  target_compile_options(studio_subtitle_overlay_tests PRIVATE /utf-8)
  target_compile_definitions(studio_subtitle_overlay_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_subtitle_overlay_tests PRIVATE studio_engine gdiplus comctl32)
  target_compile_features(studio_subtitle_panel_tests PRIVATE cxx_std_20)
  target_compile_options(studio_subtitle_panel_tests PRIVATE /utf-8)
  target_compile_definitions(studio_subtitle_panel_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_subtitle_panel_tests PRIVATE studio_base comctl32)
  target_compile_features(studio_popup_selector_tests PRIVATE cxx_std_20)
  target_compile_options(studio_popup_selector_tests PRIVATE /utf-8)
  target_compile_definitions(studio_popup_selector_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_link_libraries(studio_popup_selector_tests PRIVATE studio_base comctl32)
  add_dependencies(studio_engine studio_shader_adaptive_blit studio_shader_adaptive_motion
    studio_shader_hdr_video_sr studio_shader_present_motion studio_shader_present_blit studio_shader_hdr_coverage studio_shader_fullscreen_frame_stats studio_shader_overlay_composite)
  add_dependencies(studio_engine studio_shader_console_aim_luma)
  add_executable(studio_hdr_color_tests tests/integration/HdrColorTests.cpp)
  add_executable(studio_hdr_output_tuning_gpu_tests tests/integration/HdrOutputTuningGpuTests.cpp)
  target_compile_features(studio_hdr_output_tuning_gpu_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_hdr_output_tuning_gpu_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_hdr_output_tuning_gpu_tests PRIVATE studio_engine)
  add_executable(studio_cpu_yuv_upload_tests tests/integration/CpuYuvUploadTests.cpp)
  target_compile_features(studio_cpu_yuv_upload_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_cpu_yuv_upload_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_cpu_yuv_upload_tests PRIVATE studio_engine)
  add_executable(studio_multichannel_tests tests/integration/MultichannelTests.cpp)
  target_compile_features(studio_multichannel_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_multichannel_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_multichannel_tests PRIVATE studio_engine)
  add_executable(studio_hdr_enhancement_tests tests/integration/HdrEnhancementTests.cpp)
  add_executable(studio_video_hdr_tests tests/integration/VideoHdrTests.cpp)
  target_compile_features(studio_video_hdr_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_video_hdr_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_video_hdr_tests PRIVATE studio_engine)
  target_compile_features(studio_hdr_enhancement_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_hdr_enhancement_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_hdr_enhancement_tests PRIVATE studio_engine)
  add_executable(studio_source_fidelity_tests tests/integration/SourceFidelityTests.cpp)
  add_executable(studio_file_safety_tests tests/integration/FileSafetyTests.cpp)
  target_compile_features(studio_file_safety_tests PRIVATE cxx_std_20)
  target_compile_options(studio_file_safety_tests PRIVATE /utf-8)
  target_compile_definitions(studio_file_safety_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_file_safety_tests PRIVATE studio_engine)
  target_compile_features(studio_source_fidelity_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_source_fidelity_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_source_fidelity_tests PRIVATE studio_engine)
  add_executable(studio_hw_import_image_tests tests/integration/HardwareImportImageTests.cpp)
  target_compile_features(studio_hw_import_image_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_hw_import_image_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_hw_import_image_tests PRIVATE studio_engine)
  # Headless export harness: verifies the frame-timestamp policy (tail snap,
  # dropped-sample gap fill, hard refusal) without the GUI.
  add_executable(studio_export_probe tools/export_probe/main.cpp)
  target_compile_features(studio_export_probe PRIVATE cxx_std_20)
  target_compile_definitions(studio_export_probe PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_export_probe PRIVATE studio_engine)
  target_compile_features(studio_hdr_color_tests PRIVATE cxx_std_20)
  target_compile_definitions(studio_hdr_color_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(studio_hdr_color_tests PRIVATE studio_engine)
  if(STUDIO_ENABLE_REMOTEPLAY)
    add_executable(studio_ps5_hw_image_tests tests/integration/Ps5HardwareImageTests.cpp)
    add_executable(studio_ps5_quality_tests tests/integration/Ps5SourceQualityTests.cpp)
    target_compile_features(studio_ps5_quality_tests PRIVATE cxx_std_20)
    target_compile_definitions(studio_ps5_quality_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(studio_ps5_quality_tests PRIVATE studio_engine)
    target_compile_features(studio_ps5_hw_image_tests PRIVATE cxx_std_20)
    target_compile_definitions(studio_ps5_hw_image_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(studio_ps5_hw_image_tests PRIVATE studio_engine)
    find_package(SDL3 3.4.14 EXACT CONFIG REQUIRED)
    add_executable(studio_remoteplay_source_tests tests/remoteplay/SourceTests.cpp)
    target_compile_features(studio_remoteplay_source_tests PRIVATE cxx_std_20)
    target_compile_options(studio_remoteplay_source_tests PRIVATE /utf-8)
    target_compile_definitions(studio_remoteplay_source_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_include_directories(studio_remoteplay_source_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(studio_remoteplay_source_tests PRIVATE studio_sources studio_gfx ${FFMPEG_LIBRARIES})
    add_executable(studio_remoteplay_boundary_tests tests/remoteplay/ProductBoundaryTests.cpp src/remoteplay/ControllerInput.cpp)
    target_compile_features(studio_remoteplay_boundary_tests PRIVATE cxx_std_20)
    target_link_libraries(studio_remoteplay_boundary_tests PRIVATE studio_sources SDL3::SDL3)
    add_executable(studio_remoteplay_trigger_filter_tests tests/remoteplay/TriggerFilterTests.cpp)
    target_compile_features(studio_remoteplay_trigger_filter_tests PRIVATE cxx_std_20)
    target_include_directories(studio_remoteplay_trigger_filter_tests PRIVATE include)
    add_executable(studio_gamepad_button_map_tests tests/remoteplay/GamepadButtonMapTests.cpp)
    target_compile_features(studio_gamepad_button_map_tests PRIVATE cxx_std_20)
    target_include_directories(studio_gamepad_button_map_tests PRIVATE include)
    add_test(NAME studio_gamepad_button_map_tests COMMAND studio_gamepad_button_map_tests)
    add_executable(studio_gyro_to_stick_tests tests/remoteplay/GyroToStickTests.cpp)
    target_compile_features(studio_gyro_to_stick_tests PRIVATE cxx_std_20)
    target_include_directories(studio_gyro_to_stick_tests PRIVATE include)
    add_test(NAME studio_gyro_to_stick_tests COMMAND studio_gyro_to_stick_tests)
    add_executable(studio_remoteplay_profile_tests tests/remoteplay/ProfileStoreTests.cpp)
    target_compile_features(studio_remoteplay_profile_tests PRIVATE cxx_std_20)
    target_compile_definitions(studio_remoteplay_profile_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(studio_remoteplay_profile_tests PRIVATE studio_remoteplay_chiaki studio_base)
  endif()
  if(TARGET studio_qml_bridge AND (STUDIO_ENABLE_REMOTEPLAY OR STUDIO_ENABLE_XBOX))
    if(NOT TARGET SDL3::SDL3-static)
      find_package(SDL3 3.4.14 EXACT CONFIG REQUIRED)
    endif()
    # Keep the system library pragmas in QmlPlayerBridge_p.h so MSVC does
    # not put Unicode Qt paths in a response file.
    target_sources(studio_qml_bridge PRIVATE src/remoteplay/ControllerInput.cpp)
    target_link_libraries(studio_qml_bridge PUBLIC $<TARGET_LINKER_FILE:SDL3::SDL3-static>)
    target_link_libraries(studio_qml_bridge PRIVATE SDL3::Headers)
    if(STUDIO_ENABLE_REMOTEPLAY)
      target_link_libraries(studio_qml_bridge PUBLIC studio_psn_service)
    endif()
  endif()

  # matrix executes through the shared product libraries only.
  add_executable(studio_quality_probe
    tools/quality_probe/main.cpp
    tools/nr_harness/harness_util.cpp
  )
  studio_apply_warnings(studio_quality_probe)
  target_compile_options(studio_quality_probe PRIVATE /WX-)
  target_compile_features(studio_quality_probe PRIVATE cxx_std_20)
  target_compile_definitions(studio_quality_probe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
  target_include_directories(studio_quality_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_quality_probe PRIVATE
    studio_pipeline studio_sources studio_media studio_ngx studio_nvof studio_sinks
    ${FFMPEG_LIBRARIES} psapi dxgi shell32)
  add_dependencies(studio_quality_probe
    studio_shader_yuv_to_rgb studio_shader_parity_encode
    studio_shader_parity_decode studio_shader_scale_blit studio_shader_smart_sr_reduce studio_shader_smart_sr_probe_reduce studio_shader_smart_sr_probe_residual
    studio_shader_nv12_upload studio_shader_nvof_densify)

  # UI migration guard: per-frame output hashes for fixed stage configurations.
  add_executable(studio_chain_hash_probe tools/chain_hash_probe/main.cpp)
  target_compile_features(studio_chain_hash_probe PRIVATE cxx_std_20)
  target_compile_options(studio_chain_hash_probe PRIVATE /WX-)
  target_compile_definitions(studio_chain_hash_probe PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(studio_chain_hash_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_link_libraries(studio_chain_hash_probe PRIVATE
    studio_pipeline studio_sources studio_media studio_ngx studio_nvof studio_sinks
    ${FFMPEG_LIBRARIES} dxgi shell32)
  add_dependencies(studio_chain_hash_probe studio_quality_probe)

  # Headless Remote Play probe: drives the product session stack with a saved
  # profile so codec/bitrate variants can be compared without the GUI.
  if(STUDIO_ENABLE_REMOTEPLAY)
    add_executable(studio_remoteplay_probe tools/remoteplay_probe/main.cpp)
    target_compile_features(studio_remoteplay_probe PRIVATE cxx_std_20)
    target_compile_options(studio_remoteplay_probe PRIVATE /WX-)
    target_compile_definitions(studio_remoteplay_probe PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_include_directories(studio_remoteplay_probe PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(studio_remoteplay_probe PRIVATE studio_sources studio_gfx ${FFMPEG_LIBRARIES})
  endif()

  # Phase 6 realtime engine probe: decode -> SR -> NR -> NVOF -> DLSSG -> present.
  if(STUDIO_ENABLE_EXPERIMENTAL_DLSSNR AND EXISTS "${STUDIO_NVOF_SDK_ROOT}/NvOFInterface/nvOpticalFlowCommon.h")
    add_executable(studio_player_probe
      tools/player_probe/main.cpp
      tools/nr_harness/harness_util.cpp
    )
    studio_apply_warnings(studio_player_probe)
    target_compile_options(studio_player_probe PRIVATE /WX-)
    target_compile_features(studio_player_probe PRIVATE cxx_std_20)
    target_compile_definitions(studio_player_probe PRIVATE
      UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
      STUDIO_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders")
    target_link_libraries(studio_player_probe PRIVATE
      studio_media studio_gfx studio_ngx studio_nvof studio_parity studio_sinks studio_pipeline
      ${FFMPEG_LIBRARIES} psapi ole32 mmdevapi avrt)
    add_dependencies(studio_player_probe
      studio_shader_yuv_to_rgb studio_shader_parity_encode
      studio_shader_parity_decode studio_shader_scale_blit studio_shader_smart_sr_reduce studio_shader_smart_sr_probe_reduce studio_shader_smart_sr_probe_residual studio_shader_nv12_upload
      studio_shader_present_blit studio_shader_nvof_densify)
  endif()
endif()

# Clip generator: links the openh264-enabled toolchain FFmpeg ONLY.
if(STUDIO_CLIP_TOOLS_ROOT AND EXISTS "${STUDIO_CLIP_TOOLS_ROOT}/include/libavcodec/avcodec.h")
  add_executable(studio_clip_gen tools/clip_generator/main.cpp)
  studio_apply_warnings(studio_clip_gen)
  target_compile_options(studio_clip_gen PRIVATE /WX-)
  target_compile_features(studio_clip_gen PRIVATE cxx_std_20)
  target_compile_definitions(studio_clip_gen PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_include_directories(studio_clip_gen PRIVATE "${STUDIO_CLIP_TOOLS_ROOT}/include")
  target_link_directories(studio_clip_gen PRIVATE "${STUDIO_CLIP_TOOLS_ROOT}/lib")
  target_link_libraries(studio_clip_gen PRIVATE
    studio_base
    "${STUDIO_CLIP_TOOLS_ROOT}/lib/avcodec.lib"
    "${STUDIO_CLIP_TOOLS_ROOT}/lib/avformat.lib"
    "${STUDIO_CLIP_TOOLS_ROOT}/lib/avutil.lib")
endif()

# Layered child subtitle windows require a modern-Windows compatibility manifest.
if(TARGET studio_qml_ui)
  set(STUDIO_RESOURCE_DESCRIPTION "DLSS 5 Studio")
  set(STUDIO_RESOURCE_INTERNAL_NAME "DLSS 5 Studio")
  set(STUDIO_RESOURCE_FILENAME "DLSS 5 Studio.exe")
  configure_file(apps/studio/version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/studio-qml-version.rc @ONLY)
  target_sources(studio_qml_ui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/studio-qml-version.rc)
  set(STUDIO_RESOURCE_DESCRIPTION "DLSS 5 Studio Launcher")
  set(STUDIO_RESOURCE_INTERNAL_NAME "DLSS 5 Studio")
  set(STUDIO_RESOURCE_FILENAME "DLSS 5 Studio.exe")
  configure_file(apps/studio/version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/studio-portable-version.rc @ONLY)
  target_sources(studio_portable_launcher PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/studio-portable-version.rc)
  set(STUDIO_RESOURCE_DESCRIPTION "DLSS 5 Studio Update Worker")
  set(STUDIO_RESOURCE_INTERNAL_NAME "studio_update_worker")
  set(STUDIO_RESOURCE_FILENAME "studio_update_worker.exe")
  configure_file(apps/studio/version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/studio-updater-version.rc @ONLY)
  target_sources(studio_update_worker PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/studio-updater-version.rc)
endif()
configure_file(apps/studio/resource.h ${CMAKE_CURRENT_BINARY_DIR}/studio-resource.h COPYONLY)
configure_file(assets/studio.ico ${CMAKE_CURRENT_BINARY_DIR}/studio.ico COPYONLY)
if(TARGET studio_qml_ui)
  set_source_files_properties(
    ${CMAKE_CURRENT_BINARY_DIR}/studio-qml-version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/studio-portable-version.rc
    ${CMAKE_CURRENT_BINARY_DIR}/studio-updater-version.rc
    PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/studio.ico;${CMAKE_CURRENT_SOURCE_DIR}/apps/studio/resource.h")
endif()
# P4-c: the QML front end hosts the same layered child subtitle window.
if(TARGET studio_qml_ui)
  # Copied next to the link step and named relatively: a short link line keeps
  # link.exe off the (ANSI-decoded) response file.
  configure_file(apps/studio/studio.manifest ${CMAKE_CURRENT_BINARY_DIR}/studio-qml.manifest COPYONLY)
  target_link_options(studio_qml_ui PRIVATE "/MANIFESTUAC:NO" "/MANIFESTINPUT:studio-qml.manifest")
  target_link_options(studio_portable_launcher PRIVATE "/MANIFESTUAC:NO" "/MANIFESTINPUT:studio-qml.manifest")
  target_link_options(studio_update_worker PRIVATE "/MANIFESTUAC:NO" "/MANIFESTINPUT:studio-qml.manifest")
endif()
# Integration tests that run EngineController need the product's 8 MiB stack:
# its run() frame alone is ~850 KiB (2.2.3), so with the 1 MiB default these
# processes overflow the stack at start-up (0xC00000FD) before testing anything.
foreach(engine_test studio_audio_track_output_tests studio_capture_latency_tests studio_fg_admission_tests
        studio_fg_settings_tests studio_fg_sustained_tests studio_file_safety_tests studio_network_buffer_tests
        studio_network_interlace_tests studio_nr_runtime_switch_tests studio_player_tracks_tests
        studio_playlist_window_tests studio_presentation_pacing_tests studio_scheduling_chain_tests
        studio_screen_capture_tests studio_screenshot_combination_tests)
  if(TARGET ${engine_test})
    target_link_options(${engine_test} PRIVATE /STACK:8388608)
  endif()
endforeach()

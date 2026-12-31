@echo off
rem Target-explicit build wrapper. Use scripts/build-ui-migration.ps1.
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 exit /b 4
set "ROOT=%~dp0.."
if "%STUDIO_OUT%"=="" exit /b 3
if /I "%STUDIO_UI_TARGET%"=="qml" (
  set "QML_SWITCH=ON"
) else (
  echo STUDIO_UI_TARGET must be qml for the active UI migration 1>&2
  exit /b 7
)
set "OUT=%STUDIO_OUT%"
if not "%STUDIO_TMP%"=="" set "TEMP=%STUDIO_TMP%"
if not "%STUDIO_TMP%"=="" set "TMP=%STUDIO_TMP%"
set "CMAKE=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%OUT%\CMakeCache.txt" (
  "%CMAKE%" --preset x64-release -S "%ROOT%" -B "%OUT%" -DSTUDIO_BUILD_QML_UI=ON -DCMAKE_PREFIX_PATH="%STUDIO_QT_DIR%;C:/studio-deps/remoteplay-installed/x64-windows-static" -DSTUDIO_ENABLE_EXPERIMENTAL_DLSSNR=ON -DSTUDIO_DLSS_SDK_ROOT="%ROOT%\third_party_local\nvidia\DLSS_SDK_310.7.0" -DSTUDIO_NVOF_SDK_ROOT="%ROOT%\third_party_local\nvidia\Optical_Flow_SDK_5.0.7" -DSTUDIO_NVENC_HEADERS_ROOT="%ROOT%\third_party_local\nvidia\nv-codec-headers-13.0" -DSTUDIO_XESS_ROOT="%ROOT%\third_party_local\intel\xess-3.0.2" -DSTUDIO_FIDELITYFX_ROOT="%ROOT%\third_party_local\amd\FidelityFX-SDK\sdk" -DSTUDIO_FIDELITYFX2_ROOT="%ROOT%\third_party_local\amd\FidelityFX-SDK-2.3.0\Kits\FidelityFX" -DSTUDIO_FFMPEG_ROOT="C:\studio-deps\ffmpeg-ps5-dav1d-installed" -DSTUDIO_CLIP_TOOLS_ROOT="C:\studio-deps\tools-installed\x64-windows" -DSTUDIO_ENABLE_REMOTEPLAY=ON -DSTUDIO_RP_CHIAKI_VERIFY_DIR="C:/studio-deps/chiaki-source" -DSTUDIO_RP_CHIAKI_SOURCE_DIR="%ROOT%\out\remoteplay\chiaki-msvc-stage" -DPROTOC="C:/studio-deps/remoteplay-installed/x64-windows/tools/protobuf/protoc.exe" -DPKG_CONFIG_EXECUTABLE="C:/studio-deps/vcpkg/downloads/tools/msys2/3e71d1f8e22ab23f/mingw64/bin/pkg-config.exe"
  if errorlevel 1 exit /b 5
) else (
  findstr /R /C:"^STUDIO_BUILD_QML_UI:BOOL=%QML_SWITCH%$" "%OUT%\CMakeCache.txt" >nul
  if errorlevel 1 (
    echo Existing CMakeCache.txt does not match target %STUDIO_UI_TARGET% 1>&2
    exit /b 8
  )
)
set "PRIMARY_TARGETS=studio_qml_ui studio_qml_data_tests studio_qml_easing_tests studio_qml_quick_tests"
rem The UI contract always builds all four targets. Do not forward arbitrary
rem command-line targets/options into a backend build from this UI wrapper.
"%CMAKE%" --build "%OUT%" --target %PRIMARY_TARGETS%
if errorlevel 1 exit /b 6
for %%T in (studio_qml_ui studio_qml_data_tests studio_qml_easing_tests studio_qml_quick_tests) do (
  if not exist "%OUT%\%%T.exe" exit /b 9
)
exit /b 0

@echo off
rem Builds the limiter for 32- and 64-bit games. %1 = output directory. Needs the MSVC x86 and x64 tools.
setlocal
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
set "src=%~dp0..\tools\game_limiter"
set "out=%~f1"
if not exist "%out%" mkdir "%out%"
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -products * -property installationPath`) do set "vs=%%i"
if not defined vs exit /b 1
for %%a in (32 64) do call :one %%a || exit /b 1
exit /b 0
:one
setlocal
if %1==32 (call "%vs%\VC\Auxiliary\Build\vcvarsamd64_x86.bat" >nul) else (call "%vs%\VC\Auxiliary\Build\vcvars64.bat" >nul)
if errorlevel 1 exit /b 1
if not exist "%out%\obj%1" mkdir "%out%\obj%1"
set flags=/nologo /std:c++20 /utf-8 /O2 /MT /W4 /EHsc /GS /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fo"%out%\obj%1\\"
cl %flags% /LD "%src%\LimiterDll.cpp" /Fe"%out%\game-limiter%1.dll" /link /NOLOGO /INCREMENTAL:NO /IMPLIB:"%out%\obj%1\l.lib" user32.lib || exit /b 1
cl %flags% "%src%\LimiterInject.cpp" /Fe"%out%\game-limiter%1.exe" /link /NOLOGO /INCREMENTAL:NO /SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup || exit /b 1
exit /b 0

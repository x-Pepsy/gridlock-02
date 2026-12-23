@echo off
rem Builds gridlock.exe, one file that runs on any Windows 10 or 11 PC with OpenGL 4.1.
rem
rem Needs MinGW-w64 (g++ and windres) in PATH:  winget install BrechtSanders.WinLibs.POSIX.UCRT
rem When there is a clang++ as well - in PATH, or in an Android NDK - it is used for compiling: it works out the arguments of a call from
rem left to right as Apple's does, and the city, which is drawn by dice, comes out the same as on a Mac. With g++ details differ.
rem To choose another compiler:  set CXX=g++  before the start.
setlocal enabledelayedexpansion
cd /d "%~dp0"

where g++ >nul 2>nul || goto :nogcc
where windres >nul 2>nul || goto :nogcc
rem Other programs in PATH bring their own libwinpthread-1.dll, with which gcc ends without a word. Its own folder goes first, for this script only.
set "GXX="
for /f "delims=" %%g in ('where g++') do if not defined GXX set "GXX=%%~dpg"
set "PATH=%GXX%;%PATH%"

if not defined CXX (
  where clang++ >nul 2>nul && set "CXX=clang++"
)
if not defined CXX if exist "%LOCALAPPDATA%\Android\Sdk\ndk" (
  for /d %%d in ("%LOCALAPPDATA%\Android\Sdk\ndk\*") do (
    if exist "%%d\toolchains\llvm\prebuilt\windows-x86_64\bin\clang++.exe" set "CXX=%%d\toolchains\llvm\prebuilt\windows-x86_64\bin\clang++.exe"
  )
)
if not defined CXX set "CXX=g++"

set "FLAGS=-std=c++17 -O2"
set "LDFLAGS=-static -mwindows -Wl,--stack,16777216"
echo "%CXX%" | "%SystemRoot%\System32\find.exe" /i "clang" >nul && (
  set "FLAGS=!FLAGS! --target=x86_64-w64-windows-gnu -femulated-tls"
  set "LDFLAGS=!LDFLAGS! --target=x86_64-w64-windows-gnu -fuse-ld=lld"
)

set "OUT=%TEMP%\gridlock-build-%RANDOM%%RANDOM%"
mkdir "%OUT%" || exit /b 1
echo Compiling with "%CXX%" ... this takes a minute or two.
windres -I port port\gridlock.rc -o "%OUT%\res.o" || goto :failed
for %%f in (paint windows windows_fonts) do (
  "%CXX%" %FLAGS% -c port\%%f.cpp -o "%OUT%\%%f.o" || goto :failed
)
"%CXX%" %FLAGS% -c gridlock.cpp -o "%OUT%\gridlock.o" || goto :failed
"%CXX%" %LDFLAGS% "%OUT%\gridlock.o" "%OUT%\paint.o" "%OUT%\windows.o" "%OUT%\windows_fonts.o" "%OUT%\res.o" -o gridlock.exe -lopengl32 -lgdi32 -luser32 -lole32 -lavrt -luuid -lwinpthread || goto :failed
rmdir /s /q "%OUT%"
echo Done: gridlock.exe
exit /b 0

:nogcc
echo MinGW-w64 is missing: g++ and windres have to be in PATH. To install it:
echo   winget install BrechtSanders.WinLibs.POSIX.UCRT
exit /b 1

:failed
rmdir /s /q "%OUT%"
echo The build has failed.
exit /b 1

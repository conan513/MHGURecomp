@echo off
setlocal

set "MSYS2_ROOT=C:\msys64"
set "BASH=%MSYS2_ROOT%\usr\bin\bash.exe"

if not exist "%BASH%" (
    echo [ERROR] MSYS2 is not installed at C:\msys64.
    echo Install MSYS2, then open an MSYS2 UCRT64 terminal and run:
    echo pacman -S --needed make git python python-pip mingw-w64-ucrt-x86_64-clang mingw-w64-ucrt-x86_64-lld mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-hidapi mingw-w64-ucrt-x86_64-libusb mingw-w64-ucrt-x86_64-sdl3 mingw-w64-ucrt-x86_64-ffmpeg mingw-w64-ucrt-x86_64-shaderc mingw-w64-ucrt-x86_64-vulkan-headers mingw-w64-ucrt-x86_64-vulkan-loader mingw-w64-ucrt-x86_64-vulkan-memory-allocator mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-nodejs mingw-w64-ucrt-x86_64-rust
    pause
    exit /b 1
)

"%BASH%" --login "%~dp0build-windows.sh" %*
set "BUILD_STATUS=%ERRORLEVEL%"

echo.
if not "%BUILD_STATUS%"=="0" (
    echo [ERROR] Windows build failed.
) else (
    echo [OK] Windows build completed.
)
pause
exit /b %BUILD_STATUS%

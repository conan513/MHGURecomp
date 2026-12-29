@echo off
setlocal

python "%~dp0wasm\build-wasm.py" %*
set "BUILD_STATUS=%ERRORLEVEL%"

echo.
if not "%BUILD_STATUS%"=="0" (
    echo [ERROR] Wasm/WebGPU build failed.
) else (
    echo [OK] Wasm/WebGPU build completed.
)
exit /b %BUILD_STATUS%

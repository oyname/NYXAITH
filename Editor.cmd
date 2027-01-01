@echo off
setlocal
cd /d "%~dp0" || exit /b 1
set "backend=vulkan"
if /i "%~1"=="dx11" set "backend=dx11"
if /i "%~1"=="dx12" set "backend=dx12"
set "EDITOR="
if exist "build\editor\krom_editor_%backend%.path" set /p EDITOR=<"build\editor\krom_editor_%backend%.path"
if not exist "%EDITOR%" set "EDITOR=%CD%\build\editor\bin\nyxaith_editor_%backend%.exe"
if not exist "%EDITOR%" (
    echo Run Build-Windows.cmd %backend% first.
    pause
    exit /b 1
)
cd /d "build\editor\bin"
for %%B in (vulkan dx11 dx12) do if /i "%~1"=="%%B" (
    "%EDITOR%" %2 %3 %4 %5 %6 %7 %8 %9
    exit /b
)
"%EDITOR%" %*
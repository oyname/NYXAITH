@echo off
setlocal
cd /d "%~dp0" || exit /b 1
set "backend=vulkan"
if /i "%~1"=="dx11" set "backend=dx11"
if /i "%~1"=="dx12" set "backend=dx12"
if /i "%~2"=="limited" goto build
set "check="
if /i "%~2"=="test" set "check=test"
start "" /b /wait /affinity F /belownormal "%ComSpec%" /d /c call Build-Windows.cmd %backend% limited %check%
exit /b %errorlevel%
:build
set "CMAKE_BUILD_PARALLEL_LEVEL=4"
set "CTEST_PARALLEL_LEVEL=1"
set "LINK=/CGTHREADS:1"
set "finder=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "vs="
for /f "usebackq tokens=*" %%I in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath`) do set "vs=%%I"
if not defined vs (
  echo Visual Studio with C++ and CMake tools is required.
  exit /b 1
)
call "%vs%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "cm=%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%cm%\CMake\bin;%cm%\Ninja;%PATH%"
set "vk=OFF"
if defined VULKAN_SDK set "vk=ON"
if "%backend%"=="vulkan" set "vk=ON"
cmake -S . -B build/win -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build build/win --parallel 4 || exit /b 1
ctest --test-dir build/win -j1 --output-on-failure || exit /b 1
cmake --install build/win --prefix Engine/Core/Windows || exit /b 1
cmake -S Engine -B build/editor -DKROM_PROJECT_ROOT= -G Ninja -DCMAKE_BUILD_TYPE=Release -DKROM_BUILD_VULKAN=%vk% -DKROM_BUILD_DX12=ON -DKROM_BUILD_DX11=ON || exit /b 1
cmake --build build/editor --parallel 4 --target krom_editor_%backend% krom_addon_tests krom_addon_selection_tests krom_example_tests krom_examples_%backend% || exit /b 1
ctest --test-dir build/editor -R "^addon_" -j1 --output-on-failure || exit /b 1
set /p editor=<"build\editor\krom_editor_%backend%.path"
"%editor%" --check-addons krom.addons || exit /b 1
"%editor%" --check-script-libraries || exit /b 1
if /i "%~3"=="test" if "%backend%"=="dx12" (
  cmake --build build/editor --parallel 4 --target krom_dx12_swapchain_tests || exit /b 1
  "build\editor\bin\krom_dx12_swapchain_tests.exe" || exit /b 1
)
if /i "%~3"=="test" cmake --build build/editor --parallel 4 --target check_scenes_%backend% || exit /b 1
echo NYXAITH-Editor %backend% is ready.
@echo off
setlocal EnableExtensions

title Remy3DGame - Build and Run
cd /d "%~dp0"

echo ============================================
echo   Remy3DGame - 1-Click Setup, Build and Run
echo ============================================

set "MSYS2_ROOT=C:\msys64"
set "MSYS2_BIN=%MSYS2_ROOT%\ucrt64\bin"
set "MSYS2_BASH=%MSYS2_ROOT%\usr\bin\bash.exe"

:: Build output directory OUTSIDE the game folder (../build)
set "BUILD_DIR=..\build"

if exist "%MSYS2_BIN%" (
    set "PATH=%MSYS2_BIN%;%PATH%"
) else (
    echo [ERROR] MSYS2 UCRT64 not found at %MSYS2_BIN%.
    echo Install MSYS2 from https://www.msys2.org/ and rerun Build.bat.
    pause
    exit /b 1
)

:: Close any running instance so ..\build\Remy3DGame.exe is not locked
taskkill /IM Remy3DGame.exe /F >nul 2>nul

:: 1. Verify required model paths
if not exist "model\Remy.fbx" (
    echo [ERROR] Missing model\Remy.fbx
    pause
    exit /b 1
)
if not exist "model\animation" (
    echo [ERROR] Missing model\animation directory
    pause
    exit /b 1
)

:: 2. Install MSYS2 UCRT64 dependencies only if any are missing
echo [1/6] Checking MSYS2 UCRT64 dependencies...
set "NEED_PACMAN=0"
if not exist "%MSYS2_BIN%\cmake.exe" set "NEED_PACMAN=1"
if not exist "%MSYS2_BIN%\ninja.exe" set "NEED_PACMAN=1"
if not exist "%MSYS2_ROOT%\ucrt64\include\glm\glm.hpp" set "NEED_PACMAN=1"
if not exist "%MSYS2_ROOT%\ucrt64\include\GLFW\glfw3.h" set "NEED_PACMAN=1"
if not exist "%MSYS2_ROOT%\ucrt64\include\assimp\scene.h" set "NEED_PACMAN=1"
if not exist "%MSYS2_ROOT%\ucrt64\include\freetype2\ft2build.h" set "NEED_PACMAN=1"

if "%NEED_PACMAN%"=="0" goto :SKIP_PACMAN
if exist "%MSYS2_BASH%" (
    echo [INFO] Installing missing packages via pacman...
    "%MSYS2_BASH%" -lc "pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-glm mingw-w64-ucrt-x86_64-glfw mingw-w64-ucrt-x86_64-assimp mingw-w64-ucrt-x86_64-freetype"
    if errorlevel 1 (
        echo [WARN] pacman returned an error. Continuing to check installed tools...
    )
) else (
    echo [WARN] MSYS2 bash.exe not found at %MSYS2_BASH%. Skipping pacman.
)
:SKIP_PACMAN

where cmake >nul 2>nul
if errorlevel 1 (
    echo [ERROR] cmake not found.
    pause
    exit /b 1
)
where ninja >nul 2>nul
if errorlevel 1 (
    echo [ERROR] ninja not found.
    pause
    exit /b 1
)

:: 3. Auto-download Dear ImGui into third_party\imgui if missing
echo [2/6] Checking Dear ImGui...
set "NEED_IMGUI=0"
if not exist "third_party\imgui\imgui.h" set "NEED_IMGUI=1"
if not exist "third_party\imgui\backends\imgui_impl_glfw.cpp" set "NEED_IMGUI=1"
if not exist "third_party\imgui\backends\imgui_impl_opengl3.cpp" set "NEED_IMGUI=1"

if "%NEED_IMGUI%"=="0" goto :SKIP_IMGUI
echo [INFO] Downloading Dear ImGui into third_party\imgui...
if exist "third_party\imgui" rmdir /s /q "third_party\imgui"
if not exist "third_party" mkdir "third_party"

where git >nul 2>nul
if not errorlevel 1 (
    git clone --depth 1 https://github.com/ocornut/imgui.git "third_party\imgui"
) else (
    echo [INFO] git not found. Downloading zip via PowerShell...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -Uri 'https://github.com/ocornut/imgui/archive/refs/heads/master.zip' -OutFile 'third_party\imgui.zip'; Expand-Archive -Path 'third_party\imgui.zip' -DestinationPath 'third_party' -Force; Rename-Item -Path 'third_party\imgui-master' -NewName 'imgui'; Remove-Item 'third_party\imgui.zip' -Force"
)

if not exist "third_party\imgui\imgui.h" (
    echo [ERROR] Failed to download Dear ImGui.
    pause
    exit /b 1
)
:SKIP_IMGUI

:: 4. Auto-download stb_image.h into third_party\stb if missing
echo [3/6] Checking stb_image.h...
if not exist "third_party\stb\stb_image.h" (
    if not exist "third_party\stb" mkdir "third_party\stb"
    echo [INFO] Downloading stb_image.h into third_party\stb...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -Uri 'https://raw.githubusercontent.com/nothings/stb/master/stb_image.h' -OutFile 'third_party\stb\stb_image.h'"
)
if not exist "third_party\stb\stb_image.h" (
    echo [ERROR] Failed to download stb_image.h. Check your internet connection.
    pause
    exit /b 1
)

:: 5. Clean stale cache if a different generator was used before
if exist "%BUILD_DIR%\CMakeCache.txt" (
    findstr /C:"CMAKE_GENERATOR:INTERNAL=Ninja" "%BUILD_DIR%\CMakeCache.txt" >nul 2>nul
    if errorlevel 1 (
        echo [INFO] Detected generator mismatch. Clearing build cache...
        rmdir /s /q "%BUILD_DIR%"
    )
)

echo [4/6] Configuring with CMake (Ninja) into %BUILD_DIR%...
cmake -S . -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
if errorlevel 1 (
    echo [ERROR] CMake configure failed.
    pause
    exit /b 1
)

echo [5/6] Building Remy3DGame.exe...
cmake --build "%BUILD_DIR%" --config Release
if errorlevel 1 (
    echo [ERROR] Build failed. Check compiler errors above.
    pause
    exit /b 1
)

echo [6/6] Syncing assets and runtime DLLs...
if not exist "%BUILD_DIR%\model" mkdir "%BUILD_DIR%\model"
xcopy /E /I /Y /Q "model" "%BUILD_DIR%\model" >nul

if exist "shaders" (
    if not exist "%BUILD_DIR%\shaders" mkdir "%BUILD_DIR%\shaders"
    xcopy /E /I /Y /Q "shaders" "%BUILD_DIR%\shaders" >nul
)

if exist "%MSYS2_BASH%" (
    set "CHERE_INVOKING=1"
    "%MSYS2_BASH%" -lc "ldd '../build/Remy3DGame.exe' | awk '/\/ucrt64\/bin\// {print \$3}' | xargs -r -I{} cp -u '{}' '../build/'" >nul 2>nul
)

echo.
echo [SUCCESS] Build complete: %BUILD_DIR%\Remy3DGame.exe
echo Starting Remy3DGame...
echo.
pushd "%BUILD_DIR%"
if exist "Remy3DGame.exe" (
    .\Remy3DGame.exe
) else (
    echo [ERROR] %BUILD_DIR%\Remy3DGame.exe not found!
)
popd

endlocal
pause
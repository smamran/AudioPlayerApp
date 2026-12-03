@echo off
setlocal EnableExtensions

pushd "%~dp0" >nul
if errorlevel 1 (
    echo Error: Failed to change to project directory.
    exit /b 1
)

if not exist "build\build.ninja" (
    echo Configuring CMake ^(Release, Ninja^)...
    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    if errorlevel 1 goto :fail
)

echo Building Audio Player ^(Release^)...
cmake --build build --config Release
if errorlevel 1 goto :fail

set "ROOT_DIR=%CD%"
set "EXE_PATH=%ROOT_DIR%\build\Release\Audio Player.exe"
set "WORK_DIR=%ROOT_DIR%\build\Release"
set "LNK_PATH=%ROOT_DIR%\Audio Player.lnk"

if not exist "%EXE_PATH%" (
    echo Error: Built executable not found at "%EXE_PATH%".
    goto :fail
)

echo Creating shortcut at "%LNK_PATH%"...
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ws = New-Object -ComObject WScript.Shell; $sc = $ws.CreateShortcut($env:LNK_PATH); $sc.TargetPath = $env:EXE_PATH; $sc.WorkingDirectory = $env:WORK_DIR; $sc.IconLocation = ($env:EXE_PATH + ',0'); $sc.Description = 'Audio Player'; $sc.Save()"
if errorlevel 1 goto :fail

echo.
echo Build succeeded.
echo Executable: "%EXE_PATH%"
echo Shortcut:   "%LNK_PATH%"

popd >nul
exit /b 0

:fail
echo.
echo Build failed.
popd >nul
exit /b 1

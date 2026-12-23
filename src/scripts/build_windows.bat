@echo off
setlocal EnableExtensions EnableDelayedExpansion

set "SCRIPT_DIR=%~dp0"
for %%I in ("%SCRIPT_DIR%..") do set "PROJECT_ROOT=%%~fI"
set "BUILD_DIR=%PROJECT_ROOT%\build-windows"
if not defined PRO_FILE set "PRO_FILE=basekomp2.pro"
set "QT_ARG="

:parse_args
if "%~1"=="" goto args_done
set "ARG=%~1"
if /i "!ARG:~-4!"==".pro" (
    if exist "%~f1" set "PRO_FILE=%~f1"
) else (
    if not defined QT_ARG set "QT_ARG=%~1"
)
shift
goto parse_args
:args_done

if exist "%PROJECT_ROOT%\%PRO_FILE%" set "PRO_FILE=%PROJECT_ROOT%\%PRO_FILE%"
if not exist "%PRO_FILE%" (
    echo [ERROR] Project file not found: %PRO_FILE%
    exit /b 1
)

rem --- find qmake ---
set "QMAKE="
if defined QT_ARG (
    if exist "%QT_ARG%\bin\qmake.exe" set "QMAKE=%QT_ARG%\bin\qmake.exe"
    if exist "%QT_ARG%\qmake.exe" set "QMAKE=%QT_ARG%\qmake.exe"
)
if not defined QMAKE if defined QTDIR if exist "%QTDIR%\bin\qmake.exe" set "QMAKE=%QTDIR%\bin\qmake.exe"
if not defined QMAKE if defined QT_DIR if exist "%QT_DIR%\bin\qmake.exe" set "QMAKE=%QT_DIR%\bin\qmake.exe"
if not defined QMAKE (
    for /f "delims=" %%I in ('where qmake.exe 2^>nul') do if not defined QMAKE set "QMAKE=%%I"
)
if not defined QMAKE (
    for /d %%V in ("C:\Qt\6.*") do (
        for /d %%K in ("%%~fV\msvc*_64" "%%~fV\mingw*_64") do (
            if not defined QMAKE if exist "%%~fK\bin\qmake.exe" set "QMAKE=%%~fK\bin\qmake.exe"
        )
    )
)
if not defined QMAKE (
    echo [ERROR] qmake.exe not found. Pass Qt kit path as first argument.
    echo Example: build_windows.bat C:\Qt\6.10.2\msvc2022_64
    exit /b 1
)

for %%I in ("%QMAKE%") do set "QT_BIN=%%~dpI"
set "PATH=%QT_BIN%;%PATH%"
echo qmake: "%QMAKE%"

rem --- setup compiler and make tool ---
set "MAKE="
echo %QMAKE% | findstr /i "mingw" >nul
if not errorlevel 1 (
    call :setup_mingw
) else (
    call :setup_msvc
)

if not defined MAKE (
    echo [ERROR] Make tool not found ^(jom / nmake / mingw32-make^).
    exit /b 1
)
for %%I in ("%MAKE%") do set "PATH=%%~dpI;%PATH%"
echo make:  "%MAKE%"

rem --- clean and build ---
echo.
echo [1/4] Preparing build directory...
if exist "%BUILD_DIR%" rmdir /s /q "%BUILD_DIR%"
mkdir "%BUILD_DIR%" || goto fail

pushd "%BUILD_DIR%"

echo [2/4] Running qmake...
"%QMAKE%" "%PRO_FILE%" "CONFIG+=release" "CONFIG-=debug" "CONFIG-=debug_and_release"
if errorlevel 1 (
    popd
    goto fail
)

echo [3/4] Compiling (release^)...
if /i "%MAKE:mingw32-make=%" neq "%MAKE%" (
    "%MAKE%" -j%NUMBER_OF_PROCESSORS%
) else (
    "%MAKE%"
)
if errorlevel 1 (
    popd
    goto fail
)
popd

rem --- find output exe ---
set "EXE="
for %%P in ("%BUILD_DIR%\bin\release\basekomp2.exe" "%BUILD_DIR%\release\basekomp2.exe" "%BUILD_DIR%\basekomp2.exe") do (
    if not defined EXE if exist "%%~fP" set "EXE=%%~fP"
)
if not defined EXE (
    echo [ERROR] basekomp2.exe not found in %BUILD_DIR%
    goto fail
)
for %%I in ("%EXE%") do set "OUT_DIR=%%~dpI"

echo [4/4] Deploying Qt dependencies...
set "WDEPLOY="
if exist "%QT_BIN%windeployqt.exe" set "WDEPLOY=%QT_BIN%windeployqt.exe"
if not defined WDEPLOY if exist "%QT_BIN%windeployqt6.exe" set "WDEPLOY=%QT_BIN%windeployqt6.exe"
if defined NO_DEPLOY (
    echo Skipped ^(NO_DEPLOY^).
) else if defined WDEPLOY (
    "%WDEPLOY%" --release --compiler-runtime --dir "%OUT_DIR%." "%EXE%"
    if errorlevel 1 goto fail
) else (
    echo windeployqt not found - skipping deploy.
)

echo.
echo [SUCCESS] Build finished!
echo   Executable: %EXE%
echo   Output dir: %OUT_DIR%
exit /b 0

:setup_mingw
for /f "delims=" %%I in ('where mingw32-make.exe 2^>nul') do if not defined MAKE set "MAKE=%%I"
if not defined MAKE (
    for /d %%D in ("C:\Qt\Tools\mingw*") do (
        if not defined MAKE if exist "%%~fD\bin\mingw32-make.exe" set "MAKE=%%~fD\bin\mingw32-make.exe"
    )
)
exit /b 0

:setup_msvc
where cl.exe >nul 2>&1
if not errorlevel 1 goto find_msvc_make

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto find_msvc_make

set "VS_DIR="
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_DIR=%%I"
if not defined VS_DIR goto find_msvc_make
if not exist "%VS_DIR%\VC\Auxiliary\Build\vcvars64.bat" goto find_msvc_make

echo Initializing Visual Studio environment...
call "%VS_DIR%\VC\Auxiliary\Build\vcvars64.bat" >nul

:find_msvc_make
for /f "delims=" %%I in ('where jom.exe 2^>nul') do if not defined MAKE set "MAKE=%%I"
if not defined MAKE if exist "C:\Qt\Tools\QtCreator\bin\jom\jom.exe" set "MAKE=C:\Qt\Tools\QtCreator\bin\jom\jom.exe"
if not defined MAKE if exist "C:\Qt6.10.2-msvc2022\qt6.10.2-x64-msvc2022\Qt\Tools\QtCreator\bin\jom\jom.exe" set "MAKE=C:\Qt6.10.2-msvc2022\qt6.10.2-x64-msvc2022\Qt\Tools\QtCreator\bin\jom\jom.exe"
if not defined MAKE (
    for /f "delims=" %%I in ('where nmake.exe 2^>nul') do if not defined MAKE set "MAKE=%%I"
)
exit /b 0

:fail
echo.
echo [FAILED] BUILD ERROR!
exit /b 1

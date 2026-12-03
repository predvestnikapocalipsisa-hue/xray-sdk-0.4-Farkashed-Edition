@echo off
rem Removes what the build of the SDK leaves behind.
rem
rem   CleanBuild.bat         intermediate files of the compiler and linker leftovers in BuildedSDK
rem                          (the next build of the SDK is a full one)
rem   CleanBuild.bat full    also the .pdb/.map debug symbols and the import libraries
rem                          (crash reports lose the names of the functions)
rem
rem Sources, the built SDK itself and its gamedata are never touched.

setlocal EnableExtensions
cd /d "%~dp0"

set "FULL="
if /i "%~1"=="full" set "FULL=1"
if /i "%~1"=="/full" set "FULL=1"

echo Cleaning the build of the SDK in %CD%
if defined FULL (echo Mode: full) else (echo Mode: normal)
echo.

rem ---- intermediate files: objects, precompiled headers, logs of MSBuild
call :removeDir "output\Intermediate"
call :removeDir "x64"
call :removeDir "LauncherAssets\output"
call :removeDir "External\LuaJIT\src\x64"

rem ---- linker leftovers next to the binaries
for /d %%D in ("BuildedSDK\*") do (
    call :removeFiles "%%~D" "ilk exp iobj ipdb lastbuildstate tlog"
    if defined FULL call :removeFiles "%%~D" "pdb map lib"
)
for /d %%D in ("LauncherAssets\BuildedSDK\*") do (
    call :removeFiles "%%~D" "ilk exp iobj ipdb"
    if defined FULL call :removeFiles "%%~D" "pdb"
)

rem ---- import libraries of the projects: needed only by the next build
if defined FULL call :removeDir "output\libraries_x64_Release"
if defined FULL call :removeDir "output\libraries_x64_Debug"
if defined FULL call :removeDir "output\libraries_Win32_Release"
if defined FULL call :removeDir "output\libraries_Win32_Debug"

rem ---- stray files of Visual Studio and Windows in the sources
for /r %%F in (*.aps *.TMP *.VC.db *AssemblyReference.cache Thumbs.db ehthumbs.db) do (
    if exist "%%F" (
        del /f /q "%%F" >nul 2>&1 && echo   removed %%F
    )
)

echo.
echo Done.
endlocal
exit /b 0

:removeDir
if exist "%~1\" (
    rd /s /q "%~1" >nul 2>&1
    if exist "%~1\" (echo   could not remove %~1 - is the SDK or Visual Studio running?) else (echo   removed %~1\)
)
exit /b 0

:removeFiles
for %%P in (%~2) do (
    for %%F in ("%~1\*.%%P") do (
        if exist "%%~F" (
            del /f /q "%%~F" >nul 2>&1
            if exist "%%~F" (echo   could not remove %%~F) else (echo   removed %%~F)
        )
    )
)
exit /b 0

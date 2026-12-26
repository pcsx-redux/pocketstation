@echo off
rem Finds compilers for the Makefiles, and says nothing when there is none.
rem   windows-tools.cmd arm PREFIX   path=1 when PREFIX-gcc is on PATH, else bin=<its folder>
rem   windows-tools.cmd host         cl=, include= and lib= from Visual Studio, else gxx=1 when g++ is on PATH
rem The answer is one key=value word per line, with '?' standing for a space.
setlocal EnableExtensions DisableDelayedExpansion
if "%~1"=="arm" goto arm
if "%~1"=="host" goto host
exit /b 1

:arm
set "GCC=%~2-gcc.exe"
where /q "%GCC%"
if not errorlevel 1 (
    echo path=1
    exit /b 0
)
rem The last match wins: the older installer's folders first, then the current one's.
set "BIN="
for %%r in ("%ProgramFiles(x86)%" "%ProgramW6432%") do (
    for /d %%d in ("%%~r\Arm GNU Toolchain %~2\*") do if exist "%%~d\bin\%GCC%" set "BIN=%%~d\bin"
)
for /d %%t in ("%ProgramW6432%\Arm\GNU Toolchain *-%~2") do (
    for /d %%d in ("%%~t\*") do if exist "%%~d\bin\%GCC%" set "BIN=%%~d\bin"
)
if not defined BIN exit /b 0
set "BIN=%BIN:\=/%"
echo bin=%BIN: =?%
exit /b 0

:host
where /q g++.exe
if not errorlevel 1 set "GXX=1"
rem Visual Studio's script fails on a PATH that is too long, and needs nothing but Windows itself.
set "PATH=%SystemRoot%\System32;%SystemRoot%;%SystemRoot%\System32\Wbem;%SystemRoot%\System32\WindowsPowerShell\v1.0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VS="
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS goto nocl
set "VSCMD_SKIP_SENDTELEMETRY=1"
set "INCLUDE="
set "LIB="
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
set "CLEXE="
for %%i in (cl.exe) do set "CLEXE=%%~$PATH:i"
if not defined CLEXE goto nocl
set "CLEXE=%CLEXE:\=/%"
echo cl=%CLEXE: =?%
echo include=%INCLUDE: =?%
echo lib=%LIB: =?%
exit /b 0

:nocl
if defined GXX echo gxx=1
exit /b 0

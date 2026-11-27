@echo off
rem Sets up MSVC x64 in the calling batch file's environment: call it after setlocal, then check the exit code.
rem The default toolset (WL3_VCVARS_VER) is the one releases are built with, so every PC compiles the same way.
set "VCVARS_VER=%WL3_VCVARS_VER%"
if not defined VCVARS_VER set "VCVARS_VER=14.44"
set "VSINSTALLER=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
set "VCVARS=%WL3_VCVARS%"
if defined VCVARS goto :call_vcvars
if not exist "%VSINSTALLER%\vswhere.exe" goto :default_vcvars
rem Not -latest: the newest install may lack the pinned toolset.
for /f "usebackq delims=" %%i in (`"%VSINSTALLER%\vswhere.exe" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -sort -property installationPath`) do (
    if not defined VCVARS if exist "%%i\VC\Tools\MSVC\%VCVARS_VER%*" set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
)
:default_vcvars
if not defined VCVARS set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    echo %~nx0: no Visual Studio install has the MSVC %VCVARS_VER% toolset. Install it, or set WL3_VCVARS; see the per-PC settings in AGENTS.md
    exit /b 1
)
:call_vcvars
rem vcvars runs vswhere.exe from PATH
set "PATH=%VSINSTALLER%;%PATH%"
rem vcvars can fail and still exit 0, so success is judged by the VCToolsVersion it sets.
set VCToolsVersion=
call "%VCVARS%" -vcvars_ver=%VCVARS_VER% >nul || set VCToolsVersion=
if not defined VCToolsVersion (
    echo %~nx0: no MSVC %VCVARS_VER% toolset from "%VCVARS%"; see the per-PC settings in AGENTS.md
    exit /b 1
)
echo MSVC %VCToolsVersion% from %VCVARS%
exit /b 0

@echo off
setlocal
cd /d "%~dp0"
set "NEREID_CONFIG=%~1"
if not defined NEREID_CONFIG set "NEREID_CONFIG=Debug"
set "NEREID_PLATFORM=%~2"
if not defined NEREID_PLATFORM set "NEREID_PLATFORM=x86"
set "NEREID_OUT=%NEREID_CONFIG%"
if /i "%NEREID_PLATFORM%"=="x64" set "NEREID_OUT=x64\%NEREID_CONFIG%"
if /i "%~3"=="nosymbols" set "NEREID_BUILD_OPTIONS=/p:NereidNoSymbols=true /p:LinkIncremental=false"
set "NEREID_MSBUILD="
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "NEREID_MSBUILD=%%i\MSBuild\Current\Bin\MSBuild.exe"
if not defined NEREID_MSBUILD (
  echo Visual Studio 2022 C++ build tools were not found.
  exit /b 1
)
"%NEREID_MSBUILD%" SimpleGame.sln /p:Configuration=%NEREID_CONFIG% /p:Platform=%NEREID_PLATFORM% %NEREID_BUILD_OPTIONS% /v:minimal /nologo
if errorlevel 1 exit /b 1
"%NEREID_OUT%\SimpleGame.exe" --smoke-test
if errorlevel 1 exit /b 1
"%NEREID_OUT%\SimpleGame.exe" --equipment-ui-test
exit /b %errorlevel%

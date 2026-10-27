@echo off
setlocal
cd /d "%~dp0"
set "NEREID_MSBUILD="
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set "NEREID_MSBUILD=%%i"
if not defined NEREID_MSBUILD (
  echo Visual Studio 2022 C++ build tools were not found.
  exit /b 1
)
"%NEREID_MSBUILD%" SimpleGame.sln /p:Configuration=Debug /p:Platform=x86 /p:NereidNoSymbols=true /p:LinkIncremental=false /v:minimal /nologo
if errorlevel 1 exit /b 1
"Debug\SimpleGame.exe" --smoke-test

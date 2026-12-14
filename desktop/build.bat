@echo off
setlocal
pushd "%~dp0"
set "VS_VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VS_VCVARS%" (
  echo [ERROR] Visual Studio vcvars64.bat not found: %VS_VCVARS%
  popd
  exit /b 1
)
call "%VS_VCVARS%" >nul
if not exist "..\bin" mkdir "..\bin"

rc.exe /nologo /fo "app.res" "app.rc"
if errorlevel 1 (
  popd
  exit /b 1
)

cl.exe /nologo /utf-8 /std:c++17 /O2 /MT /EHsc /GR- /DNDEBUG /GL /Gy /Gw /W3 ^
  /Fe:"..\bin\V-Tool Hidden USB Tool.exe" ^
  "src\util.cpp" ^
  "src\protect.cpp" ^
  "src\plist_mini.cpp" ^
  "src\tweaks.cpp" ^
  "src\backup.cpp" ^
  "src\device.cpp" ^
  "src\dl.cpp" ^
  "src\restore.cpp" ^
  "src\app.cpp" ^
  "src\airtraffic.cpp" ^
  "src\notify.cpp" ^
  "src\autosign.cpp" ^
  "src\gui_main.cpp" ^
  "app.res" ^
  /link /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF /DEBUG:NONE /MANIFEST:NO ^
  /NXCOMPAT /DYNAMICBASE /HIGHENTROPYVA ^
  /MAP:"V-Tool Hidden Pro.map"
if errorlevel 1 (
  del /q *.obj "app.res" 2>nul
  popd
  exit /b 1
)

del /q *.obj "app.res" 2>nul

set "VMP_EXE=C:\Program Files\VMProtect Lite\VMProtect.exe"
if exist "%VMP_EXE%" (
  powershell -NoProfile -ExecutionPolicy Bypass -File "protect_vmp.ps1" -ExePath "..\bin\V-Tool Hidden USB Tool.exe" -MapPath "V-Tool Hidden Pro.map" -VmpConfigPath "V-Tool Hidden Pro.vmp"
  set "VMP_ERR=%errorlevel%"
  del /q "V-Tool Hidden Pro.map" 2>nul
  popd
  if not "%VMP_ERR%"=="0" exit /b %VMP_ERR%
  echo Build + VMProtect Lite succeeded: ..\bin\V-Tool Hidden USB Tool.exe
) else (
  echo Clean stripped Release build succeeded: ..\bin\V-Tool Hidden USB Tool.exe
  echo External MAP for Enigma Protector VM: desktop\V-Tool Hidden Pro.map
  popd
)

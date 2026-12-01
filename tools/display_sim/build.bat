@echo off
rem Builds the Nexfoot display emulator with MSVC. Usage: build.bat <outdir>
setlocal
set OUT=%~1
if "%OUT%"=="" set OUT=%~dp0build
if not exist "%OUT%" mkdir "%OUT%"
set VCVARS=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat
if not exist "%VCVARS%" set VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat
call "%VCVARS%" >nul || exit /b 1
set APP=%~dp0..\..\apps\spp_and_le\examples\trans_data
cl /nologo /std:c11 /W3 /wd4244 /wd4267 /wd4018 /wd4146 /wd4334 /D_CRT_SECURE_NO_WARNINGS ^
   /I"%~dp0include" /I"%APP%" /Fo"%OUT%\\" /Fe"%OUT%\nexfoot_display_sim.exe" ^
   "%~dp0sim.c" "%~dp0scenarios.c" "%APP%\md400_display.c" "%APP%\gt1000_proto.c" "%APP%\md400_art.c"
exit /b %ERRORLEVEL%

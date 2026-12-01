@echo off
rem Builds the artwork host tests with MSVC and AddressSanitizer. Usage: build.bat <outdir>
setlocal
set OUT=%~1
if "%OUT%"=="" set OUT=%~dp0build
if not exist "%OUT%" mkdir "%OUT%"
set VCVARS=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat
if not exist "%VCVARS%" set VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat
call "%VCVARS%" >nul || exit /b 1
set APP=%~dp0..\..\apps\spp_and_le\examples\trans_data
cl /nologo /std:c11 /W3 /wd4244 /wd4267 /wd4018 /D_CRT_SECURE_NO_WARNINGS /fsanitize=address /Zi /Od ^
   /I"%APP%" /Fo"%OUT%\\" /Fd"%OUT%\\" /Fe"%OUT%\art_test.exe" ^
   "%~dp0art_test.c" "%APP%\md400_art.c"
if errorlevel 1 exit /b 1
rem The ASan runtime DLL ships next to cl.exe; keep a copy beside the test.
for %%D in (clang_rt.asan_dynamic-x86_64.dll) do (
    for /f "delims=" %%P in ('where %%D 2^>nul') do copy /y "%%P" "%OUT%\" >nul
)
exit /b 0

@echo off
rem Builds hwpimg.dll (x64 and x86) with the newest installed Visual Studio (2022 or later), runs the engine tests,
rem and builds the .NET Framework 4.8 wrapper. Run from a Visual Studio Developer Command Prompt.
setlocal
cd /d "%~dp0"

cmake -S . -B build\win-x64 -A x64 || exit /b 1
cmake --build build\win-x64 --config Release || exit /b 1
build\win-x64\Release\hwpimg_tests.exe samples || exit /b 1

cmake -S . -B build\win-x86 -A Win32 || exit /b 1
cmake --build build\win-x86 --config Release || exit /b 1
build\win-x86\Release\hwpimg_tests.exe samples || exit /b 1

dotnet build dotnet\HwpImage.sln -c Release || exit /b 1
echo.
echo Done. Wrapper: dotnet\HwpImage.Net\bin\Release\net48\ (with x64\ and x86\hwpimg.dll)
echo Test app: dotnet\HwpImage.TestApp\bin\Release\net48\HwpImage.TestApp.exe

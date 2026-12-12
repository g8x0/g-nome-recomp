@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=x86 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
cmake -S . -B build/native-ninja -G Ninja -DCMAKE_BUILD_TYPE=Release > .local\analysis\gpu-configure.log 2>&1
if errorlevel 1 exit /b 1
cmake --build build/native-ninja --target GNomeGpuReplay --parallel 4 > .local\analysis\gpu-build.log 2>&1
exit /b %errorlevel%

@echo off
rem Compila el motor nativo para Windows x64 (pruebas del backend D3D12 en el PC).
set "VS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
set "PATH=%VS%\VC\Tools\Llvm\x64\bin;%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
cd /d "%~dp0.."
if not exist out\win\build.ninja (
  cmake -S app -B out/win -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DREXSDK_DIR=%CD%/sdk -DREXGLUE_USE_VULKAN=ON -DREXGLUE_USE_D3D12=ON -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2 || exit /b 1
)
cmake --build out/win --target nfsmw -j 8 -- -k 0 || exit /b 1
echo COMPILADO

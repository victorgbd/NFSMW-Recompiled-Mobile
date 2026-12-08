@echo off
rem Compila el motor nativo como app UWP x64 (Xbox One en modo desarrollador, docs/motor-nativo-d3d12.md).
rem El entorno "store" pone en LIB el CRT de la Store (vcruntime140_app); el SDK enlaza contra WindowsApp.lib.
rem -mno-sse4a: el Jaguar tiene SSE4a pero los Intel no, y asi el mismo binario se prueba en el PC.
rem Sin el plugin de la GPU emulada: en la consola solo va el renderizador nativo con D3D12.
set "VS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x64 store >nul 2>&1
set "PATH=%VS%\VC\Tools\Llvm\x64\bin;%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
cd /d "%~dp0.."
if not exist out\uwp\build.ninja (
  cmake -S app -B out/uwp -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DREXSDK_DIR=%CD%/sdk -DREXGLUE_PLATFORM_UWP=ON "-DCMAKE_C_STANDARD_LIBRARIES=-lWindowsApp -loldnames" "-DCMAKE_CXX_STANDARD_LIBRARIES=-lWindowsApp -loldnames" -DCMAKE_EXE_LINKER_FLAGS=-lWindowsApp -DCMAKE_SHARED_LINKER_FLAGS=-lWindowsApp -DREXGLUE_BUILD_XENOS=OFF -DREXGLUE_USE_VULKAN=ON -DREXGLUE_USE_D3D12=ON "-DCMAKE_C_FLAGS=-march=btver2 -mno-sse4a" "-DCMAKE_CXX_FLAGS=-march=btver2 -mno-sse4a" || exit /b 1
)
cmake --build out/uwp --target nfsmw -j 8 -- -k 0 || exit /b 1
echo COMPILADO

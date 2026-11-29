@echo off

if not exist build\win32 mkdir build\win32

pushd build\win32

cmake ../.. ^
    -G "Visual Studio 17 2022" ^
    -DCMAKE_PREFIX_PATH="C:/Qt/6.8.0/msvc2022_64;D:/dev/lib/vcpkg/installed/x64-windows" ^
    -DCMAKE_TOOLCHAIN_FILE="D:/dev/lib/vcpkg/scripts/buildsystems/vcpkg.cmake"

popd

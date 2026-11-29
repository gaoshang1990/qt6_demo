@echo off

if not exist build\mingw mkdir build\mingw

pushd build\mingw

cmake ../.. ^
    -G "MinGW Makefiles" ^
    -DCMAKE_BUILD_TYPE=Release, ^
    -DCMAKE_PREFIX_PATH="C:/Qt/6.8.0/mingw_64;D:/dev/lib/vcpkg/installed/x64-mingw-dynamic" ^
    -DCMAKE_TOOLCHAIN_FILE="D:/dev/lib/vcpkg/scripts/buildsystems/vcpkg.cmake"

popd

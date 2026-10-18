# AGENTS.md

本文件用于指导 AI 编码助手在本仓库中工作。与用户交流、编写提交信息统一使用中文。

## 项目概览

- 项目名 `qt6_demo`，基于 Qt 6.8.0 的 Qt Quick 桌面应用示例。
- C++17，QML 模块 URI 为 `UserCom`，入口 `res/qml/Main.qml`（`engine.loadFromModule("UserCom", "Main")`）。
- `src/lib/utils/` 为预编译静态库 `utils4c.lib` 及其头文件（纯 C 接口，`extern "C"` 包装）。日志接口见 `utils_log.h`：`slog_*` 单例宏、`mlog_*` 多例宏。该库为外部构建的二进制文件，不要尝试从源码重建。

## 目录结构

```text
cmake/          构建辅助模块（utils_cmake.cmake、utils_git.cmake、version.h 模板、交叉编译工具链）
res/            qrc / qml / js 资源
script/         make_version.bat、clean.bat
src/app/        应用入口 main.cpp；version.h 为构建时生成，勿手改
src/lib/utils/  预编译库与头文件
build/          构建输出目录（已 gitignore）
```

## 构建与运行

使用 CMake Presets（见 `CMakePresets.json`），构建目录为 `build/<preset>`。主要平台 preset：

- `win32`：VS 2022 x64（主要开发平台），要求 Qt 位于 `C:/Qt/6.8.0/msvc2022_64`，依赖 `$env:VCPKG_ROOT`。
- `linux`：Unix Makefiles。
- `mingw`：通过 vcpkg 交叉编译 aarch64-linux。
- `android`：arm64-android 三方库。

常用命令（PowerShell）：

```powershell
cmake --preset win32                  # 生成构建文件（VSCode 任务: cmake_win32）
cmake --build --preset win32-debug    # Debug 构建（任务: build_win32d）
cmake --build --preset win32-release  # Release 构建（任务: build_win32）
```

- 部署 Qt 运行时：VSCode 任务 `deployqt_win32` / `deployqt_win32d`（windeployqt）。
- 清理构建目录：任务 `clean`（`script/clean.bat`），仅清理 `build/` 下的 win32/mingw/android。
- 调试：`.vscode/launch.json` 运行 `build/win32/Debug/qt6_demo.exe`，已配置 Qt bin 到 PATH。
- MSVC 下 Debug 使用控制台子系统（便于查看日志），Release 使用窗口子系统；编译选项包含 `/utf-8` 与 DLL 运行时。

## 代码组织约定（重要）

- **源文件自动收集**：CMake 会递归收集 `src/` 下的 `*.c/*.cpp/*.h/*.hpp`、`res/` 下的 `*.qrc/*.qml/*.js`，以及平台对应的库文件（MSVC: `src/` 下 `*.lib`；其他平台: `*.so/*.a`）。新增文件放入对应目录即可，**不要**在 `CMakeLists.txt` 中手工维护文件列表。
- 新增 qml/js 资源时，需同步登记到 `res/project.qrc`。
- **版本号自动生成**：`src/app/version.h` 由 `cmake/utils_git.cmake` 在 CMake 配置阶段依据 git 提交次数生成（模板 `cmake/version.h.in`），规则为 `major = commits/1000`、`minor = (commits/100)%10`、`patch = commits%100`。该文件已 gitignore，请勿手动编辑；亦可用 `script/make_version.bat` 单独生成。
- 头文件使用 `_XXX_H___` 风格的 include guard；C 接口使用 `extern "C"` 包装。

## 代码风格

- C/C++：遵循 C++17；命名与 `src/lib/utils/` 现有风格一致（小写下划线，如 `str2byte`、`mlog_init`）。
- 注释：使用 `/* */`（导出接口用 `/** */` Doxygen 风格）；中文注释使用半角标点；标识符与专业术语保持英文。
- QML/JS 文件同样使用 `/** */` 中文说明注释。

## Git 与终端约定

- 终端使用 PowerShell，命令串联用 `;` 而不是 `&&`。
- 提交信息使用中文，遵循 `feat: / fix: / chore: / docs:` 前缀，一次提交只做一件事，必要时拆分多次提交。
- 不要提交 `build/`、`src/app/version.h`、`.qmlls.ini`、`.vscode/settings.json`（已在 `.gitignore` 中）。

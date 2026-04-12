## 工程构建说明

## 1. 文档目的
本文件只描述当前仓库的工程依赖、推荐环境、构建入口、产物位置与常见问题，方便后续开发者或 AI 直接定位“怎么把项目编译出来”。

如果目标是复现 `ReBarDxe -> NvStrapsReBar.ffs` 的完整构建/打包流程，尤其是要在**其它电脑**上重新配置变量、定位 MSVC/NASM 目录、分步排障，应优先查看：
- `doc-build-rebar_dxe.md`

该文档是 `ReBarDxe` 构建与打包的详细复现指南；本文只保留工程级总览。

## 2. 项目产物
本项目有两个主要构建产物：
- `NvStrapsReBar.ffs`：给主板 UEFI 镜像集成的 DXE 驱动
- `NvStrapsReBar.exe`：Windows 下的配置工具

对应目录：
- `ReBarDxe/`：EDK2 + Python 打包流程，生成 `.ffs`
- `ReBarState/`：CMake + C++23 modules，生成 `.exe`

## 3. 官方支持的构建环境
当前仓库的官方文档是 **Windows-only 构建**。虽然部分文件来自可跨平台项目，但本仓库当前应优先按 Windows 环境理解和维护。

推荐环境：
- Windows 10/11 x64
- Visual Studio 2022 Community / Build Tools（安装“使用 C++ 的桌面开发”或等效 C++ Build Tools）
- Windows SDK（通常随 VS 一起安装）
- Python 3.x
- Git
- CMake 3.28 或更高
- NASM
- EDK2 源码树（用于构建 UEFI DXE 驱动）
- Python 模块：`pefile`

## 4. 关键依赖说明
### 4.1 UEFI 侧依赖
`ReBarDxe/` 不是独立裸编译目录，而是依赖 **EDK2 build system**：
- `ReBarDxe/ReBar.dsc`：EDK2 平台描述
- `ReBarDxe/ReBarDxe.inf`：EDK2 模块描述
- `ReBarDxe/buildffs.py`：总体流程脚本，串联“构建 + 打包”
- `ReBarDxe/build_rebardxe.py`：构建步骤脚本，负责调用 EDK2 `build`
- `ReBarDxe/package_rebardxe.py`：打包步骤脚本，负责补 `NX_COMPAT` 并封装 `PE32 + UI`

此外仓库里还保留了一个用于复现作者历史可用样本的遗留目录：
- `ReBarDxe0.3/`：作者兼容的 `v0.3` 构建目录；当前已验证其作者版复现需要 `MSVC/Linker 14.39`，且当前项目已统一为 `PE32 + UI` 打包，不带 `DXE_DEPEX`

因此要成功生成 `NvStrapsReBar.ffs`，系统里必须能直接调用：
- `build`
- `GenSec`
- `GenFfs`
- `python`

这些命令通常来自已初始化的 EDK2 环境。

### 4.2 Windows 工具侧依赖
`ReBarState/` 使用 CMake 构建，关键要求：
- `cmake_minimum_required(VERSION 3.28)`
- `CMAKE_CXX_STANDARD 23`
- 启用了 `CMAKE_CXX_SCAN_FOR_MODULES`
- 使用 C++23 modules（`.ixx`）
- 链接系统库：`DXGI`、`SetupAPI`、`CfgMgr32`

因此编译器必须具备较新的 C++23 modules 支持。仓库中已经针对：
- `MSVC`
- `Clang`
做了不同处理，见 `ReBarState/cmake/CxxStdModule.cmake`。

## 5. 推荐目录摆放方式
官方 wiki 推荐把仓库放在 `edk2` 根目录下，目录结构类似：
- `%UserProfile%\edk2\`
- `%UserProfile%\edk2\NvStrapsReBar\`

推荐这样放置的原因：
- `ReBarDxe` 下的构建脚本会根据脚本自身位置推导 `EDK2_ROOT`
- `ReBarDxe/ReBar.dsc` 的平台路径仍然假设当前仓库是 `edk2` 根目录下的 `NvStrapsReBar/`

如果只构建 `ReBarState`，理论上只要 `ReBarState/` 与 `../ReBarDxe/` 相对关系不变即可；但为了统一维护方式，仍建议整个仓库直接放到 `edk2` 根下。

## 6. 一次性环境准备
建议按下面顺序准备环境：
1. 安装 Visual Studio 2022 Community / Build Tools，并勾选“使用 C++ 的桌面开发”或等效 C++ Build Tools
2. 安装 Python 3，并加入 PATH
3. 安装 Git
4. 安装 CMake 3.28+
5. 安装 NASM，并配置：
   - `NASM_PREFIX=%ProgramFiles%\NASM\`
   - 把 `%ProgramFiles%\NASM` 加到 `PATH`
6. 安装 Python 依赖：`pip install pefile`
7. 克隆 `edk2` 并初始化 submodule
8. 把本仓库克隆到 `edk2` 根目录下

可用性检查命令：
- `python --version`
- `pip --version`
- `git --version`
- `nasm --version`
- `cmake --version`

## 7. EDK2 初始化
先准备 EDK2：
1. 克隆 `tianocore/edk2`
2. 执行 submodule 初始化
3. 打开 **x86 Native Tools Command Prompt for VS 2022**
4. 进入 `edk2` 根目录执行 `edksetup.bat Rebuild`

然后检查 `Conf/target.txt`，官方 wiki 推荐：
- `TARGET = RELEASE`
- `TARGET_ARCH = X64`
- `TOOL_CHAIN_TAG = VS2019`

注意：
- 这里的 `VS2019` 是 EDK2 的工具链标签，不等于你必须安装 VS2019 IDE
- 官方 wiki 实际建议安装的是 VS2022，再配合 EDK2 的该工具链设置使用

## 8. 构建 UEFI DXE 驱动
在 **x86 Native Tools Command Prompt for VS 2022** 中执行：
1. 进入 `edk2` 根目录
2. 如果环境没初始化，执行 `edksetup.bat`
3. 设置 `VS2019_PREFIX`、`NASM_PREFIX`、`TARGET`、`TARGET_ARCH`、`TOOL_CHAIN_TAG`
4. 执行 `py -3 NvStrapsReBar\ReBarDxe\buildffs.py RELEASE`

如果当前入口不是开发者命令行，而是 PowerShell / VSCode 任务 / 自动化宿主，建议先显式加载 `VsDevCmd.bat`，再执行 `edksetup.bat` 和后续脚本；否则可能出现标准头缺失、UCRT 环境不完整、`nmake` 路径不正确等问题。

构建过程会做这些事：
- 调用 `build_rebardxe.py` 执行 EDK2 `build`
- 找到生成的 `NvStrapsReBar.efi`
- 用 `package_rebardxe.py` 设置 `NX_COMPAT`
- 调用 `GenSec` 和 `GenFfs`
- 把 `PE32 + UI` 一起封进 FFS
- 最终生成 `NvStrapsReBar.ffs`

如果目标是复现作者历史可用 `v0.3`，则应使用：
- `py -3 NvStrapsReBar\ReBarDxe0.3\buildffs.py RELEASE`

更详细的跨机器复现说明见：`doc-build-rebar_dxe.md`

默认产物位置：
- `%UserProfile%\edk2\Build\NvStrapsReBar\RELEASE_*\X64\NvStrapsReBar.efi`
- `%UserProfile%\edk2\Build\NvStrapsReBar\RELEASE_*\X64\NvStrapsReBar.ffs`

## 9. 构建 Windows 配置工具
同样建议在已加载 VS 工具链的命令行中执行：
1. 进入 `NvStrapsReBar\ReBarState`
2. 创建并进入 `build` 目录
3. 执行 `cmake ..`
4. 执行 `cmake --build . --config Release`

默认产物位置通常是：
- `ReBarState\build\Release\NvStrapsReBar.exe`

说明：
- `ReBarState/CMakeLists.txt` 会同时编译本目录的 C++ module 文件和 `../ReBarDxe/` 下的共享 C 源文件
- Windows 下会自动链接 `DXGI`、`SetupAPI`、`CfgMgr32`
- `MSVC` 下还会设置管理员权限 manifest

## 10. IDE / clangd 辅助文件
以下文件主要服务于开发体验，不是正式构建入口：
- `compile_commands.template.json`
- `ReBarState/compile_commands.template.json`

它们用于给 clangd / IDE 提供补全、跳转、静态分析所需的编译参数参考。

## 11. 常见问题
### 11.1 `build` / `GenFfs` / `GenSec` 找不到
说明 EDK2 环境没有初始化，或者不是在已执行 `edksetup.bat` 的命令行里构建。

### 11.2 PowerShell / 自动化里变量明明设置了，但仍缺标准头或工具链路径异常
优先检查：
- 是否真的先加载了 `VsDevCmd.bat`
- `VS2019_PREFIX` / `NASM_PREFIX` 是否进入了最终执行 `build` 的那个进程
- 如果 MSVC 路径带空格，是否需要把 `VS2019_PREFIX` 改用 8.3 短路径

### 11.3 `pefile` 导入失败
说明 Python 依赖未安装，执行：`pip install pefile`。

### 11.4 CMake 配置失败或 modules 相关报错
优先检查：
- CMake 版本是否达到 3.28+
- 是否使用支持 C++23 modules 的 MSVC / Clang
- VS 的 C++ 工具链和 Windows SDK 是否完整安装

### 11.5 仓库路径不对导致 `buildffs.py` / `build_rebardxe.py` 找不到平台文件
优先检查仓库是否位于 `edk2` 根目录下的 `NvStrapsReBar/`。

## 12. 维护建议
- 如果后续调整构建方式，优先更新本文件的“官方支持环境”“EDK2 初始化”“构建 UEFI DXE 驱动”“构建 Windows 配置工具”四个章节
- 如果未来增加 CI、预设脚本、包管理器或一键构建脚本，也应在本文件补充
- 本文只保留当前有效的工程构建方式，不记录历史构建方案


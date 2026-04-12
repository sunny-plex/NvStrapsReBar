## 从源码到 FFS 的最终可复现构建命令

## 1. 文档目的
本文用于指导后续开发者在**其它 Windows 电脑**上稳定复现 `ReBarDxe -> NvStrapsReBar.ffs` 的构建与打包。

本文重点说明：
- 哪些变量必须先确认
- 这些变量在新电脑上通常应该去哪里找
- 当前仓库提供的脚本分别负责什么
- 主线 `ReBarDxe` 与作者兼容的 `ReBarDxe0.3` 当前分别有哪些构建要求

## 2. 目录与环境前提
推荐目录结构：
- `D:\project\edk2\`
- `D:\project\edk2\NvStrapsReBar\`

也就是说：
- `EDK2_ROOT=<你的 edk2 根目录>`
- `REPO_ROOT=<EDK2_ROOT>\NvStrapsReBar`

当前构建方式默认：
- 在 Windows 下执行
- 使用 **x86 Native Tools Command Prompt for VS 2022** 或等效开发者命令行
- EDK2 工具链标签使用 `VS2019`
- 仓库位于 `edk2` 根目录下的 `NvStrapsReBar\`

## 3. 关键变量与定位方法
### 3.1 `VS2019_PREFIX`
作用：让 EDK2 的 `VS2019` 工具链标签实际映射到本机可用的 MSVC 目录。

要求：
- 必须指向 `...\VC\Tools\MSVC\<版本号>\`
- **末尾保留反斜杠 `\`**

当前机器已验证值：
- 长路径：`C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.39.33519\`
- 当前用于 `VS2019_PREFIX` 的稳定写法：`C:\PROGRA~2\MICROS~2\2022\BUILDT~1\VC\Tools\MSVC\1439~1.335\`

在新电脑上通常去这里找：
- `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\<版本号>\`
- `C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\<版本号>\`
- 或你自定义的 VS 安装目录下对应位置

如果 EDK2 在带空格路径上调用工具链出现异常，可在 `VS2019_PREFIX` 中改用对应的 8.3 短路径。

### 3.2 `NASM_PREFIX`
作用：让 EDK2 能找到 `nasm.exe`。

要求：
- 必须指向**包含 `nasm.exe` 的目录**
- **末尾保留反斜杠 `\`**

当前机器已验证值：
- `C:\Program Files\NASM\`

在新电脑上可用下面方式确认：
- 先执行 `where nasm`
- 再把 `nasm.exe` 的上级目录作为 `NASM_PREFIX`

### 3.3 `TARGET / TARGET_ARCH / TOOL_CHAIN_TAG`
当前建议固定为：
- `TARGET=RELEASE`
- `TARGET_ARCH=X64`
- `TOOL_CHAIN_TAG=VS2019`

### 3.4 需要特别区分的两个 GUID
- 模块 `FILE_GUID`：`06a0b4db-3f73-4cbb-81fc-dabf6ea720c1`
- 当前 BIOS 集成验证使用的固定 FFS GUID：`90d10790-bbfa-404b-873b-5bdb3ada3c56`

注意：
- **不要把最终 FFS GUID 直接改成模块 `FILE_GUID`**
- 当前主线 `ReBarDxe/package_rebardxe.py` 和本地作者兼容 `v0.3` 复现，都仍以固定 FFS GUID `90D1...` 为准

## 4. 一次性依赖检查
至少确认下面几项已经满足：
- `edk2` 已完成 submodule 初始化
- `BaseTools` 已可用
- Python 已安装
- 已安装 `pefile`
- 已安装 NASM

如果 `pefile` 缺失，可执行：

```bat
py -3 -m pip install pefile
```

推荐先检查：

```bat
where cl
where nmake
where nasm
py -3 -c "import pefile; print(pefile.__version__)"
```

## 5. 仓库中的相关构建脚本
### 5.1 主线 `ReBarDxe/`
- `buildffs.py`：总体流程脚本，串联“构建 + 打包”
- `build_rebardxe.py`：只负责执行 EDK2 `build`
- `package_rebardxe.py`：只负责给 EFI 补 `NX_COMPAT`，并打包 `PE32 + UI`

推荐关系：
- 正常构建时，优先执行 `buildffs.py`
- 要排障时，再分别执行 `build_rebardxe.py` 和 `package_rebardxe.py`

### 5.2 作者兼容的 `ReBarDxe0.3/`
- `buildffs.py`：遗留的一体化脚本，用于复现作者历史可用 `v0.3`

当前已验证：
- `ReBarDxe0.3` 要复现作者可用样本，必须先对齐到 `MSVC/Linker 14.39`
- 构建出的 `PE` 本体可与作者样本一致
- 当前仓库已统一为与作者一致的打包策略：最终 `FFS` 为 `PE32 + UI`，**不带 `DXE_DEPEX`**

## 6. 推荐复现命令
先进入 `edk2` 根目录：

```bat
cd /d D:\project\edk2
```

然后设置关键变量并初始化 EDK2：

```bat
set "VS2019_PREFIX=C:\PROGRA~2\MICROS~2\2022\BUILDT~1\VC\Tools\MSVC\1439~1.335\"
set "NASM_PREFIX=C:\Program Files\NASM\"
set TARGET=RELEASE
set TARGET_ARCH=X64
set TOOL_CHAIN_TAG=VS2019
call edksetup.bat
```

如果当前入口不是已加载 VS 工具链的开发者命令行，而是 PowerShell / 自动化宿主，建议先显式调用 `VsDevCmd.bat`，再触发 `edksetup.bat` 和 Python 脚本。

### 6.1 一键跑主线完整流程

```bat
py -3 NvStrapsReBar\ReBarDxe\buildffs.py RELEASE
```

### 6.2 一键跑作者兼容的 `v0.3`

```bat
py -3 NvStrapsReBar\ReBarDxe0.3\buildffs.py RELEASE
```

### 6.3 只跑主线“构建”步骤

```bat
py -3 NvStrapsReBar\ReBarDxe\build_rebardxe.py RELEASE
```

### 6.4 只跑主线“打包”步骤

```bat
py -3 NvStrapsReBar\ReBarDxe\package_rebardxe.py RELEASE
```

## 7. 这套打包流程的关键点
### 7.1 主线 `ReBarDxe/package_rebardxe.py`
会做下面这些事：
- 从 `ReBarDxe.inf` 读取 `BASE_NAME / FILE_GUID`
- 从 `ReBar.dsc` 读取 `PLATFORM_NAME / OUTPUT_DIRECTORY`
- 定位 `NvStrapsReBar.efi`
- 给 `NvStrapsReBar.efi` 补 `NX_COMPAT`
- 生成：
  - `EFI_SECTION_PE32`
  - `EFI_SECTION_USER_INTERFACE`
- 使用固定 FFS GUID `90d10790-bbfa-404b-873b-5bdb3ada3c56` 生成 `NvStrapsReBar.ffs`

### 7.2 作者兼容的 `ReBarDxe0.3`
这次本地已验证：
- 先用 `MSVC/Linker 14.39` 构建，才能让 `PE` 本体与作者样本对齐
- 历史上本地脚本若额外打入 `DXE_DEPEX`，会比作者版多一个 22 字节 section
- 当前仓库已统一调整为：若目标是**完全复现作者可用的 `v0.3`**，默认就按 `PE32 + UI` 打包，不带 `DXE_DEPEX`

因此不要再把“最终 FFS 必须总是包含 `DXE_DEPEX`”写成通用结论；当前项目默认就是**不打 `DXE_DEPEX`**。

## 8. 预期产物位置
按当前配置，成功后应得到：
- `D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.efi`
- `D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.ffs`

如果目标是作者兼容的 `ReBarDxe0.3`，还会用到：
- `D:\project\edk2\Build\NvStrapsReBar03\RELEASE_VS2019\X64\NvStrapsReBar.efi`
- `D:\project\edk2\Build\NvStrapsReBar03\RELEASE_VS2019\X64\NvStrapsReBar.ffs`

## 9. 需要手工排障时优先检查的点
### 9.1 找不到 `build` / `GenSec` / `GenFfs`
先确认：
- 当前 shell 已执行 `call edksetup.bat`
- 当前目录是 `EDK2_ROOT`

### 9.2 提示找不到 `nasm`
优先检查：
- `NASM_PREFIX` 是否指向 `nasm.exe` 所在目录
- 结尾是否保留了反斜杠 `\`

### 9.3 VS2022 已安装，但 EDK2 仍要求 `VS2019`
这是 EDK2 工具链标签约定，不代表必须安装 VS2019 IDE。
关键是把：
- `VS2019_PREFIX`

正确指向本机实际存在的 MSVC 目录。

当前已验证的作者兼容 `v0.3` 需要对齐到：
- `MSVC/Linker 14.39`

如果构建是在 PowerShell / 自动化宿主里触发，除设置 `VS2019_PREFIX` 外，还应先加载 `VsDevCmd.bat`，否则可能出现标准头缺失、UCRT 环境不完整等问题。

### 9.4 旧命令能生成 FFS，但刷机后 DXE 不加载
优先先区分目标版本：
- 主线 `ReBarDxe/`：
  - 检查 FFS GUID 是否仍是 `90d10790-bbfa-404b-873b-5bdb3ada3c56`
  - 检查最终 FFS 是否仍按 `PE32 + UI` 打包
- 作者兼容 `ReBarDxe0.3`：
  - 检查是否已使用 `MSVC/Linker 14.39`
  - 检查最终 FFS 是否按 `PE32 + UI` 打包
  - 检查 FFS GUID 是否仍是 `90d10790-bbfa-404b-873b-5bdb3ada3c56`

## 10. 当前已验证环境
当前机器上已经实际跑通的关键环境如下：
- `edk2` 根目录：`D:\project\edk2`
- 仓库目录：`D:\project\edk2\NvStrapsReBar`
- Python：`3.11.4`
- `pefile`：`2024.8.26`
- VS 工具链目录：`C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.39.33519\`
- NASM 目录：`C:\Program Files\NASM\`

本文只保留当前有效的构建/打包方式，不记录历史尝试过程。
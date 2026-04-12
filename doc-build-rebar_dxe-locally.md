## ReBarDxe 本地构建/打包笔记（当前有效版）

## 1. 文档目的
本文只记录**当前这台本地开发机器**上已经验证过的 `ReBarDxe / ReBarDxe0.3 -> NvStrapsReBar.ffs` 构建与打包方式。

用途只有两个：
- 在这台机器上快速复现构建
- 本地排障时，确认当前有效命令、变量、产物位置和容易踩坑的点

本文不展开写跨机器迁移说明；跨机器复现请看 `doc-build-rebar_dxe.md`。

## 2. 当前已验证环境
- `edk2` 根目录：`D:\project\edk2`
- 仓库目录：`D:\project\edk2\NvStrapsReBar`
- Python：`C:\Users\sunny\AppData\Local\Programs\Python\Python311\python.exe`
- Python 版本：`3.11.4`
- `pefile`：`2024.8.26`
- EDK2 BaseTools：`D:\project\edk2\BaseTools\Bin\Win32`
- VS 工具链实际安装目录：`C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.39.33519\`
- 当前机器用于 `VS2019_PREFIX` 的稳定写法：`C:\PROGRA~2\MICROS~2\2022\BUILDT~1\VC\Tools\MSVC\1439~1.335\`
- `cl.exe`：`19.39.33523.0`
- `link.exe`：`14.39.33523.0`
- NASM 目录：`C:\Program Files\NASM\`

## 3. 当前版本的关键结论
### 3.1 当前仓库里有两套相关构建目标
- `ReBarDxe/`：当前主线脚本流
  - `buildffs.py`：总流程脚本
  - `build_rebardxe.py`：只负责执行 EDK2 `build`
  - `package_rebardxe.py`：只负责打包 `NvStrapsReBar.ffs`
- `ReBarDxe0.3/`：用于复现作者历史可用 `v0.3` 的遗留目录
  - 当前只有 `buildffs.py`

### 3.2 这次本地排障已经验证的事实
- 本地旧问题的关键根因之一是 **MSVC/Linker 版本不一致**：作者可用 `v0.3` 使用的是 `14.39`，本机旧环境是 `14.36`
- 对齐到 `MSVC 14.39` 后，重新构建出的 `ReBarDxe0.3`：
  - `entry_rva` 与作者版一致：`0x280`
  - `.text` / `.data` / 其它 PE section 与作者版 **0 字节差异**
- 当时剩余差异只在 `FFS` 外壳：旧版本地打包会额外带上一个 `DXE_DEPEX` section

### 3.3 关于 `DXE_DEPEX` 的当前有效结论
- **不要再写“所有版本的最终 FFS 都必须带 `DXE_DEPEX`”**
- 当前项目已统一调整为：`ReBarDxe/package_rebardxe.py` 与 `ReBarDxe0.3/buildffs.py` 默认都按 `PE32 + UI` 打包，**不再写入 `DXE_DEPEX`**
- 这个默认策略与前开源作者历史可用 `v0.3` 的最终 `FFS` 形式保持一致
- EDK2 构建过程中仍可能生成 `.depex` 中间文件，但当前项目默认打包阶段**不再消费它**
- 对 `ReBarDxe0.3` 来说，只要：
  - 先用 `MSVC 14.39` 构建出正确的 `EFI`
  - 再以 `PE32 + UI` 和固定 FFS GUID `90d10790-bbfa-404b-873b-5bdb3ada3c56` 重新打包
  - 就能得到和作者样本 **SHA256 完全一致** 的 FFS

### 3.4 GUID 相关结论
- `ReBarDxe.inf` / `ReBarDxe0.3/ReBarDxe.inf` 中的 `FILE_GUID` 仍是：`06a0b4db-3f73-4cbb-81fc-dabf6ea720c1`
- 当前 BIOS 集成验证仍以固定 FFS GUID 为准：`90d10790-bbfa-404b-873b-5bdb3ada3c56`
- **不要把最终 FFS GUID 改成 `06A0...`**

## 4. 前提条件
当前环境默认已经满足：
- `edk2` 已完成 submodule 初始化
- `BaseTools` 已可用
- 已安装 Python 模块：`pefile`
- 已安装 NASM
- 使用 VS2022 Build Tools，但 EDK2 工具链标签仍使用 `VS2019`

如果只是缺 `pefile`，可执行：

```bat
py -3 -m pip install pefile
```

## 5. 当前推荐命令
推荐在 **x86 Native Tools Command Prompt for VS 2022** 或等效开发者命令行里执行。

如果是从 **PowerShell**、VSCode 任务、或 Agent 自动化进程里触发构建，当前机器上最稳妥的做法是：
- 先把 `VsDevCmd.bat` 导出的环境变量导入到当前 PowerShell 进程
- 再设置 `VS2019_PREFIX` / `NASM_PREFIX`
- 最后再 `cmd /c "call edksetup.bat && ..."`

不要假设 `cmd /c "set ... && call edksetup.bat && ..."` 这一类串联写法在所有宿主环境里都能稳定生效。

先进入 `edk2` 根目录：

```bat
cd /d D:\project\edk2
```

### 5.1 在开发者命令行里设置环境变量
建议使用带引号的 `set "VAR=value"` 形式，避免尾随空格污染路径。

```bat
set "VS2019_PREFIX=C:\PROGRA~2\MICROS~2\2022\BUILDT~1\VC\Tools\MSVC\1439~1.335\"
set "NASM_PREFIX=C:\Program Files\NASM\"
set "TARGET=RELEASE"
set "TARGET_ARCH=X64"
set "TOOL_CHAIN_TAG=VS2019"
```

### 5.2 初始化 EDK2 环境

```bat
call edksetup.bat
```

### 5.3 当前机器上 PowerShell / 自动化最稳妥的做法

```powershell
$vsDevCmd = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat'
$envDump = cmd /c "call `"$vsDevCmd`" -arch=x64 -host_arch=x64 >nul && set"
foreach ($line in $envDump) {
  if ($line -match '^(.*?)=(.*)$') {
    [System.Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process')
  }
}
$env:VS2019_PREFIX = 'C:\PROGRA~2\MICROS~2\2022\BUILDT~1\VC\Tools\MSVC\1439~1.335\'
$env:NASM_PREFIX = 'C:\Program Files\NASM\'
$env:TARGET = 'RELEASE'
$env:TARGET_ARCH = 'X64'
$env:TOOL_CHAIN_TAG = 'VS2019'
cmd /c "cd /d D:\project\edk2 && call edksetup.bat && py -3 NvStrapsReBar\ReBarDxe0.3\buildffs.py RELEASE"
```

上面这种写法已经在当前机器上验证可用。关键点有两个：
- 先导入 `VsDevCmd`，否则可能缺标准头/UCRT 相关环境
- `VS2019_PREFIX` 当前用短路径更稳，避免 EDK2 构建链在带空格路径上踩坑

### 5.4 一键跑完整流程
主线 `ReBarDxe/`：

```bat
py -3 NvStrapsReBar\ReBarDxe\buildffs.py RELEASE
```

作者兼容的 `ReBarDxe0.3/`：

```bat
py -3 NvStrapsReBar\ReBarDxe0.3\buildffs.py RELEASE
```

### 5.5 分步骤执行（仅主线 `ReBarDxe/`）
只构建：

```bat
py -3 NvStrapsReBar\ReBarDxe\build_rebardxe.py RELEASE
```

只打包：

```bat
py -3 NvStrapsReBar\ReBarDxe\package_rebardxe.py RELEASE
```

## 6. 一次复制粘贴版
如果只是想在当前机器上快速复现 `ReBarDxe0.3`，直接按下面顺序执行：

```bat
cd /d D:\project\edk2
set "VS2019_PREFIX=C:\PROGRA~2\MICROS~2\2022\BUILDT~1\VC\Tools\MSVC\1439~1.335\"
set "NASM_PREFIX=C:\Program Files\NASM\"
set "TARGET=RELEASE"
set "TARGET_ARCH=X64"
set "TOOL_CHAIN_TAG=VS2019"
call edksetup.bat
py -3 NvStrapsReBar\ReBarDxe0.3\buildffs.py RELEASE
```

## 7. 手工打包排障版（仅在需要时使用）
### 7.1 主线 `ReBarDxe/` 的当前默认打包
如果要单独检查 `GenSec/GenFfs` 阶段，可使用下面这套手工命令。

```bat
cd /d D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64
del /f /q pe32.sec name.sec NvStrapsReBar.ffs 2>nul
D:\project\edk2\BaseTools\Bin\Win32\GenSec.exe -o pe32.sec NvStrapsReBar.efi -S EFI_SECTION_PE32
D:\project\edk2\BaseTools\Bin\Win32\GenSec.exe -o name.sec -S EFI_SECTION_USER_INTERFACE -n NvStrapsReBar
D:\project\edk2\BaseTools\Bin\Win32\GenFfs.exe -g 90d10790-bbfa-404b-873b-5bdb3ada3c56 -o NvStrapsReBar.ffs -i pe32.sec -i name.sec -t EFI_FV_FILETYPE_DRIVER --checksum
dir NvStrapsReBar.ffs
```

### 7.2 `ReBarDxe0.3` 当前默认打包（作者兼容）
这次本地已验证：若目标是复现作者可用 `v0.3`，最终打包应为 `PE32 + UI`，**不要带 `DXE_DEPEX`**；当前脚本默认就是这个策略。

```bat
cd /d D:\project\edk2\Build\NvStrapsReBar03\RELEASE_VS2019\X64
del /f /q pe32.sec name.sec NvStrapsReBar.ffs 2>nul
D:\project\edk2\BaseTools\Bin\Win32\GenSec.exe -o pe32.sec NvStrapsReBar.efi -S EFI_SECTION_PE32
D:\project\edk2\BaseTools\Bin\Win32\GenSec.exe -o name.sec -S EFI_SECTION_USER_INTERFACE -n NvStrapsReBar
D:\project\edk2\BaseTools\Bin\Win32\GenFfs.exe -g 90d10790-bbfa-404b-873b-5bdb3ada3c56 -o NvStrapsReBar.ffs -i pe32.sec -i name.sec -t EFI_FV_FILETYPE_DRIVER --checksum
dir NvStrapsReBar.ffs
```

当前机器上，`ReBarDxe0.3` 采用上述默认打包后，已验证可与作者的 `NvStrapsReBar_v03.ffs` 达到 **相同 SHA256**。

## 8. 预期产物位置
主线 `ReBarDxe/`：
- `D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.efi`
- `D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.ffs`

作者兼容的 `ReBarDxe0.3/`：
- `D:\project\edk2\Build\NvStrapsReBar03\RELEASE_VS2019\X64\NvStrapsReBar.efi`
- `D:\project\edk2\Build\NvStrapsReBar03\RELEASE_VS2019\X64\NvStrapsReBar.ffs`

## 9. 常见问题
### 9.1 提示找不到 `nasm`
先确认：

```bat
set "NASM_PREFIX=C:\Program Files\NASM\"
```

并确认该目录下确实存在 `nasm.exe`。

### 9.2 提示找不到 `build` / `GenSec` / `GenFfs`
通常先回到 `D:\project\edk2`，然后重新执行：

```bat
call edksetup.bat
```

### 9.3 VS2022 已安装，但 EDK2 仍要求 `VS2019`
这是 EDK2 的工具链标签约定，不代表必须安装 VS2019 IDE。当前本机稳定值是：

```bat
set "VS2019_PREFIX=C:\PROGRA~2\MICROS~2\2022\BUILDT~1\VC\Tools\MSVC\1439~1.335\"
```

如果这个变量没有真正传入 `build` 进程，常见现象是：
- EDK2 日志里调用的是相对路径 `bin\Hostx86\x86\nmake.exe`
- 而不是带绝对路径的 MSVC 工具链命令
- 构建会在很早阶段失败

### 9.4 在 PowerShell / 自动化里明明 set 了变量，但仍提示缺环境
如果遇到下面这种组合现象：
- `NASM_PREFIX environment variable is not set`
- `build.py` 仍在调用 `bin\Hostx86\x86\nmake.exe`
- 或编译阶段提示缺 `stdbool.h` / `stdint.h` / UCRT 头文件

优先检查是否是：
- 变量只在命令字符串里“看起来被设置了”，但实际上没有传入真正执行 `build` 的进程
- 当前 shell 根本没有加载 `VsDevCmd.bat`

当前机器上更稳妥的经验是：
- 先导入 `VsDevCmd` 到当前 PowerShell 进程
- 再设置 `$env:VS2019_PREFIX` / `$env:NASM_PREFIX`
- 最后再 `cmd /c "call edksetup.bat && ..."`

### 9.5 刷入 BIOS 后仍显示 `0x...0A Dxe Driver Not Loaded`
不要再机械地只检查“是不是漏了 depex”。当前项目默认策略就是**不打 `DXE_DEPEX`**，应优先检查：
- 主线 `ReBarDxe/` 与 `ReBarDxe0.3/`：
  - FFS GUID 是否仍是 `90d10790-bbfa-404b-873b-5bdb3ada3c56`
  - 最终 FFS 是否按 `PE32 + UI` 打包
- 如果目标是作者兼容的 `ReBarDxe0.3`：
  - 是否已使用 `MSVC/Linker 14.39`

### 9.6 命令明明对，但脚本里路径出现奇怪空格
优先检查是否用了这种容易踩坑的写法：
- `set VAR=value && ...`

更稳妥的是始终使用：
- `set "VAR=value"`

## 10. 当前结论
当前这台机器上的本地有效流程已经更新为：
- `ReBarDxe/` 主线仍可用 `build_rebardxe.py + package_rebardxe.py + buildffs.py`
- `ReBarDxe/` 与 `ReBarDxe0.3/` 现在都默认按 `PE32 + UI` 打包，不带 `DXE_DEPEX`
- `ReBarDxe0.3/` 的作者兼容复现必须对齐到 `MSVC 14.39`

本文只保留当前有效版本，不记录历史试错过程。
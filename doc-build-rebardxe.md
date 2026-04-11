## 从源码到 FFS 的最终可复现构建命令

## 1. 文档目的
本文只记录当前这台机器上已经实际验证通过的 `ReBarDxe -> NvStrapsReBar.ffs` 构建方式，目标是后续在同一环境中可以直接照抄复现。

## 2. 当前已验证环境
- `edk2` 根目录：`D:\project\edk2`
- 本仓库目录：`D:\project\edk2\NvStrapsReBar`
- Python：`C:\Users\sunny\AppData\Local\Programs\Python\Python311\python.exe`
- Python 版本：`3.11.4`
- `pefile` 版本：`2024.8.26`
- EDK2 BaseTools：`D:\project\edk2\BaseTools\Bin\Win32`
- VS 工具链目录：`D:\VisualStudio\2022\VC\Tools\MSVC\14.36.32532\`
- NASM 目录：`C:\Program Files\NASM\`

## 3. 前提条件
以下条件在当前环境中已经满足：
- `edk2` 已完成 submodule 初始化
- `BaseTools` 已可用
- 已安装 Python 模块：`pefile`
- 已安装 NASM，且可通过 `NASM_PREFIX` 指向 `C:\Program Files\NASM\`
- 使用 VS2022，但 EDK2 构建标签仍使用 `VS2019`

如果后续新环境缺依赖，可先执行：

```bat
py -3 -m pip install pefile
```

## 4. 推荐复现方式
推荐在 **x86 Native Tools Command Prompt for VS 2022** 或等效的 VS 开发者命令行中执行。

先进入 `edk2` 根目录：

```bat
cd /d D:\project\edk2
```

然后按下面顺序执行。

### 4.1 设置当前环境变量

```bat
set VS2019_PREFIX=D:\VisualStudio\2022\VC\Tools\MSVC\14.36.32532\
set NASM_PREFIX=C:\Program Files\NASM\
```

说明：
- `VS2019_PREFIX` 是为了让 EDK2 的 `VS2019` 工具链标签实际落到本机 VS2022 的 MSVC 目录
- `NASM_PREFIX` 是为了避免当前 shell 没有自动继承 NASM 到 `PATH` 时构建失败

### 4.2 初始化 EDK2 环境

```bat
call edksetup.bat
```

### 4.3 编译 DXE，生成 EFI

```bat
build -a X64 -b RELEASE -t VS2019 --platform=NvStrapsReBar/ReBarDxe/ReBar.dsc
```

成功后应生成：
- `D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.efi`

### 4.4 给 EFI 补上 NX_COMPAT 标志

```bat
py -3 -c "from pefile import PE; import os; p=r'D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.efi'; pe=PE(p); pe.OPTIONAL_HEADER.DllCharacteristics |= (1<<8); pe.merge_modified_section_data(); os.remove(p); pe.write(p)"
```

### 4.5 打包生成 FFS

```bat
cd /d D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64
del /f /q pe32.sec name.sec NvStrapsReBar.ffs 2>nul
D:\project\edk2\BaseTools\Bin\Win32\GenSec.exe -o pe32.sec NvStrapsReBar.efi -S EFI_SECTION_PE32
D:\project\edk2\BaseTools\Bin\Win32\GenSec.exe -o name.sec -S EFI_SECTION_USER_INTERFACE -n NvStrapsReBar
D:\project\edk2\BaseTools\Bin\Win32\GenFfs.exe -g 90d10790-bbfa-404b-873b-5bdb3ada3c56 -o NvStrapsReBar.ffs -i pe32.sec -i name.sec -t EFI_FV_FILETYPE_DRIVER --checksum
dir NvStrapsReBar.ffs
```

最终产物：
- `D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.ffs`

## 5. 一次执行版命令清单
如果你只想按顺序复制粘贴，下面这组就是当前环境下最稳的最终命令：

```bat
cd /d D:\project\edk2
set VS2019_PREFIX=D:\VisualStudio\2022\VC\Tools\MSVC\14.36.32532\
set NASM_PREFIX=C:\Program Files\NASM\
call edksetup.bat
build -a X64 -b RELEASE -t VS2019 --platform=NvStrapsReBar/ReBarDxe/ReBar.dsc
py -3 -c "from pefile import PE; import os; p=r'D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.efi'; pe=PE(p); pe.OPTIONAL_HEADER.DllCharacteristics |= (1<<8); pe.merge_modified_section_data(); os.remove(p); pe.write(p)"
cd /d D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64
del /f /q pe32.sec name.sec NvStrapsReBar.ffs 2>nul
D:\project\edk2\BaseTools\Bin\Win32\GenSec.exe -o pe32.sec NvStrapsReBar.efi -S EFI_SECTION_PE32
D:\project\edk2\BaseTools\Bin\Win32\GenSec.exe -o name.sec -S EFI_SECTION_USER_INTERFACE -n NvStrapsReBar
D:\project\edk2\BaseTools\Bin\Win32\GenFfs.exe -g 90d10790-bbfa-404b-873b-5bdb3ada3c56 -o NvStrapsReBar.ffs -i pe32.sec -i name.sec -t EFI_FV_FILETYPE_DRIVER --checksum
dir NvStrapsReBar.ffs
```

## 6. 可选：继续使用 buildffs.py
如果你想继续用仓库自带脚本，也可以，但要注意执行目录必须是 `ReBarDxe/`，否则脚本内部的 `os.chdir("../..")` 会跳错位置。

命令如下：

```bat
cd /d D:\project\edk2
set VS2019_PREFIX=D:\VisualStudio\2022\VC\Tools\MSVC\14.36.32532\
set NASM_PREFIX=C:\Program Files\NASM\
call edksetup.bat
cd /d D:\project\edk2\NvStrapsReBar\ReBarDxe
py -3 buildffs.py RELEASE
```

但从“可控、可排障、可复现”的角度，仍更推荐第 4 节的显式分步命令。

## 7. 常见问题
### 7.1 提示找不到 `nasm`
即使系统 PATH 没刷进当前 shell，只要：

```bat
set NASM_PREFIX=C:\Program Files\NASM\
```

通常就能继续构建。

### 7.2 提示找不到 `build` / `GenSec` / `GenFfs`
先确认当前在 `D:\project\edk2`，然后重新执行：

```bat
call edksetup.bat
```

### 7.3 VS2022 已安装，但 EDK2 仍要求 `VS2019`
这是 EDK2 工具链标签问题，不代表必须安装 VS2019。当前环境可直接使用：

```bat
set VS2019_PREFIX=D:\VisualStudio\2022\VC\Tools\MSVC\14.36.32532\
```

### 7.4 `buildffs.py` 直接运行后路径不对
脚本默认假设仓库位于 `edk2` 根目录下的 `NvStrapsReBar/`，并且应当从 `ReBarDxe/` 目录启动。

## 8. 当前已验证的最终产物位置
- `D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.efi`
- `D:\project\edk2\Build\NvStrapsReBar\RELEASE_VS2019\X64\NvStrapsReBar.ffs`

本文只保留当前这套有效命令，不记录历史尝试过程。
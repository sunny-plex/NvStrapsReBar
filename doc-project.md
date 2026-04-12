## 项目概览

`NvStrapsReBar` 是一个“UEFI DXE 驱动 + Windows 配置工具 + BIOS 补丁集”的组合项目，目标是在较老主板/芯片组上为 **NVIDIA Turing GPU（GTX 1600 / RTX 2000）**启用或测试 **Resizable BAR**。

项目的核心思路：
- Windows 侧工具 `NvStrapsReBar.exe` 把目标配置写入 EFI 变量 `NvStrapsReBar`。
- UEFI 侧驱动 `NvStrapsReBar.ffs` 在 DXE 阶段读取配置，拦截/配合 PCI 资源分配流程，修改 GPU straps 和/或 PCI ReBAR 大小。
- 对较老平台，`UEFIPatch/` 提供对主板固件模块的模式补丁，解除桥/MMIO/白名单等限制。

项目没有 Web/API 服务；这里的“接口”主要是：EFI 变量、PCI 配置空间、DXGI/SetupAPI/CfgMgr32、UEFI 协议。

## 核心运行链路

### 1. Windows 配置链路
1. `ReBarState/ReBarState.cc` 启动并要求管理员权限。
2. `DeviceList.ixx` + `NvStrapsDXGI.ixx` 枚举 NVIDIA 显卡、VRAM、PCI 拓扑、上游桥。
3. `ConfigurationWizard.ixx` / `TextWizardMenu.ixx` 构建文本向导，修改 `NvStrapsConfig`。
4. `NvStrapsConfig.ixx` + `ReBarDxe/NvStrapsConfig.c` 序列化配置，`EfiVariable.c` 写入 EFI 变量 `NvStrapsReBar`。
5. 工具也会读取 `NvStrapsReBarStatus`，用于展示 DXE 执行状态和错误位置。

### 2. UEFI DXE 启动链路
1. `ReBarDxe/ReBar.c:rebarInit` 作为入口，读取 `NvStrapsReBar`。
2. 根据配置和 CMOS 清除检测结果，设置 `NvStrapsReBarStatus`，并初始化 S3 resume 脚本记录。
3. DXE 通过 `PciHostBridgeResourceAllocationProtocol` 相关流程枚举设备。
4. `SetupNvStraps.c` 识别目标 GPU/桥，必要时保存桥窗口和 GPU BAR0，临时重映射后写入 NVIDIA vendor-specific straps 寄存器。
5. 如果主板侧也需要 ReBAR 大小干预，则通过 `PciConfig.c` 查找 PCIe ReBAR capability 并设置 BAR 大小；`v0.5` 还在 `GPU_ONLY` 模式下对 `EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL->Pci.Read` 做定向虚拟化，强制 `PciBusDxe` 只看到目标 GPU BAR1 的目标 size mask。
6. 若启用 S3 支持，关键寄存器写入会同步记录到 `EFI_S3_SAVE_STATE_PROTOCOL`，保证睡眠恢复后继续生效。

### 3. BIOS 补丁链路
- `UEFIPatch/patches.txt` 提供面向旧平台的 UEFIPatch 模式补丁：解除 `<4GB`/`<16GB`/`<64GB` BAR 限制、修复 MMIO 空间、放开 NVRAM 白名单等。
- `BdwUSB3.txt` / `HswUSB3.txt` / `IvyUSB3.txt` 额外处理开启 4G Decoding 后 UEFI USB 失效的问题。

## 关键数据结构与状态

### EFI 变量
- `NvStrapsReBar`：主配置变量，定义在 `ReBarDxe/include/NvStrapsConfig.h` / `ReBarDxe/NvStrapsConfig.c`。
- `NvStrapsReBarStatus`：DXE 运行状态与错误信息，定义在 `ReBarDxe/include/StatusVar.h` / `ReBarDxe/StatusVar.c`。

### 共享配置模型
- `NvStraps_GPUSelector`：按 `deviceID / subsystem / bus:dev:fn` 选择 GPU，并指定 `barSizeSelector`。
- `NvStraps_GPUConfig`：记录 GPU 当前 BAR0 MMIO 范围，供 DXE 二次定位和恢复。
- `NvStraps_BridgeConfig`：记录上游桥设备和 `secondary bus`。
- `ConfigPriority`：匹配优先级从全局配置到显式 PCI 位置匹配。

### 关键枚举
- `BarSizeSelector_*`：64M ~ 64G，以及 `Excluded` / `None`。
- `TARGET_PCI_BAR_SIZE_*`：控制主板侧 PCI BAR 目标策略，如 `GPU_ONLY`、`GPU_STRAPS_ONLY`。
- `StatusVar_*` / `EFIError_*`：DXE 成功阶段、失败点、UEFI API 错误来源。

## 仓库文件说明

### 根目录
- `LICENSE`：MIT 许可证。
- `README.md`：面向用户的使用说明、平台限制、刷入/启用 ReBAR 的操作步骤。
- `doc-build-rebardxe.md`：`ReBarDxe -> NvStrapsReBar.ffs` 的详细复现文档，覆盖跨机器需要确认的关键变量、目录位置、脚本入口与排障要点。
- `compile_commands.template.json`：给 clangd/IDE 用的编译数据库模板，覆盖 `ReBarDxe` 主要源文件，不是正式构建入口。
- `rebar.png`：项目相关示意/截图资源，主要供 README 或发布展示使用。
- `doc-project.md`：当前文档，面向 AI/开发者的代码导航索引。

### ReBarDxe/：UEFI DXE 驱动主体
- `ReBarDxe/ReBarDxe.inf`：EDK2 模块清单；声明 DXE driver、入口 `rebarInit`、依赖协议、源文件和编译选项。
- `ReBarDxe/ReBar.dsc`：EDK2 平台构建描述；挂载 `ReBarDxe.inf` 并绑定所需基础库。
- `ReBarDxe/buildffs.py`：总体流程脚本，顺序调用 `build_rebardxe.py` 和 `package_rebardxe.py`，用于一键生成最终 `NvStrapsReBar.ffs`。
- `ReBarDxe/build_rebardxe.py`：构建步骤脚本。负责按 `TARGET/TARGET_ARCH/TOOL_CHAIN_TAG` 调用 EDK2 `build`，必要时还可同步 `Conf/target.txt`。
- `ReBarDxe/package_rebardxe.py`：打包步骤脚本。负责从 `ReBar.dsc` / `ReBarDxe.inf` 读取 `OUTPUT_DIRECTORY`、`BASE_NAME` 等构建信息，给 `EFI` 补 `NX_COMPAT`，并把 `PE32 + UI + DXE_DEPEX` 封装成最终 `FFS`；当前 `GenFfs` 使用已验证可工作的 FFS GUID `90d10790-bbfa-404b-873b-5bdb3ada3c56`。
- `ReBarDxe0.3/buildffs.py`：旧版 `0.3` 排障构建脚本，用于复现历史 `NvStrapsReBar03` 产物；当前已改为命令失败即退出，并在安全补 `NX_COMPAT` 后按 `PE32 + UI` 封装为 `FFS`，用于和作者历史可用样本对齐。
- `ReBarDxe/ReBar.c`：DXE 主控文件。负责入口初始化、读取配置、设置状态、检测 CMOS clear、挂接 PCI 枚举相关流程，并对每个设备调用 `NvStraps_EnumDevice` / `NvStraps_CheckDevice` / `NvStraps_Setup`；当前还包含 `HostBridgeResourceAllocation->PreprocessController` 多实例 hook，以及 `GPU_ONLY` 模式下的 `RootBridgeIo->Pci.Read` 定向虚拟化 hook/notify。
- `ReBarDxe/SetupNvStraps.c`：GPU 处理核心。负责识别目标 NVIDIA/Turing GPU、决定是否需要 straps 改写、根据配置计算 BAR 选择、读写 NVIDIA vendor-specific 寄存器、确认生效并可联动主板侧 BAR 大小策略。
- `ReBarDxe/PciConfig.c`：PCI 配置空间访问与重映射工具层。负责定位设备、查找扩展 capability、读 BAR0、设置 ReBAR size、保存/恢复桥窗口和设备 BAR，供 `ReBar.c` 与 `SetupNvStraps.c` 调用。
- `ReBarDxe/S3ResumeScript.c`：S3 恢复脚本封装。负责定位 `EFI_S3_SAVE_STATE_PROTOCOL`，把关键的 PCI/MMIO 改写记录到恢复脚本，避免睡眠恢复后配置丢失。
- `ReBarDxe/DeviceRegistry.c`：目标 GPU 注册表。维护支持的 Turing `deviceID` 清单，以及默认/允许的 BAR size selector 范围。
- `ReBarDxe/EfiVariable.c`：EFI 变量跨平台读写实现。UEFI 下调用 Runtime Services，Windows 下走固件变量 API；也提供字节序列打包/解包所需底层支持。
- `ReBarDxe/NvStrapsConfig.c`：共享配置持久化实现。负责 `NvStrapsReBar` 的清空、加载、校验、序列化、保存、查询和缓存。
- `ReBarDxe/StatusVar.c`：共享状态变量实现。负责把状态值、设备状态、EFI 错误位置编码到 `NvStrapsReBarStatus`，Windows 侧也通过同一文件读取。

### ReBarDxe/include/：DXE 与 Windows 共享头
- `ReBarDxe/include/ReBar.h`：DXE 全局状态声明，导出 `reBarImageHandle` 和当前 `config` 指针。
- `ReBarDxe/include/SetupNvStraps.h`：声明 `NvStraps_EnumDevice`、`NvStraps_CheckDevice`、`NvStraps_Setup` 以及 BAR size mask 调整接口。
- `ReBarDxe/include/PciConfig.h`：声明 PCI 地址打包/解包、设备查找、ReBAR capability 搜索、桥/BAR 保存恢复等底层接口。
- `ReBarDxe/include/S3ResumeScript.h`：声明 S3 脚本初始化与 PCI/MMIO 写入记录接口。
- `ReBarDxe/include/DeviceRegistry.h`：声明 `isTuringGPU`、`lookupBarSizeInRegistry` 和 `BarSizeSelector` 枚举。
- `ReBarDxe/include/EfiVariable.h`：定义 EFI 变量读写接口，以及 `BYTE/WORD/DWORD/QWORD` 的 pack/unpack 辅助函数。
- `ReBarDxe/include/NvStrapsConfig.h`：全项目最关键的数据模型头。定义配置结构、序列化大小、匹配优先级、全局/局部配置查询与修改接口；Windows 和 UEFI 都依赖它。
- `ReBarDxe/include/StatusVar.h`：定义状态码、EFI 错误位置枚举，以及 DXE/Windows 双端访问接口。
- `ReBarDxe/include/LocalAppConfig.h`：平台适配层。统一 `UEFI_SOURCE` / `WINDOWS_SOURCE` 下的基本类型、错误码和位宽常量。
- `ReBarDxe/include/pciRegs.h`：大量 PCI/PCIe 标准寄存器和 capability 常量，供底层访问逻辑复用；基本是常量定义仓库。

### ReBarState/：Windows 配置工具
- `ReBarState/CMakeLists.txt`：Windows 工具主构建文件；把共享 C 源和本目录的 C++23 模块一起编译为 `NvStrapsReBar.exe`，并按平台链接 `DXGI`、`SetupAPI`、`CfgMgr32`。
- `ReBarState/ReBarState.cc`：程序入口。负责管理员权限要求、启动向导、读取当前状态并展示。
- `ReBarState/ConfigurationWizard.ixx`：业务向导核心。组织“全局启用/关闭、按 GPU 配置、PCI BAR 策略、S3 跳过、保存/重置”等菜单动作，并在保存前把当前硬件拓扑写入 `NvStrapsConfig`。
- `ReBarState/TextWizardMenu.ixx`：文本菜单控制器。负责菜单项、快捷键、页面跳转、动作分发。
- `ReBarState/TextWizardPage.ixx`：文本页面/消息展示基础设施，供向导页面复用。
- `ReBarState/DeviceList.ixx`：设备枚举核心。综合 DXGI、SetupAPI、CfgMgr32 构建 GPU 列表，解析 PCI 位置、上游桥和适配器信息，是“当前机器有什么 GPU/桥”的主要来源。
- `ReBarState/NvStrapsDXGI.ixx`：DXGI 封装。负责读取显卡描述、LUID、专用显存大小等图形侧信息。
- `ReBarState/NvStrapsWinAPI.ixx`：Windows API import/封装模块，统一提供本项目用到的 Win32/固件变量接口。
- `ReBarState/WinApiError.ixx`：Win32 错误到 `std::system_error` 的包装和格式化。
- `ReBarState/ConfigManagerError.ixx`：CfgMgr32/ConfigManager 错误包装，供设备树遍历时抛出或展示。
- `ReBarState/LocalAppConfig.ixx`：把共享头 `LocalAppConfig.h` 适配成 C++ module 入口。
- `ReBarState/StatusVar.ixx`：Windows 侧状态变量读取与解释层，把 `NvStrapsReBarStatus` 转换为可展示文本。
- `ReBarState/DeviceRegistry.ixx`：把共享 `DeviceRegistry` 能力导出为 C++ module，供向导判断支持卡型和默认 BAR 范围。
- `ReBarState/NvStrapsConfig.ixx`：Windows 侧配置访问门面。负责获取/缓存 `NvStrapsConfig`、保存 EFI 变量、格式化打印当前配置。
- `ReBarState/NvStrapsConfig.hh`：`NvStrapsConfig` 的 C++ 成员方法实现文件，补充 `setGPUSelector`、`setBarSizeMaskOverride`、`clearGPUSelector` 等更适合向导调用的操作。
- `ReBarState/compile_commands.template.json`：面向 IDE/clangd 的 Windows 端编译数据库模板，展示模块编译和共享 C 文件的编译命令。
- `ReBarState/cxx_std_lib.hh`：为 Clang C++23 modules 构造的标准库聚合头。
- `ReBarState/cxx_std_lib.modulemap`：把 `cxx_std_lib.hh` 暴露为 `module std` 的 modulemap。

### ReBarState/cmake/：CMake 辅助模块
- `ReBarState/cmake/LocalModulePath.cmake`：把本地 `cmake/` 加入 `CMAKE_MODULE_PATH`。
- `ReBarState/cmake/CxxStdModule.cmake`：为 Clang/MSVC 配置 C++23 标准库模块支持；Clang 下生成 `cxx_std_lib.pcm`，MSVC 下定位 `std.ixx`。

### ReBarState/test/：测试骨架
- `ReBarState/test/CMakeLists.txt`：启用 CTest，复用共享源文件与 Windows 模块，构建测试驱动程序 `TestNvStrapsReBar`。
- `ReBarState/test/TestNvStrapsConfig.cc`：当前仅是占位测试，返回成功，用于后续扩展配置相关测试。
- `ReBarState/test/TestNvStrapsReBar.cc`：**不是仓库中的手写文件**；由 `create_test_sourcelist(...)` 在 CMake 配置阶段生成，作为测试入口调度器。

### UEFIPatch/：主板固件模式补丁
- `UEFIPatch/patches.txt`：主补丁集合。覆盖 `PciHostBridge`、`PciBus`、`NvramSmiDxe`、`Runtime` 等常见固件模块，解决 MMIO 限制、BAR 上限、64-bit BAR 降级、NVRAM 白名单等问题。
- `UEFIPatch/IvyUSB3.txt`：Ivy Bridge/7 系列平台的 USB3/XHCI 补丁，避免 4G Decoding 后 UEFI USB 异常。
- `UEFIPatch/HswUSB3.txt`：Haswell/8 系列平台的 USB3/XHCI 补丁。
- `UEFIPatch/BdwUSB3.txt`：Broadwell/9 系列平台的 USB3/XHCI 补丁。

### tools/
- `tools/uuidconv.py`：把标准 UUID 字符串转换成 C 语言 `GUID` 结构初始化字面量，便于写 UEFI/EDK2 源码。

## 模块依赖关系

- **配置模型中心**：`ReBarDxe/include/NvStrapsConfig.h` + `ReBarDxe/NvStrapsConfig.c`
- **状态模型中心**：`ReBarDxe/include/StatusVar.h` + `ReBarDxe/StatusVar.c`
- **UEFI 执行核心**：`ReBarDxe/ReBar.c` → `SetupNvStraps.c` / `PciConfig.c` / `S3ResumeScript.c`
- **Windows 业务核心**：`ReBarState/ReBarState.cc` → `ConfigurationWizard.ixx` → `DeviceList.ixx` / `NvStrapsConfig.ixx` / `StatusVar.ixx`
- **设备支持判定**：`DeviceRegistry.c/.h/.ixx`

## AI 检索建议

如果后续要继续让 AI 修改这个项目，建议按下面路径缩小检索范围：

- **问“DXE 启动时做了什么”**：先看 `ReBarDxe/ReBar.c`
- **问“怎么改 NVIDIA straps / BAR”**：先看 `ReBarDxe/SetupNvStraps.c`
- **问“PCI capability / BAR 保存恢复 / 桥窗口”**：先看 `ReBarDxe/PciConfig.c`
- **问“配置变量格式是什么”**：先看 `ReBarDxe/include/NvStrapsConfig.h`，再看 `ReBarDxe/NvStrapsConfig.c`
- **问“Windows 如何找到 GPU 与桥”**：先看 `ReBarState/DeviceList.ixx`，再看 `NvStrapsDXGI.ixx`
- **问“菜单操作如何映射到配置”**：先看 `ReBarState/ConfigurationWizard.ixx` 与 `NvStrapsConfig.hh`
- **问“状态码含义”**：先看 `ReBarDxe/include/StatusVar.h`，再看 `ReBarState/StatusVar.ixx`
- **问“支持哪些 GPU”**：先看 `ReBarDxe/DeviceRegistry.c` 与 `ReBarDxe/include/DeviceRegistry.h`
- **问“如何构建 FFS / Windows EXE”**：先看 `ReBarDxe/buildffs.py`、`ReBarDxe/build_rebardxe.py`、`ReBarDxe/package_rebardxe.py`、`ReBarDxe/ReBarDxe.inf`、`ReBarDxe/ReBar.dsc`、`ReBarState/CMakeLists.txt`
- **问“旧主板还要打哪些 BIOS 补丁”**：先看 `UEFIPatch/patches.txt`

## 维护建议

- 以后如果新增模块或调整业务流程，优先更新本文件的“仓库文件说明”“模块依赖关系”“AI 检索建议”。
- 本文只保留当前项目结构和当前职责划分，不记录历史变更过程。
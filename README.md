# canTest — USBCAN-II 原始 CAN 报文接收 Demo

最小化 **Qt 6 / QWidget / qmake（.pro）/ MSVC 2022 64 位** 测试工程，只验证 USBCAN-II 是否能打开并收到原始 CAN 报文；**不做 BMS 协议解析，也不发送 CAN 报文**。

## 界面与参数

- 设备：0 / 1 / 2（默认 0）
- 通道：CAN 1 / CAN 2（默认 CAN 1；驱动索引分别为 0 / 1）
- 波特率：250 / 500 kbps（默认 250）
- 连接 / 断开、清空显示、已接收帧数
- 每条报文显示接收时间、标准/扩展帧、CAN ID、DLC、**原始十六进制 DATA**
- QPlainTextEdit 最多保留最后 5000 行，防止长时间运行时文本无限增长。

示例显示格式（仅示意）：

```text
14:23:01.123  EXT  0x02018100  DLC=8  DATA: 18 0C 02 FB 3A 00 00 01
```

## 编译

在 Qt Creator 中打开 `canTest.pro`，选 **Desktop Qt 6.7.3 MSVC2022 64bit**，运行 qmake，然后构建。生成的可执行文件在构建目录的 `output/canTest.exe`。

> 只有 Windows 版本可加载厂商 `ControlCAN.dll`。源码使用 `QLibrary` 动态解析 `VCI_*` API，无需链接 `ControlCAN.lib`。

## 安装 ControlCAN.dll / 驱动

从 **与你所使用的 USBCAN-II 硬件相匹配的厂商 x64 开发库**中复制 `ControlCAN.dll` 到最终 `canTest.exe` 同目录。如果厂商包还有配套 `kerneldlls/` 等文件，也要完整复制到 EXE 同目录，保持原始相对路径。

也可以把 DLL 放到本工程的 `libs/ControlCAN.dll`，重新运行 qmake 后编译会自动复制它到 `output/`。**不要混用不同厂商/不同版本的 DLL 和 backend。** DLL 和 USB 设备驱动是两个不同的东西，设备驱动仍需单独安装。

先用厂家 CAN 测试软件确认设备能正常识别、通道和波特率可用，再使用本 Demo 连接。测试 BMS 数据时应采用与 BMS 实际一致的波特率（此前 TKB 协议默认 250 kbps）。

## 排错

- `Cannot load library ... ControlCAN.dll`：先检查 EXE 同目录 DLL 是否存在、位数是否匹配，以及 VC++ 运行库、依赖 DLL。Windows 的并行配置错误可用 `sxstrace` 分析。
- `VCI_OpenDevice 失败`：检查驱动、USB 连接、供电、设备号 0/1/2，以及 `ControlCAN.dll` 是否属于正确的设备系列。
- 连接成功但无 DATA：检查 CAN_H/CAN_L、总线两端终端电阻、BMS 是否正在发送、250/500 kbps 是否一致，以及 CAN1/CAN2 是否选对。

本工程还没有在用户的 Windows 实物 USBCAN-II 上测试，实际连接结果以设备测试为准。

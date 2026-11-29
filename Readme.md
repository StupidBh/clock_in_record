# AttendanceApp

AttendanceApp 是 Windows x64 桌面考勤工具。在月历上记录每天的到达与离开时间，即可查看当月加班、标准工时缺口和餐补次数。记录和设置保存在本机，再次启动程序会激活已有窗口。

## 记录考勤与查看月报

1. 在全局设置中填写默认上下班时间、午休、晚休和餐补起算时间。新记录保存当时的作息，之后修改默认值，已有记录仍按各自保存的时间计算。
2. 在月历中选择日期，填写到达和离开时间，查看扣除休息后的实际工时并保存。周六和周日可以勾选“当日工时全部计为加班”，默认关闭。“计入加班目标统计”单独决定该日是否计入目标天数。已有记录可重新编辑，也可通过日历右键菜单删除。
3. 切换月份查看月报。日均加班目标、加班抵扣缺口和餐补统计采用当前设置，调整后也会影响历史月报的合计。遇到无法读取的记录，月报列出日期以供查看，合计只包含可读记录。若本机数据由更高版本写入，启动时会提示使用新版程序。
4. 点击“月度统计”旁的“导出 CSV”并选择保存位置。文件采用带 BOM 的 UTF-8 编码，时长以分钟表示。每日明细保留抵扣前的加班与缺口，月度汇总与界面一致，损坏日期在明细中附有说明。

## 构建与安装

已验证的环境为 Windows x64、Visual Studio 2026（MSVC 19.50 或更高版本，C++23）、CMake 4.3 或更高版本，以及与编译器兼容的 **Qt 6.11.1**（Core、Widgets、Network）。

在 PowerShell 中将环境变量 `Qt6_DIR` 设置为本机 Qt 安装目录下的 `lib/cmake/Qt6`，从仓库根目录构建并启动 Debug 版。使用 CLion 时，在 CMake Profile 中选择相同的 x64 工具链并指定 `Qt6_DIR`。

```powershell
cmake -S . -B build/windows-x64 -G "Visual Studio 18 2026" -A x64 "-DQt6_DIR=$env:Qt6_DIR"
cmake --build build/windows-x64 --config Debug
.\build\windows-x64\bin\Debug\AttendanceApp.exe
```

复用该构建目录生成 Release 安装包，安装后的程序位于 `build/package/bin/AttendanceApp.exe`。

```powershell
cmake --build build/windows-x64 --config Release
cmake --install build/windows-x64 --config Release --prefix "$PWD/build/package"
```

## 开发文档

- 查找构建目标、源码职责和工时计算规则，见 [Core 模块说明](Core/Readme.md)。
- 查找回归用例、运行单项或全部 CTest，见[测试索引](tests/Readme.md)。
- 修改、验证和提交代码时，见[开发规范](AGENTS.md)。

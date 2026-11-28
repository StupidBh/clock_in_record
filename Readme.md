# AttendanceApp

AttendanceApp 是一款 Windows x64 桌面考勤工具，用月历记录每日到达和离开时间，按月汇总工时缺口、加班和餐补次数。考勤数据保存在本机。

## 语言与依赖

项目使用 **C++23** 和 **CMake 4.3 或更高版本**，依赖 **Qt 6.11.1** 的三个模块。

| 依赖库 | 用途 |
| --- | --- |
| Qt Core | 处理日期与时间，通过 `QSettings` 保存设置和记录 |
| Qt Widgets | 构建月历、统计面板和日期编辑对话框 |
| Qt Network | 通过本地进程通信激活已运行的窗口 |

## 主要功能

- 在月历中新增、编辑或删除打卡记录，查看每天的到达和离开时间。
- 按当天作息扣除午休和晚休，计算实际工时、迟到、早退、加班和标准工时缺口。每条记录保存自己的作息，调整默认时间后，历史记录仍按原作息计算。
- 周六和周日可单独勾选“当日工时全部计为加班”，默认关闭。勾选后，扣除休息的实际工时全部算加班，标准工时、缺口、迟到和早退均为零。“计入加班目标统计”独立控制目标天数。启用餐补统计时，离开时间达到该记录的餐补起算时间就计一次餐补。
- 按月查看加班目标差额、日均或总加班时长、标准工时缺口和餐补次数。可设置日均加班目标，并选择是否用加班抵扣工时缺口。
- 月报会列出当月无法读取的记录日期，可点击查看详情。汇总只包含可读记录。
- 在“月度统计”标题旁点击“导出 CSV”，选择保存位置即可导出当前月份。文件使用带 BOM 的 UTF-8 编码，工时以分钟表示。每日明细列出抵扣前的数据，月度汇总按界面当前规则计算，损坏记录以日期和说明单列。
- 遇到由更高版本写入的数据，启动时提示使用新版程序，保护本机记录。

## 实现模块

| 源码目录 | 职责 |
| --- | --- |
| `Core/Application/` | 启动应用并处理单实例激活和主题切换。主窗口协调月份切换、统计刷新和全局设置编辑。 |
| `Core/Attendance/` | `WorkTimeCalculator` 校验作息并计算单日工时。`MonthlyStatisticsCalculator` 生成月度面板与 CSV 共用的月报，包含逐日原始工时、无法读取的日期和按当前规则计算的合计。 |
| `Core/Calendar/` | `CustomCalendarWidget` 在日期格绘制打卡时间和目标统计标记，处理日期选择与右键删除入口。 |
| `Core/Settings/` | `TimeSettingDialog` 编辑单日记录并展示计算结果。`AttendanceSettings` 读写记录和全局设置，迁移旧数据并在活动存储槽损坏时尝试恢复。 |
| `Core/Widgets/` | `CollapsibleGroupBox` 为全局设置和日期作息详情提供展开、收起控件。 |

## 构建与安装

在 CLion 的 CMake Profile 中选择 Visual Studio 2026 的 x64 工具链（MSVC 19.50 或更高版本），并将 `Qt6_DIR` 指向 Qt 安装目录中的 `lib/cmake/Qt6`。使用命令行时，在 PowerShell 中设置同名环境变量，再从项目根目录运行以下命令。

```powershell
cmake -S . -B build/windows-x64 -G "Visual Studio 18 2026" -A x64 "-DQt6_DIR=$env:Qt6_DIR"
cmake --build build/windows-x64 --config Debug
ctest --test-dir build/windows-x64 -C Debug --output-on-failure
cmake --build build/windows-x64 --config Release
cmake --install build/windows-x64 --config Release --prefix "$PWD/build/package"
```

开发版程序位于 `build/windows-x64/bin/Debug/`，安装后的发布程序位于 `build/package/bin/`。

各测试模块的覆盖范围、源码入口和单模块运行命令见[测试模块索引](tests/Readme.md)。

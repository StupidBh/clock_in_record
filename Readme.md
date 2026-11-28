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
- 按月查看加班目标差额、日均或总加班时长、标准工时缺口和餐补次数。可设置日均加班目标，并选择是否用加班抵扣工时缺口。

## 实现模块

| 源码目录 | 职责 |
| --- | --- |
| `Core/Application/` | 启动应用并处理单实例激活和主题切换。主窗口协调月份切换、统计刷新和全局设置编辑。 |
| `Core/Attendance/` | `WorkTimeCalculator` 计算单日工时，`MonthlyStatisticsCalculator` 汇总月度指标，`AttendanceFormatter` 格式化结果。 |
| `Core/Calendar/` | `CustomCalendarWidget` 在日期格绘制打卡时间和目标统计标记，处理日期选择与右键删除入口。 |
| `Core/Settings/` | `TimeSettingDialog` 编辑单日记录并展示计算结果。`AttendanceSettings` 读写记录和全局设置，迁移旧数据并在活动存储槽损坏时尝试恢复。 |
| `Core/Widgets/` | `CollapsibleGroupBox` 为全局设置和日期作息详情提供展开、收起控件。 |

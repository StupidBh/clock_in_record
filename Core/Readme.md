# Core 模块

`Core/` 包含桌面程序、工时计算和本地存储的实现。下表中的目标在 [Core/CMakeLists.txt](CMakeLists.txt) 定义。

| 构建目标 | 职责与依赖 |
| --- | --- |
| `AttendanceApp` | Windows 桌面程序。入口初始化主题、处理单实例激活并检查数据版本，然后打开主窗口。[Main.cpp](Application/src/Main.cpp) |
| `Attendance::Domain` | 静态库。依赖 Qt Core，负责考勤数据类型、工时计算、摘要文本与 CSV。[Attendance/](Attendance/) |
| `Attendance::Core` | 静态库。使用 `Attendance::Domain` 计算工时和月报，使用 Qt Widgets 构建界面、Qt Network 与已有实例通信。 |
| `attendance_resources` | 对象库。将图标等 Qt 资源编入应用以及需要它们的界面测试。[资源清单](../resources/resources.qrc) |

## 从日期编辑到月报

- `AttendanceMainWindow` 协调月份切换、全局设置和月报刷新。`CustomCalendarWidget` 在日期格显示打卡时间和目标统计标记，并提供右键删除入口。[Application/](Application/) · [Calendar/](Calendar/)
- `TimeSettingDialog` 编辑当天记录并预览计算结果。`AttendanceSettings` 通过 `QSettings` 保存全局设置和每条记录的作息快照，负责旧格式迁移，并在活动存储槽损坏时尝试从备用槽恢复。[Settings/](Settings/)
- `CollapsibleGroupBox` 用于展开和收起全局设置与单日作息详情。[Widgets/](Widgets/)
- `WorkTimeCalculator` 计算单日原始工时。`MonthlyStatisticsCalculator` 按月汇总，`AttendanceFormatter` 生成界面文本，`MonthlyCsv` 将同一份月报写成 CSV 明细和合计。[Attendance/src/](Attendance/src/)

## 工时与统计口径

| 指标 | 计算依据 |
| --- | --- |
| 实际工时 | 离开时间必须晚于同日到达时间。从在场时长中扣除与午休、晚休重叠的分钟数。 |
| 加班与缺口 | 按记录保存的上下班时间划分时段。班外实际工作的分钟数计为加班，班内应工作却未出勤的分钟数计为缺口。两者分别扣除对应时段的休息。 |
| 周末全加班 | 周六或周日勾选“当日工时全部计为加班”后，扣除休息的实际工时全部计为加班。标准工时、缺口、迟到和早退均为零。 |
| 月度抵扣 | 先分别累计各日加班和缺口，再按当前设置决定是否抵扣。启用时从两项合计中各减去较小的一项，因此不同日期也可互抵。 |
| 加班目标 | 有效且勾选“计入加班目标统计”的记录计入目标天数，其他可读记录的加班仍计入合计。日均加班为月度加班除以目标天数，零天时无日均值。目标差额为月度加班减去当前日均目标乘以目标天数。 |
| 餐补 | 当前启用餐补统计时，有效出勤记录的离开时间达到该记录保存的餐补起算时间即计一次，与是否计入加班目标无关。 |

各规则对应的回归用例见[测试索引](../tests/Readme.md)。

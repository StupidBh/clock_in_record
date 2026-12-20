# Core 模块

[构建目标](CMakeLists.txt)按依赖划分。下面的箭头表示“左侧链接右侧”，不是数据流向。

```text
AttendanceApp ─┬─ Attendance::Core ─┬─ Attendance::Storage ── Attendance::Domain ── Qt6::Core
               │                    └─ Qt6::Widgets、Qt6::Network
               └─ attendance_resources ── Qt6::Core
```

- `Attendance::Domain`：[Attendance/](Attendance/) 中的记录模型、工时、统计、格式化与 CSV。只处理传入的数据，不读本机设置或控件。
- `Attendance::Storage`：[Settings/](Settings/) 中的读写、迁移、批量操作、备份和个人计划。通过 Domain 使用 Qt Core，不需要桌面或网络。
- `Attendance::Core`：[Application/](Application/)、[Calendar/](Calendar/)、[Widgets/](Widgets/) 和 `Settings/` 下的两个对话框。Qt Widgets 提供界面，Qt Network 用于本机单实例通信。
- `AttendanceApp`：程序入口与 Windows 图标。`attendance_resources` 将 [Qt 资源](../resources/resources.qrc)编入程序和界面测试。

## 生产调用链

### 启动与全局设置

1. [Main.cpp](Application/src/Main.cpp) 创建 `QApplication`，设置应用标识、Fusion、字体和图标。[Theme](Application/src/Theme.cpp) 根据系统明暗模式设置调色板、样式、状态色和图标，收到模式变更后重新应用。
2. [SingleInstance](Application/src/SingleInstance.cpp) 在当前用户范围内用 `QLockFile` 选主，用 `QLocalSocket` 请求激活。收到确认的进程退出；主实例用 `QLocalServer` 接收请求，调用 `AttendanceMainWindow::raiseAndActivate`。启动失败或存储版本过新时提示并退出，不打开编辑窗口。
3. [AttendanceMainWindow](Application/src/AttendanceMainWindow.cpp) 的 `setupUi` 建立全局设置、工具栏、今日卡片、月历和月报的信号连接，再调用 `reloadAttendance`。主窗口持有当前可见记录、月报、异常结果和最近一次批量操作的撤销信息。
4. [GlobalSettingsDialog](Settings/src/GlobalSettingsDialog.cpp) 加载设置，处理自动修复、显式修复与旧记录迁移。有效编辑发出 `settingsChanged`，主窗口合并同一轮事件里的预览刷新；保存定时器在最后一次修改 300 毫秒后写入。关闭时立即保存有效修改，作息无效则恢复已保存值。写入或迁移失败会反馈到设置入口。

### 打卡与单日编辑

- [TodayAttendancePanel](Widgets/src/TodayAttendancePanel.cpp) 的按钮和托盘共用打卡入口。`punch` 调用 `AttendanceSettings::punchIn`、`resume` 或 `punchOut`，成功后发出 `recordChanged`。`refresh` 读取今天和昨天，按班次所属月份重算预测；每 15 秒复用快照更新时长、倒计时和提醒，换日时触发重新加载。昨天和今天均待下班时优先预测今天，提醒只看今天。提醒开关与备份共用 `remindersEnabled` / `saveReminders`。
- 日期点击、回车、今日卡片、月报日期链接和[备注标签搜索](Widgets/src/RecordSearch.cpp)最终进入 `onDateClicked`。搜索用 `loadAll` 取得可读记录，按日期、关键词和标签筛选，返回选中日期，不写数据。
- [TimeSettingDialog](Settings/src/TimeSettingDialog.cpp) 加载原记录，编辑日期类型、状态、时间、模板和目标选项。[CollapsibleGroupBox](Widgets/src/CollapsibleGroupBox.cpp) 展开作息快照；[DaySegmentsDialog](Widgets/src/DaySegmentsDialog.cpp) 将离岗区间还原为工作段，应用后回填首到、末离、段间空档、部分请假、备注和标签。只有单日窗口确认保存才写入。
- [AttendanceTypes](Attendance/src/AttendanceTypes.cpp) 中的 `AttendanceRecords` 负责新记录默认值、排班、日期类型、时段和记录校验。`AttendanceSettings::overlapsForChanges` 补齐相邻记录，`AttendanceStatistics::shiftOverlaps` 检查在岗交集，[ShiftWarnings](Widgets/src/ShiftWarnings.cpp) 展示提示。打卡和单日编辑确认后调用 `saveRecord`；删除另行确认并调用 `removeRecord`。

### 月历、月报与异常

| 触发点 | 读取与刷新范围 |
|---|---|
| 首次显示、换日、打卡、修改或删除成功 | `reloadAttendance` 刷新今日卡片，再调用 `reloadMonthData`。 |
| [CalendarNavigationBar](Calendar/src/CalendarNavigationBar.cpp) 切月、切年、回到今天 | 保持原日号或取月末。`onMonthChanged` 合并连续切换，在下一轮事件中按最终页读取可见的六周，不改今日预测。 |
| 有效设置变化 | `scheduleMonthlyStatisticsUpdate` 刷新今日卡片并基于可见记录更新统计。个人计划保存或恢复数据后另行重载设置与记录。 |
| 明暗主题或打卡／工时视图切换 | `updateCalendarAppearance` 用已有记录和异常结果重建日期格，不重新读取存储。 |

`reloadMonthData` 通过 `AttendanceSettings::loadRange` 读取可见日期，返回 [RecordRange](Attendance/AttendanceTypes.h)：可读记录和损坏日期分开保存。`updateMonthlyStatistics` 以同一份数据调用 [AttendanceStatistics](Attendance/src/AttendanceStatistics.cpp)：

1. `buildMonthlyReport` 只结算所选月份。`MonthlyReport::days` 中无键表示空白，键存在但值为空表示损坏；其余项保存记录、抵扣前工时和餐补资格。`totals` 保存月度结算结果。[MonthlyStatisticsPanel](Widgets/src/MonthlyStatisticsPanel.cpp) 显示指标、目标进度和未结算日期。
2. `reviewMonth` 按日期汇总问题，单独计数漏卡。只把今天以前无打卡的工作日计为漏卡；损坏、历史待下班、抵扣前缺口、实际工时超过 12 小时、相邻班次重叠分别列出。同一天多种原因只计一个需核对日。[AnomalyDialog](Widgets/src/AnomalyDialog.cpp) 读取当月和首尾相邻日，用同一规则从用户指定的日期检查到月末；修正后重查。
3. 无损坏日期时，`planMonth` 生成月末规划。月报面板只负责展示和发出导航信号，与工具菜单共用规划、异常入口。
4. [CalendarPresentation](Calendar/src/CalendarPresentation.cpp) 的 `buildGrid` 合并可见记录、异常、周期排班和调色板，`describe` 生成说明，`layout` 按格宽选择文本。[CustomCalendarWidget](Calendar/src/CustomCalendarWidget.cpp) 替换旧日期格式、绘制和处理输入。虚拟排班与漏卡提示没有记录底色，只有可读记录可快速删除；损坏日期须进单日编辑器核对。

### 预测、年度统计与导出

- 首页与编辑器通过 `loadMonth(..., exclude)` 排除正在预测的日期，再调用 `forecast`。[AttendanceFormatter](Attendance/src/AttendanceFormatter.cpp) 负责时长、日期类型、跨日离开、日历明细与预测文案。其他旧记录缺失快照时采用全局作息，不继承当前编辑日的作息。
- [PlanningDialog](Widgets/src/PlanningDialog.cpp) 对所选月份临时调整目标，调用 `planMonth` 和 `simulate`。试算替换原日，复用其余日期的原始值再结算，不写记录或设置。存在损坏日期时暂停月末规划，不展示不可靠的月均预测。
- [AnnualStatisticsDialog](Widgets/src/AnnualStatisticsDialog.cpp) 读取整年，`buildAnnualReport` 逐月调用 `buildMonthlyReport`，分别记录实际工时和加班峰值。`sumMonths` 累加月度结算值、待下班和损坏天数，供季度、全年及趋势对比共用，不跨月抵扣。
- [ReportCharts](Widgets/src/ReportCharts.cpp) 在对话框内按年缓存记录。日图与热力图使用抵扣前值，月图使用月度结算值，区分零分钟、无出勤、待下班与损坏。支持上期、上年同期和指定年份对照。
- [MonthlyCsv](Attendance/src/MonthlyCsv.cpp) 接收报表，不读取存储。月报导出前重读当前页，调用 `render` 时明确指定模式：界面默认 `Redacted`，省略 `DayDetails`，仍含日期、打卡和日期类型；`Full` 包含详情。`renderAnnual` 输出月、季、年行，期间日均值为总加班除以总目标天数，不平均各月日均值。

### 批量操作与备份

[BatchEditDialog](Widgets/src/BatchEditDialog.cpp) 负责收集输入、预览差异与重叠、确认和显示结果。[BatchAttendance](Settings/src/BatchAttendance.cpp) 生成并执行变更计划：

- `plan` 校验同月范围，按操作模式跳过已有记录、待下班、损坏、未授权的今日及未来打卡、无变化日期。`parseCalendar` 校验离线 JSON，`calendarPlan` 只生成标注。`previewCsv` 整份校验 UTF-8、四列格式、唯一日期和班次时长，只补离开时间已到的空白日。
- `apply` 逐日复核预览快照，失败即停，记住最近一批成功写入的日期。`undo` 按完整记录比对，跳过后续修改，写入失败可重试。批量编辑和两种导入共用主窗口内存中的撤销历史，退出或恢复数据后清除。

[BackupDialog](Widgets/src/BackupDialog.cpp) 提供本机检查、导出、冲突选择和确认。[AttendanceBackup](Settings/src/AttendanceBackup.cpp) 的 `capture` 读取设置、提醒和全部记录，遇到未修复设置、过高版本、读取错误或损坏日期时停止。`write` 用 `QSaveFile` 输出带 SHA-256 校验值的 JSON，不加密。当前备份版本 3，兼容版本 1、2。

`read` 核对字段、日期、作息和打卡状态，`preview` 计算新增、覆盖、删除和重叠。仅完整恢复删除多余日期并替换设置与提醒。恢复前复核本机快照并在本地 `Backups` 目录写入、重读安全备份。写入失败按实际差异回退，使用独立 `QSettings` 实例复核；只有核对一致才报告回退成功。跨日期操作没有事务保证，中断时需保留恢复前备份。

## 工时与统计口径

**记录快照与当前规则分开。** `AttendanceRecords::planned` 为新打卡和首次从标注转为打卡的日期选用周期排班，未排班或排休时回落到全局作息。手动日期类型优先。只编辑标注时保留原快照；已有打卡沿用上班时的作息、日期类型及目标选项，除非用户明确修改。查看历史月报时使用当前餐补开关、抵扣开关、日均目标和费率。

[WorkTimeCalculator](Attendance/src/WorkTimeCalculator.cpp) 按上班日零点起算的自然钟表分钟处理半开区间。首到至末离为 1–1440 分钟，次日离开须显式标记。最多 32 次离岗；仅上班时最后一段开放，整日暂不结算。仅标注不保存工作时段，但可保留备注和标签。两者均进入日历与 CSV 明细，不计出勤、目标、工时或餐补。

| 指标 | 计算依据 |
|---|---|
| 实际工时 | 按在岗时段扣除相交的午休、晚休与部分请假，跨日考虑两天的休息。重叠区间不重复扣减。 |
| 标准与缺口 | 只取上班日的标准工作区间，扣除休息与部分请假。应出勤而未出勤的分钟计为缺口，班外实际工作计为加班。 |
| 迟到与早退 | 首到之前、末离之后的应出勤分钟分别计入迟到、早退；中间离岗不算迟到或早退。 |
| 全计加班 | 按星期的周末可选，调休日和节假日默认开启。实际工时全部计为加班，标准、缺口、迟到和早退均为零。调班工作日按正常工作日计算。 |
| 月度抵扣 | 先分别累计各日加班与缺口，再按当前开关从两项合计中各减去较小值。日明细不改写。 |
| 加班目标 | `attendanceDays` 统计有效完整出勤，`workDays` 只统计其中勾选计入目标的日期。日均为结算加班除以目标天数，零天时无日均。差额为结算加班减去当前日均目标乘以目标天数。 |
| 餐补 | 当前启用时，完整班次离开时间达到记录保存的餐补时刻即计一次，不要求计入目标。 |

- **跨日冲突**只比较相邻记录的在岗交集，首尾相接或落在离岗区间不算。前班排除开放尾段，已结束段仍参与；后班开放尾段只提示可能重叠。确认保留后不合并或扣减重叠分钟。
- **下班预测**按分钟二分搜索最早满足条件的离开时刻。满标准时长只比较实际与标准分钟数，不消除迟到或早退。月均达标还要满足含当日目标资格的月度目标，按当前规则抵扣。
- **月末规划**从今天与月初中较晚者起，按已结算目标天数加剩余目标工作日计算总目标，减已结算加班；启用抵扣且目标非零时再补未抵扣缺口。剩余日向上取整均分，逐日求满足标准与分摊量的最早下班时刻。

## 存储与个人计划

[AttendanceSettings](Settings/src/AttendanceSettings.cpp) 是本机 `QSettings` 的读写入口。`loadRecord` 区分 `Missing`、`Corrupt` 和 `UnsupportedDate`，不能把所有失败都当作空白。`loadRange` 只处理规范 ISO 日期组，`loadMonth` 和 `loadAll` 复用它。日期和全局设置分别使用双槽：先写非当前可读槽，同步并验证，再切换 `activeSlot`。

- 活动槽不可读时尝试备用槽。索引缺失或无效时仅接受唯一可读值或内容一致的副本。两槽冲突或只剩孤立字段时保护原数据，不以旧格式或空白覆盖。全局设置有歧义时暂停保存和旧记录作息迁移。`recoverSettings` 先把原始设置键另存为独立 INI，再切换到用户选择的有效槽；无可读槽且用户确认重置时才移除设置组。
- 本机存储版本为 **5**。未版本化记录迁移时保留无法恢复的原数据，写入或同步失败中止迁移。已有版本 1–4 的槽无需整体改写。版本 1、2 按星期和同日完整记录读取；出现 `state`、`dayType`、`nextDay` 任一字段时按版本 3 校验，三项与 `allWorkIsOvertime` 均须存在。版本 4 引入 `extended` 和 `details`，[DetailCodec](Settings/src/DetailCodec.cpp) 在槽与备份之间共用每日详情编解码。版本 5 扩展个人计划。
- [PersonalDialog](Widgets/src/PersonalDialog.cpp) 编辑模板与调休流水，[WorkPolicyDialog](Widgets/src/WorkPolicyDialog.cpp) 编辑周期、费率、年假额度与使用明细。[PersonalPlan](Settings/src/PersonalPlan.cpp) 负责校验、JSON 往返及估算，随全局设置保存。没有扩展规则时保留原结构，否则要求 `profileVersion: 1` 及完整字段。模板保存七个时刻；周期以首日为锚点，含结束日，按相差天数取余，保存作息快照或表示休息的空值，不预写考勤。
- 调休转入为正、使用为负，按日期稳定排序。`usedLeave` 按自然年累计年假使用。两者与考勤请假、加班抵扣互不推导。`PayRates::estimate` 按工作日、休息日、节假日分别累计原始加班分钟，以 64 位整数计算 `(分钟 × 时薪分 × 倍率百分数 + 3000) / 6000`，再加月报餐补对应的金额，不按抵扣后的分钟分摊。

验证入口见[测试索引](../tests/Readme.md)，编译与部署见[构建说明](../Readme.md#构建与安装)。

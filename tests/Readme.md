# 测试模块索引

下表按行为列出测试归属。点击模块名可查看具体输入和预期值。每个源文件的 `main()` 是执行入口，失败输出中的英文描述对应源码里的断言。

| 要验证的行为 | 测试模块 | 已覆盖的场景 |
| --- | --- | --- |
| 单日工时 | [WorkTimeCalculatorTests](WorkTimeCalculatorTests.cpp) | 默认作息、提前到达和延后离开、迟到早退、晚休跨越下班时间。分别检查原始加班与缺口，以及启用抵扣后的剩余分钟数。也覆盖到离时间相同、休息重叠时两段同时标红，以及独立作息字段错误。 |
| 月度计算与文本摘要 | [AttendanceSummaryTests](AttendanceSummaryTests.cpp) | `testMonthlyCalculation()` 检查工作日分母、不计目标日期的加班、月度抵扣和餐补次数。`testFormatting()` 检查正负分钟、单日摘要，以及无目标、超出或未达目标时的月报文本。`testMonthlyCsv()` 检查闰月范围、月报合计，以及 CSV 编码、损坏行、历史作息、每日原始分钟数与月末净值。 |
| 设置、记录与历史数据兼容性 | [AttendanceSettingsTests](AttendanceSettingsTests.cpp) | 在隔离的 `QSettings` 中验证读写、删除、作息快照、旧记录迁移、写入中断、损坏槽回退、回退后保存并重新读取，以及高版本写保护。还会打开主窗口验证延迟保存、关闭时写入、95 分钟目标精度，以及跨日抵扣和零目标工作日的显示。部分断言直接写在 `main()` 中。 |
| 主窗口、日历与记录编辑 | [ApplicationUiTests](ApplicationUiTests.cpp) | 今天按钮、切月与统计刷新、折叠和小窗口滚动、编辑器焦点与滚轮、记录保存与删除、历史作息详情。`testPendingScheduleSnapshot()` 检查默认作息尚未落盘时创建记录的行为。`testCorruptRecordDialog()` 和 `testIncompleteMonth()` 分别检查损坏记录的编辑保护、月报提示与可读记录统计。`testExportMonthlyCsv()` 从月报按钮保存文件，读回当前月份记录，并检查取消流程。 |
| 明暗主题与图形资源 | [ApplicationThemeTests](ApplicationThemeTests.cpp) | `verifyTheme()` 在亮色和暗色下分别检查窗口、统计标签、选中项、周末及考勤日期的前景与背景对比度，并实际加载对应主题的上下箭头 SVG。 |
| 单实例启动与激活 | [SingleInstanceTests](SingleInstanceTests.cpp) | `testConcurrentStartup()` 用两个测试子进程验证只有一个成为主实例，另一个收到激活确认。另外检查用户范围的服务名和访问选项、激活回调，以及拒绝无法识别的服务响应。 |

周末全加班的回归用例包括单日工时与出勤指标（`testAllWorkIsOvertime()`）、目标天数与餐补边界及 CSV（`testWeekendReport()`）、周末选项显示、实时预览与重开（`testWeekendOption()`）。`AttendanceSettingsTests` 还验证 v1 数据默认关闭此选项，以及损坏字段回退到旧槽。

## 查找和运行模块

CTest 把 `tests/` 顶层的每个 `.cpp` 文件注册为一个同名测试项，文件内的用例由该模块统一执行。[测试注册规则](CMakeLists.txt)

以下命令从仓库根目录运行，使用[项目构建说明](../Readme.md#构建与安装)中的 Debug 构建目录。如果通过 CLion 构建，将 `--test-dir` 后的路径替换为对应 CMake Profile 的构建目录。

```powershell
# 查看当前构建注册的测试模块
ctest --test-dir build/windows-x64 -C Debug -N

# 只运行设置与存储模块
ctest --test-dir build/windows-x64 -C Debug -R '^AttendanceSettingsTests$' --output-on-failure

# 运行全部模块
ctest --test-dir build/windows-x64 -C Debug --output-on-failure
```

新增测试模块或调整覆盖范围时，同步更新上表。具体样例数据和预期值在对应测试源码中维护。

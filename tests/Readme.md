# AttendanceApp 测试

[tests/CMakeLists.txt](CMakeLists.txt) 将本目录顶层每个 `.cpp` 注册为同名 CTest 项，每项超时 30 秒。按行为选择测试：计算规则在 `domain` 验证，读写与失败保护在 `storage` 验证，交互和跨模块刷新在 `ui` 验证，进程通信在 `application` 验证。保留仍支持的历史数据格式用例，不为废弃的界面结构或仅供测试的旧接口维护断言。

## 测试索引

### domain · 工时和报表

链接 `Attendance::Domain`，无需桌面、文件或本机设置。

| 测试项 | 主要行为 |
|---|---|
| [WorkTimeCalculatorTests](WorkTimeCalculatorTests.cpp) | 单日工时、迟到早退、班外加班与班内缺口、休息跨上下班、无效区间、全计加班、分段返岗、部分请假与休息重叠、跨日分钟守恒。 |
| [AttendanceSummaryTests](AttendanceSummaryTests.cpp) | 月报目标天数、跨日抵扣、餐补阈值、待下班与标注、下班预测和明细文案；月度 CSV 的编码、闰月、损坏日期、快照、原始值与净值、零目标、转义及脱敏。 |
| [AttendancePlanningTests](AttendancePlanningTests.cpp) | 轮班与手动日期类型、异常日期去重与漏卡计数、跨月相邻班次和开放尾段冲突、年报逐月结算和季度汇总、趋势峰值、月末分摊与替换单日的下班模拟。 |

### storage · 本地数据

链接 `Attendance::Storage`，使用 `QCoreApplication` 和临时存储，不依赖主窗口。

| 测试项 | 主要行为 |
|---|---|
| [AttendanceSettingsTests](AttendanceSettingsTests.cpp) | 设置和打卡保存重开、范围读取、快照、删除、跨日打卡、再次上班与损坏回退；旧槽兼容、迁移、中断、索引冲突、原始 INI 留存、较新版本写保护；个人计划和分类计费。 |
| [AttendanceBackupTests](AttendanceBackupTests.cpp) | 完整备份含详情和个人计划、版本 1/2 兼容、四种恢复方式、格式与校验失败、损坏数据、过期预览、合并重叠、恢复前备份及注入写入失败后的回退重开。 |
| [BatchAttendanceTests](BatchAttendanceTests.cpp) | 日期、状态与未来打卡筛选，标注和修改保护；离线日历与外部 CSV 解析、跳过原因、只读预览、部分写入、冲突保护和撤销重试。 |

### ui · 界面与交互

链接 `Attendance::Core` 和 `attendance_resources`。使用 Windows 平台插件，需要可交互桌面。所有 `ui` 测试共用 CTest 的 `desktop` 资源锁，使用 `ctest -j` 时也不会同时争抢焦点。

| 测试项 | 主要行为 |
|---|---|
| [ApplicationThemeTests](ApplicationThemeTests.cpp) | 明暗主题对比度、日历状态、图例、周末、选中项、按钮、日期链接及资源图标。 |
| [ApplicationUiTests](ApplicationUiTests.cpp) | 切月合并刷新、闰日导航、键盘编辑、紧凑视图、跨日和午夜更新、排班与损坏日期的显示和删除权限、月报日均加班的分钟显示、长列表滚动；设置预览、延迟保存、分钟精度、冲突锁定、自动修复和失败重试。 |
| [AttendanceEditorUiTests](AttendanceEditorUiTests.cpp) | 单日保存和删除、未保存设置与历史作息、旧记录的预测回落、标注转打卡、损坏保护、时段反馈、周末选项、清除下班和重叠确认、撤回请假。 |
| [DayDetailsUiTests](DayDetailsUiTests.cpp) | 工作分段编辑、重叠阻止应用、部分请假、备注与标签去重、重开记录、排班下自动标注保留和手动覆盖。 |
| [ReportUiTests](ReportUiTests.cpp) | 月报异常、抵扣预览与目标进度，月度导出默认脱敏与显式完整导出；今日预测、昨日与今日独立打卡、跨日补录、托盘可用时的打卡入口和提醒保存失败；年报、月季年对比、闰年热力图与年度导出。 |
| [DataManagementUiTests](DataManagementUiTests.cpp) | 批量日期默认值、未来标注、差异预览、跨月冲突提示、写入和撤销；本机检查、导出、恢复确认、自动备份及主窗口同步。 |
| [ToolsUiTests](ToolsUiTests.cpp) | 模板快照、调休、周期排班、费率和年假设置；导入调班后更正漏卡、月末规划与只读模拟、备注标签搜索、外部 CSV 预览取消、确认及跨入口撤销。 |

### application · 启动与进程通信

[SingleInstanceTests](SingleInstanceTests.cpp) 使用独立服务名，检查并发启动选主、用户范围、访问选项、激活回调和确认、拒绝异常响应。使用 Qt Network 的本地通信，不需要外部服务。

## 夹具与运行方法

[TestSupport.h](TestSupport.h) 提供断言和设置隔离，将 INI 用户、系统作用域都指向临时目录。[UiTest.h](UiTest.h) 为交互测试初始化 Fusion、微软雅黑 9pt 和非原生文件对话框，每个用例使用独立临时设置目录。备份写入故障使用专门注册的临时 `QSettings` 格式。测试不读取个人考勤或依赖 `.local/`。

按[构建说明](../Readme.md#构建与安装)配置 `build/Debug`。增删测试源文件后先重新配置并构建全部目标，再执行 CTest。`--test-dir` 指向含 `CMakeCache.txt` 的构建树，不是可执行文件所在的 `Tests` 子目录。

```powershell
cmake -S . -B build/Debug -DBUILD_TESTING=ON
cmake --build build/Debug --config Debug --parallel

# 查看注册项及标签
ctest --test-dir build/Debug -C Debug -N
ctest --test-dir build/Debug -C Debug --print-labels

# 按标签或名称运行
ctest --test-dir build/Debug -C Debug -L '^(domain|storage)$' --output-on-failure
ctest --test-dir build/Debug -C Debug -R '^BatchAttendanceTests$' --output-on-failure

# 全套回归；Release 需先配置并完成对应构建
ctest --test-dir build/Debug -C Debug -j 4 --output-on-failure
ctest --test-dir build/Release -C Release --output-on-failure
```

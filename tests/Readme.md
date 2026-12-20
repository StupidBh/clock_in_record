# AttendanceApp 测试

`tests/` 顶层每个 `.cpp` 文件对应一个同名 CTest 测试项。[测试注册规则](CMakeLists.txt) 为每项设置 30
秒超时。界面流程使用 [UiTest.h](UiTest.h) 初始化 Fusion 样式、微软雅黑 9pt 和隔离的临时 `QSettings`。

| CTest 测试项                                           | 覆盖范围                                                                                                                                                                       |
|--------------------------------------------------------|--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| [WorkTimeCalculatorTests](WorkTimeCalculatorTests.cpp) | 单日工时、提前到达、迟到早退、晚休跨下班、无效区间、重叠休息、周末全加班和跨日分钟守恒。                                                                                       |
| [DayDetailsUiTests](DayDetailsUiTests.cpp) | 结构化工作段和部分请假、多段打卡及重开、返岗首分钟、待下班的已结束段冲突、请假与休息重叠和迟到早退、备注标签、排班下自动标注的保留与手动覆盖、脱敏 CSV、损坏回退及扩展备份。 |
| [ToolsUiTests](ToolsUiTests.cpp) | 工具菜单、模板快照、调休和年假记账、周期排班、分类加班费、设置迁移与损坏回退、备份恢复、备注标签搜索、调班日历和外部 CSV 校验、预览取消、冲突保护与撤销、漏卡更正、月末规划、下班试算餐补和只读保护。 |
| [AttendanceSummaryTests](AttendanceSummaryTests.cpp)   | 目标天数、月度抵扣、预测、餐补、草稿和摘要。预测文本区分无目标天数和仅此前日期计入目标的情况。CSV 包括编码、闰月、损坏行、跨日、历史作息、每日原始值、月末净值及零目标日均值。 |
| [AttendancePlanningTests](AttendancePlanningTests.cpp) | 批量筛选、节假日标注、无效时段、跨日冲突、待下班与标注。月末规划检查剩余天数、抵扣、闰日、用餐及不可达目标，模拟检查替换旧班次和跨日。年报覆盖月内抵扣、季度汇总、异常日期和趋势峰值。 |
| [AttendanceSettingsTests](AttendanceSettingsTests.cpp) | 保存重开、删除、作息快照、迁移、损坏隔离、写入中断、备用槽、孤立字段防覆盖、索引冲突与显式恢复、INI 留存、版本保护及跨月打卡重叠确认。主窗口检查延迟保存、目标精度、跨日抵扣和零目标天数。 |
| [AttendanceBackupTests](AttendanceBackupTests.cpp) | 完整备份往返及旧版兼容、四种恢复方式、格式与校验错误、损坏记录、过期预览、合并重叠提示、恢复前快照、注入临时写入失败后回退重开。检查批量部分成功、撤销重试和手动修改保护。 |
| [ApplicationUiTests](ApplicationUiTests.cpp)           | 主窗口布局、日历导航、键盘编辑、切月、闰日切年、紧凑跨日标记、午夜切换、明暗主题及设置预览、无效草稿回退和写入重试。                                                           |
| [AttendanceEditorUiTests](AttendanceEditorUiTests.cpp) | 单日修改与删除、作息未保存时补录、标注转打卡的作息一致性、班次重叠确认与取消、损坏记录保护、时间输入布局、无效区间修正、清除次日离开、请假切回和周末选项。 |
| [ReportUiTests](ReportUiTests.cpp) | 月报异常摘要、目标进度、默认脱敏与完整导出、首页预测和倒计时、月末规划入口、昨日与今日独立打卡及重叠确认、托盘入口、批量补录、主题切换、月季年对比、趋势图跨年和闰年热力图、年度 CSV。 |
| [DataManagementUiTests](DataManagementUiTests.cpp)     | 小窗口批量日期默认值、未来标注、差异预览、跨月班次重叠提示、写入与撤销。检查本机数据、导出、恢复预览、确认、自动备份与主界面同步。使用独立测试目录。 |
| [ApplicationThemeTests](ApplicationThemeTests.cpp)     | 明暗主题中的文字对比度、日历状态、图例、周末、选中项、主按钮、日期链接及嵌入图标。                                                                                             |
| [SingleInstanceTests](SingleInstanceTests.cpp)         | 并发启动的主实例和激活确认、用户范围服务名、访问选项、回调及异常服务响应。                                                                                                     |

## 运行方法

按[构建说明](../Readme.md#构建与安装)生成的测试程序位于 `build/Debug/Tests` 和 `build/Release/Tests`。
从仓库根目录执行下列命令，`--test-dir` 指向包含 `CMakeCache.txt` 的构建目录。使用其他 CMake Profile 时请替换为实际路径。

```powershell
# 列出已注册的测试项
ctest --test-dir build/Debug -C Debug -N

# 运行单项
ctest --test-dir build/Debug -C Debug -R '^AttendanceSettingsTests$' --output-on-failure

# 运行全部 Debug 测试
ctest --test-dir build/Debug -C Debug --output-on-failure

# 完成 Release 构建后运行全部 Release 测试
ctest --test-dir build/Release -C Release --output-on-failure
```

# AttendanceApp 测试

`tests/` 顶层的每个 `.cpp` 文件对应一个同名 CTest 测试项。下表链接到具体用例和预期结果。[测试注册规则](CMakeLists.txt)

| CTest 测试项                                           | 验证的行为                                                                                                                                                                               |
|--------------------------------------------------------|------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| [WorkTimeCalculatorTests](WorkTimeCalculatorTests.cpp) | 单日工时。检查提前到达、迟到早退、晚休跨下班、无效区间和重叠休息，验证抵扣前后的加班与缺口，以及周末全加班时的出勤指标。                                                                 |
| [AttendanceSummaryTests](AttendanceSummaryTests.cpp)   | 月报与 CSV。检查目标天数、不计入目标日期的加班、月度抵扣、周末餐补边界和摘要文本。导出断言覆盖闰月、编码、损坏行、历史作息、每日原始分钟数与月末净值。                                   |
| [AttendanceSettingsTests](AttendanceSettingsTests.cpp) | 记录与设置。在隔离存储中检查保存后重开、删除、作息快照、旧数据迁移、写入中断、损坏槽恢复以及高版本写保护。通过主窗口检查延迟保存、关闭时写入、目标分钟精度、跨日抵扣和零目标天数的显示。 |
| [ApplicationUiTests](ApplicationUiTests.cpp)           | 界面操作。检查切月和返回今天、受限窗口滚动、记录编辑与删除、默认作息尚未写入时创建记录、周末选项预览与重开。验证损坏记录的编辑保护与月报提示，以及 CSV 导出的保存和取消。                |
| [ApplicationThemeTests](ApplicationThemeTests.cpp)     | 明暗主题。检查窗口、统计标签、选中项、周末和考勤日期的前景与背景对比度，并加载对应主题的上下箭头 SVG。                                                                                   |
| [SingleInstanceTests](SingleInstanceTests.cpp)         | 单实例启动。使用两个测试子进程检查并发启动时的主实例与激活确认，同时验证用户范围的服务名、访问选项、激活回调和异常服务响应。                                                             |

`WorkTimeCalculatorTests` 另按分钟组合检查跨日、休息及抵扣守恒；`AttendanceSummaryTests` 检查预测、草稿、跨日 CSV 和零目标下的日均加班导出；
`AttendanceSettingsTests` 检查旧槽兼容、损坏日期与正常日期混合迁移、版本 3 全加班字段缺失时的恢复、打卡重开与日期类型；
`ApplicationUiTests` 检查昨日下班与今日打卡独立操作、预测切换、清除次日离开时间的确认与取消、请假切回后的记录状态和统计选项、手动补卡、批量预览、主题切换及年度统计；
`ApplicationThemeTests` 检查明暗主题下各类日期的文字对比度，以及图例与日历配色是否一致。

`ApplicationUiTests` 还检查小窗口星期行高度、选中空白日期和已有记录的实际背景像素、回车编辑、切月后的今日打卡状态、月度目标时长与百分比、设置窗口独立滚动、固定错误反馈和关闭无效表单后的恢复。

日历导航回归覆盖切月后直接回车、闰日切年、月份边界和小窗口年份输入框与相邻按钮的布局。
日期格回归覆盖跨日标记在不同宽度下的取舍、午夜切换和明暗主题切换后的悬停反馈。
月报回归检查滚动区外的异常摘要、待下班计数，以及超额时进度条封顶但保留真实百分比。
全局设置回归检查起止时间布局、无效草稿回退、关闭时写入，以及写入失败后重试成功时清除提示。
预测回归覆盖定时刷新和切月复用、记录和规则变化后重算、首页与单日编辑器的跨日时间和数据不全提示。
单日编辑回归检查小窗口输入布局、无效时段禁止保存和跨日修正后恢复预览。
年报回归检查工时与加班趋势独立缩放、空年份和跨年刷新。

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

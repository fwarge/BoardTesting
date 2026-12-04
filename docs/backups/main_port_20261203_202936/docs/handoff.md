# 接手说明

- 当前状态：三组板载按键与 LED 的按住亮、松开灭控制已实现，编译验证已完成。
- 核心文件：Core/Src/main.c（映射表、消抖与主循环）、Core/Src/gpio.c（上拉与灭灯初始化）、BoardTesting.ioc（生成配置）。
- 消抖使用 HAL_GetTick()，各按键分别记录采样值、稳定值与变化时间；无 HAL_Delay() 或等待松开的阻塞循环。
- 已确认映射：PA0 → PD8，PC4 → PB6，PC5 → PB7；输入低电平和 LED 输出低电平分别表示按下和点亮。
- 编译参数见 EIDE/build/BoardTesting/builder.params；工具链配置为 E:/keil5/ARM/ARMCC，产物仅写入本项目。
- 验证结果：现有 ARMCC 5 工具链编译并链接全部 21 个源文件通过，未报告警告或错误；固件及日志位于 EIDE/build/BoardTesting/key_led/。
- 后续可在获得用户烧录授权后进行实板验证：空闲全灭、逐一按下与松开、多键同时按下、按住跨复位。无需重复实现功能或重复编译未变化的代码。
- 未安装或修改软件、依赖、全局配置；未烧录。本目录不是 Git 仓库。

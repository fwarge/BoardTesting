# 项目任务

- 已完成：将 2026_G 的 ADC、FFT、串口屏测量主程序适配到当前 BoardTesting；替代原三键控灯测试主循环。
- 最新确认行为：上电默认抗干扰测量模式；PA0 每次有效按下切换抗干扰/常规模式，保持 30 ms 非阻塞消抖。抗干扰模式 PB6 点亮、PB7 熄灭；常规模式 PB7 点亮、PB6 熄灭，均为低电平点亮。MeasurementMode_Set 统一更新模式、校准系数及双灯。
- 硬件依据：用户提供的原理图中 PA0、PC4、PC5 均有 10 kΩ 外部上拉及 1 µF 电容，按下接地；三个 LED 均为低电平点亮。因此保留 GPIO_NOPULL；PB7、PD8 初始化为高电平熄灭。
- 时钟：本板保留 HSE 8 MHz，PLL M/N/P/Q=4/168/2/4；SYSCLK/HCLK 168 MHz，APB1 42 MHz，APB2 84 MHz，TIM8 168 MHz，PLL Q 支路 84 MHz。
- 已同步 USART1=921600、TIM8 初始 ARR=252−1、ADC DMA 高优先级，以及 CubeMX、EIDE、MDK 所需构建配置；保留当前新增的 USART2 收发 DMA。
- 源 main.c 仅包含 FIR.h，没有调用 FIR_Init、FIR_Process 或使用 FIR_Buf；当前适配移除未使用包含，不引入 FIR 模块。
- 已完成：ARMCC 5 编译、链接、HEX 与内存分区验证。实板运行、HSE 起振复核及换板后的测量校准尚未验证。
- 约束：不安装或下载、不修改全局环境、不烧录、不修改源工程；当前目录不是 Git 仓库。后续有风险操作仍按用户 AGENTS.md 确认。

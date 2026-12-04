# 接手说明

- 当前目标的软件适配已完成并通过编译；本轮用户明确选择：源主程序的 PA0 按键保留原功能，PB6 替代 PA15 作为测量模式指示灯。
- Core/Src/main.c 包含测量初始化、PA0 消抖、PB6 模式指示与数据处理主循环。Core/Inc/main.h 已补齐 DSP/标准类型及 MeasurementMode_t 接口。不要恢复原三键控灯逻辑，也不要把 PB6 误改成每次 PA0 按下均翻转。
- 本板外部上拉已由用户原理图确认，GPIO_NOPULL 是有意保留；PB6/PB7/PD8 低电平点亮。源 PA15 的实际输出现只映射到板载 PB6 指示，不再驱动源工程的 PA15 外部电路。
- 本板使用外部 8 MHz HSE 倍频至 168 MHz，M/N/P/Q=4/168/2/7；源工程运行代码为内部 HSI 16 MHz（并非内部 25 MHz）。HSE_VALUE 必须保留本板的 8000000。
- USART1 921600，USART2/6 115200；保留 USART2 DMA。ADC/TIM8 参数与源代码对齐，ADCs_Init 会重设采样定时器及 ADC DMAContinuousRequests。
- MDK-ARM/BoardTesting.sct 供 EIDE 和 MDK 共享：CCM 64 KiB、SRAM1 112 KiB、SRAM2 16 KiB、备份 SRAM 4 KiB。CCM 和 SRAM2 在本次链接中已用满，勿把 DMA 缓冲区迁入 CCM。
- 验证产物：EIDE/build/BoardTesting/main_port_20261203_202936/BoardTesting.hex、BoardTesting.axf、BoardTesting.map、build.log、build_manifest.json。采用现有 ARMCC 5 编译 35 个源文件、链接与 HEX 校验通过；MDK 工程配置清单做了静态一致性核查，未启动 IDE。
- 未完成的实板验证：HSE 起振问题复核、串口屏交互、PA0 校准系数切换与 PB6 模式显示、ADC/FFT 实际采样与精度标定。需用户授权后才进行烧录或硬件调试。
- 源工程 .ioc 仍与其源码存在 USART1 波特率、TIM8 初始周期、PLL Q 支路配置漂移；本工程 .ioc 已同步本轮实际参数，不要直接以源 .ioc 覆盖。
- FIR 模块未被源测量主流程使用，当前不需要补入。当前 DDS 的 AD9910_FreWrite/AD9910_AmpWrite 为文件内静态函数，源工程将它们公开；本轮未改变该接口差异，DDS 初始化仍未启用。
- 原文件备份见 docs/backups/main_port_20261203_202936/；本目录不是 Git 仓库，未安装依赖、修改全局设置、下载或烧录。

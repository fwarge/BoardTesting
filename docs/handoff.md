# 接手说明

- 本次新增：FFT_SIGNAL_COMPONENT_COUNT=5，支持基波加四个谐波。every_peak_phase_rad 保留校正后的正弦初相位；新增 every_peak_phase_deg 为 [0,360) 度，随分量排序同步交换。基波不归零，相位参考为当前 ADC 帧首点。
- 串口屏 p_comp 五行固定对应 H1～H5：t_tag0～4、x_freq0～4、x_amp0～4、x_phase0～4；频率 kHz/幅值 mV 三位小数，相位度两位小数。缺失阶次清零，不能再恢复为紧凑排列已有谐波。页面/重测请求机制保留。
- 最新用户范围：NDG2030 仅被测信号接 PC2、未接同步线；本次先交付采样帧初相位，与信号源设置值对齐待后续接线和同步方案实现。禁止把当前相位描述成信号源绝对相位，未新增 PA1 外设配置。
- HMI 原文件仅检查未修改；活动 p_comp 仅三组频率/幅值控件，无相位控件，背景图 6 也需改为五行四列。控件/事件审计及建议布局见 EIDE/build/BoardTesting/harmonics5_20261203_224841/hmi_control_audit.json。本次合成信号验证 921 项通过（本机数学/RFFT 替代，不等同实板校准）。
- 最新用户要求已实现：上电常规模式、已阻抗匹配，PB7/PD8 亮、PB6 灭。运行期间模式仅由串口屏 cg/kgr 数据控制；PA0 仅切换阻抗匹配状态，不能恢复成 PA0 切模式。
- 测量模式与阻抗状态独立。main.c 中 MeasurementMode_Set 更新 CurrentMeasurementMode 与 PB6/PB7；静态 InputLoad_SetMatched 更新 InputLoad_Matched、FFT_50OhmCalibrationFactor 和 PD8。匹配倍率 1.0、未匹配 0.5 已经用户确认，切换模式不得覆盖该倍率。
- PA0 低电平按下、30 ms 非阻塞消抖，按住不重复、松开不切换；匹配状态由用户按键手动选择。串口屏模式命令与接收代码未改变；模式或匹配状态变化都会清空 FFT 平均结果。
- 硬件已有外部上拉，保留 GPIO_NOPULL。PB6/PB7/PD8 均低电平点亮；gpio.c 与 .ioc 上电电平分别为高/低/低。FFT.c 倍率初值为 1.0。
- 当前时钟按用户 CubeMX 配置：外部 HSE 8 MHz，M/N/P/Q=4/168/2/4，SYSCLK 168 MHz，Q 支路 84 MHz。不要自动改回 Q=7；HSE_VALUE 保留 8000000。USART1 921600，USART2/6 115200；保留 USART2 DMA、三 ADC 与 TIM8 配置。
- EIDE/MDK 使用 MDK-ARM/BoardTesting.sct 共享分区，35 个编译单元与 DSP 库。CCM 64 KiB 与 SRAM2 16 KiB 已用满；ADC DMA 缓冲区在普通 SRAM，不能迁入 CCM。
- 本次验证产物：EIDE/build/BoardTesting/harmonics5_20261203_224841/。ARMCC 5 编译 35 个源文件、链接和 HEX 校验通过，0 条警告；SRAM1 93976/114688、备份 SRAM 748/4096 字节，CCM 与 SRAM2 仍用满。尚未烧录或验证串口屏及实板测量。历史阻抗状态版本产物保留。
- 后续需在授权后实测：HSE 起振，默认 PB7/PD8 点亮，cg/kgr 切模式不改 PD8/倍率，PA0 切匹配不改模式及 PB6/PB7，以及当前板卡的频率/幅值/相位校准。保留既有 HSE 未就绪记录，不将编译通过视为硬件已恢复。
- 源 .ioc 仍与其源码有波特率、TIM8 初始周期及 Q 支路漂移，不要直接覆盖当前配置。FIR 未被主流程使用；DDS 两个底层接口保持当前 static，DDS 初始化仍注释。
- 最新修改前备份见 docs/backups/harmonics5_20261203_224841/，历史阻抗状态版本备份保留。本目录不是 Git 仓库；未安装、下载、修改全局设置或烧录，源工程未改写。

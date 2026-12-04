# 当前进度

- 已完成本次五分量测量与串口屏相位接口扩展：FFT_SIGNAL_COMPONENT_COUNT=5，联合拟合使用 11 个参数（直流及五组正余弦），原矩阵/RFFT 联合体可容纳，未扩大 CCM 区。
- fft_result_t 新增 every_peak_phase_deg[FFT_PEAK_COUNT]：由校正后的 every_peak_phase_rad 转为 [0,360) 度；随幅值排序同步交换，每帧开始时清零。基波允许非 0°，不减基波初相位。原正弦初相位 rad 字段继续用于波形重建。
- 串口屏分量页固定 H1～H5 五行，按实际谐波阶次查找而非按幅值数组下标发送。t_tag0～4 对应 H1～H5；x_freq0～4 为 kHz、三位小数，x_amp0～4 为峰值幅值 mV、三位小数，x_phase0～4 为度、两位小数。相位四舍五入至 360.00° 时发送 0.00°；缺失阶次的三个数值均清零。
- 保留整体基频、峰峰值、真有效值、波形图和频谱图。原逐分量校准发送循环随宏覆盖五个分量，校准发送缓冲区从 384 扩至 640 字节。常规模式相位校准仍使用原系数，抗干扰模式未新增相位校准；四/五分量不套用原两/三分量的峰峰值经验校准。
- 已确认相位参考：本次仅实现采样帧初相位。用户的 NDG2030 被测信号接 PC2，尚无同步线；当前数值可随采样帧变化，不能当作信号源设置的绝对相位。相位对齐待接线及同步方案实现，未占用 PA1 或更改定时器/ADC/GPIO 配置。
- HMI 已按活动归档索引只读解析：p_comp 为 800×480，17 个现有对象；仅有 t_tag0～2、x_freq0～2、x_amp0～2，无 x_phase 控件。背景图 6 包含三行原表格，需要改成五行四列。页面加载完成 prints "comp",4、重测按钮 prints "retry",5 与 MCU 协议相符，可保留。原文件 D:/desktop/STM32/SerialSceen/Board_Testing.HMI 未改写。
- 修改范围：FFT/FFT.h、FFT/FFT.c、SerialScreen/tjc_usart_hmi.c 及项目记录。此前模式/阻抗独立控制、PB6/PB7/PD8、按键消抖、HSE 时钟、PLLQ=4、USART 与 DMA 配置均未改变。频率分量仍限 10～500 kHz，因此同时包含 H1～H5 时基频须为 10～100 kHz。
- ARM Compiler 5.06 update 5 编译 35 个源文件、链接及 HEX 生成通过，0 条警告。HEX 记录校验、初始栈和复位向量检查通过；未烧录。
- 内存：CCM 65536/65536、SRAM1 93976/114688、SRAM2 16384/16384、备份 SRAM 748/4096 字节；未溢出。程序大小 Code=49016、RO-data=131352、RW-data=200、ZI-data=176444。
- 合成信号验证：实际 FFT.c 及提取的实际串口发送函数在本机测试程序中通过 921 项检查、0 失败。覆盖两种模式、1/3/5 分量、10/15.5/40.5/100 kHz 基频、非 0° 基波、幅值重排、缺失 H2/H4、峰峰值/有效值重建、0°/360° 边界及五组校准发送。测试使用本机三角函数/RFFT 替代 CMSIS 运算，不代表实板误差或运行速度已验证。
- 本次产物：EIDE/build/BoardTesting/harmonics5_20261203_224841/；包含 BoardTesting.axf、BoardTesting.hex、BoardTesting.map、build.log、build_manifest.json、changes.patch、hmi_control_audit.json 和 native_tests/results.json。修改前备份：docs/backups/harmonics5_20261203_224841/。
- 尚未验证：HMI 编辑与屏幕下载、实板测量精度及刷新、当前板卡频率/幅值/相位标定和 HSE 起振。保留既有 HSE 至少约 1.1 秒未就绪记录，不将编译通过视为起振或硬件已恢复。

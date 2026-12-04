# 接手说明

- 最新小调整：未使用行的 t_tagN.txt 发送空字符串，序号留空，三个数值保持清零；源码仅 SerialScreen/tjc_usart_hmi.c 一行。最新增量编译、链接与 HEX 校验通过，0 警告，产物 EIDE/build/BoardTesting/blank_harmonic_labels_20261204_173039/，备份 docs/backups/blank_harmonic_labels_20261204_173039/，未烧录或提交。
- 本次截图参数理想 Upp=187.917982 mV、Urms=45 mV；图片 H1/H3/H5 测量值可重建约178.948 mV/44.221 mV，接近屏幕178.927 mV/44.215 mV，提示漏 H9。未取得 ADC 原始帧，实板残余误差与频率标定仍需复测，不能直接承诺新固件达到理想值。
- 最新用户要求：五行显示“基波＋四个实际测得的谐波”，基波第一行，其余按真实阶次升序；不要求谐波连续。例如本次输入 H1/H3/H5/H9 后显示 H1、H3、H5、H9、空白，空行标签留空，所有数值清零。基波相位仍固定 0.00°，公式 θn=wrap[0,360)(φn−nφ1)，不新增参考线或 PA1/TIM2。
- FFT.c 在分量校准后按谐波阶次找到基波，再计算 every_peak_phase_deg；基波不一定是数组下标 0。every_peak_phase_rad 保留帧初相位用于原有波形重建，不能把它也直接归零后再重复扣除基波。
- fft_result_t 的角度字段沿用 every_peak_phase_deg，语义已更新为以基波归零的相对相位。CAL/ACAL 的相位字段仍为帧初相位 rad，调试时不要混淆。常规模式沿用原相位校准，抗干扰模式相位校准仍待实测。
- 串口屏控件名仍为 t_tag0～4、x_freq0～4、x_amp0～4、x_phase0～4，但后缀是显示行号，不再固定代表谐波阶次。发送函数按实际阶次排列已测分量，动态设置 t_tag；空行序号留空并清零数值。频率 kHz、峰值幅值 mV 三位小数，相对相位两位小数；页面和重测机制保持。
- 上一轮高次谐波修复的源码增量仅 FFT/FFT.c 与 SerialScreen/tjc_usart_hmi.c，改前备份 docs/backups/higher_harmonics_20261204_172051/（包含此前未提交的相位归零版本）。已修复 FFT_SelectHarmonicComponents 中提前网格取整造成 H9 被误排除；阶次匹配用未取整的校准频率，不是扩大容差或修改标定系数。
- 上一轮高次谐波固件及完整回归记录在 EIDE/build/BoardTesting/higher_harmonics_20261204_172051/；ARMCC 5 编译 35 个源文件、链接与 HEX 校验通过，0 警告，合成检查 3115 项通过。Code=49156、RO-data=131348、RW-data=200、ZI-data=176444；SRAM1 93976/114688、备份 SRAM 748/4096 字节，CCM 64 KiB 与 SRAM2 16 KiB 仍用满。ADC DMA 缓冲区不能迁入 CCM。
- 当前目录已是 Git 仓库，分支 main，保留用户原有撤销提交 ab9cf81；相位归零更新和本次高次谐波修复均未提交或推送。GitHub main 的原版发布任务此前已完成，不要顺带上传当前工作区。
- HMI 背景图 6 的五行四列 SVG/PNG 在 docs/image/6_h1_h5_phase.svg/.png，标题“相位/°”。本次不改 HMI 文件；需确保 t_tag0～4 能覆盖背景原标签，实板检查动态 H9 和空行序号留空无旧文字残留。
- 保留模式/阻抗独立控制：上电常规模式且已匹配，PB7/PD8 亮、PB6 灭。模式仅由串口屏 cg/kgr 控制；PA0 仅切阻抗匹配，30 ms 非阻塞消抖、按住不重复。已匹配倍率 1.0、未匹配 0.5；切模式不能覆盖该倍率。
- 硬件 PA0/PC4/PC5 有外部上拉及电容，保持 GPIO_NOPULL。PB6/PB7/PD8 低电平亮。时钟为 HSE 8 MHz、M/N/P/Q=4/168/2/4、SYSCLK 168 MHz，不要自动改 Q=7。USART1 921600、USART2/6 115200，保留 DMA 和 TIM8 配置。
- 未烧录或实板运行。频率/幅值/相位标定、HSE 起振、运行速度及屏幕显示待实测；既有 HSE 至少约 1.1 秒未就绪记录保留。源 .ioc 与部分源码参数仍有漂移，不要直接覆盖当前配置。FIR 未被主流程使用，DDS 初始化仍注释。

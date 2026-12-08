# 接手说明

- **最新固件与复测结果（2026-12-08）**。板上运行 `EIDE/build/BoardTesting/phase_recalibrated_latest_20261208/BoardTesting.hex`。旧 Flash、旧 FFT.c、读回及第 5/8 组记录在该目录 `deployment_20261208_163222_480122/`。第 8 组 32/32 达标。第 5 组两批结果汇总在 `G05_retest_combined.json`，共 62/64 窗达标，源当前为第 5 组。

- **相位重校最终固件及验收（2026-12-08）**。板上运行 `EIDE/build/BoardTesting/phase_recalibrated_g05_recovery_20261208/BoardTesting.hex`，对应 `deployment_20261208_155332_043850/` 的备份和读回。8 组计划、各批数据和 `acceptance_summary.json` 在 `docs/calibration16_records/phase_recalibration_20261208/`。第 5 组精度仍有超差。第 6～8 组独立测量已完成，输入现为第 8 组。

- **网页实例保存方式（2026-12-08）**：实例数据继续使用 localStorage 键 `harmonic-output-calculator-custom-presets`，旧版行级保存数据仍可载入。新实例由页面按钮命名创建，当前自定义实例通过“重新保存”或 Ctrl+S 按原 id 更新；默认/内置实例首次保存会提示另存名称。保存包含全部谐波行（含不参与计算行）、偏置、阻抗、显示单位及波形/频谱/扫描设置；名称旁 `*` 由当前配置与载入/保存时快照比较。原参数表保存开关与名称列已移除。重命名通过按钮或选中当前名称后 F2 打开同一命名弹窗，仅持久化自定义实例的名称；默认/内置实例重命名会另存当前配置。Ctrl+Z/Ctrl+Y 使用页面内存中的配置历史，同一输入框一次连续编辑合并为一步，保存保留历史、载入实例重置历史；撤销后新编辑清除恢复分支，未保存标记仍以最近保存点判断。

- **分量页新固件已上板并复测（2026-12-08）**。运行固件为 `EIDE/build/BoardTesting/component_page_measured_data_20261208/BoardTesting.hex`。旧 Flash 备份及验收记录位于该目录下 `deployment_20261208_144240_430022/`，新版读回覆盖的 187592 字节一致。实板复测的窗口低一致性诊断保留，USART6 已发送五行当前测量值。

- **常规相位窗口已烧录并验收（2026-12-08）**：板上运行 `EIDE/build/BoardTesting/conventional_phase_window_20261208/BoardTesting.hex`，复位后整片 512 KiB 读回，HEX 覆盖的 187632 字节全部一致。移植前源码备份在 `docs/backups/before_conventional_phase_window_20261208/`。旧 Flash 完整备份 `before_flash.bin`、部署回执、COM14 原始日志和验收明细在该固件目录的 `deployment_20261208_141834_141767/`。现有 25 kHz 配置的 32 窗通过逐阶 ≤1°，保持校准系数和 CAL v1 诊断，常规窗口通过 PCAL v1 上报。

- 最新工作状态（2026-12-08）：已完成当前板卡全频段（`10～500 kHz`）校准拟合、`5 mV` 弱分量下限放宽（`1.5f / 0.01f`）以及三阶段实板验收：第 5 组 `5 mV` 分量 8/8 帧稳定检出；`H1/H3/H5/H9` 非零相位（`0°/130°/30°/60°`）在抗干扰 `ACAL`（`Upp` 误差 `-0.334 mV`，相位误差 `<0.35°`）与常规 `CAL`（复测 `Upp` 误差 `-0.116 mV`，相位误差 `<1°`）均 100% 检出；`240 mVpp` 满量程 + `5 mV` `180°` 弱谐波连续 12 帧零饱和、`12/12` 稳定检出（`Upp=240.925 mV`，`H3=4.960 mV / 180.16°`）。已导出 17 批 126 帧 Excel 记录 `docs/calibration_records_20261208.xlsx`、更新 `readme.md`，并已备份主工程原未提交改动后将全部校准成果同步至桌面主工程目录 `D:/desktop/STM32/HAL/STM32F407VET6/BoardTesting`。按用户确认，`Core/Src/main.c` 仍开启 `CAL`/`ACAL` 串口 1 打印以待极端参数抽检，最终交付前再注释并重编烧录。
- 硬件调试备注：前级偏置模块必须保持输出在合理直流偏置（当前约 `610 mV`）；若跌至 `<100 mV`，负半周信号会触及 0 V 死区削波。另按用户确认，本板常规/抗干扰硬件链路固定不变，抗干扰模式独立宏已与常规模式对齐。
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

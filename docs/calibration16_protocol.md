# H1＋最多四个谐波的重新标定

状态：当前优先常规模式，常规启动＋CAL打印固件已烧录并验证，屏幕刷新开启，ACAL注释。用户最新明确正式输入须为H1＋1～4个谐波，阶次H2～H16，总分量2～5；每个有效分量仍在10～500 kHz内，总幅度目标50～250 mVpp。C001/C002及A001纯基波数据保留为诊断，正式多分量C003～C010及C009R2均各已采齐32条，频率初拟合已完成并改宏，幅相模型仍待覆盖后拟合；新固件已在XV-Link恢复连接后烧录验证，C009R频率通过；之后已重新接牢滤波器输入端51 Ω，C009R2幅度恢复，最高频段相位仍待拟合。

## 串口与接线

- USART1：921600 bit/s、8 数据位、无校验、1 停止位，无流控；PA9 为 TX，PA10 为 RX。
- 信号输入保持 PC2。电脑当前识别到 XV-Link CMSIS-DAP 及同一设备的虚拟串口 COM14。
- 串口读取走调试器的虚拟串口功能；SWD 调试连接本身不会转发 UART。必须确认 PA9 接到调试器串口 RX、双方共地；仅读取时无需连接 PA10。COM 号在重新插拔后可能变化。
- 串口屏使用 USART6（PC6=TX、PC7=RX，115200/8N1），模式/阻抗按键、采样率、时钟及电压倍率保持原逻辑。当前 main.c 中 USART1 校准调用已注释；重新启用采集时，常规为 CAL，抗干扰为 ACAL，每 16 个处理帧发送一行。
- 2026-12-04 已获准在 BoardTesting 内备份、修改并使用现有工具后台编译；之后单独获准并完成XV-Link后台烧录、复位和COM14读取。未操控图形界面，未安装或下载。
- 采集脚本 calibration16_capture.ps1 使用系统串口接口，只接收、不发送串口指令，DTR/RTS关闭。每次新建CSV和JSON至本目录的calibration16_records/；示例：`& .\docs\calibration16_capture.ps1 -PointId C002_CONV -FrameCount 32`。仍需另存已确认的信号源设置；采集超时会保留已有诊断记录并报告有效帧不足。

## 第2版 CSV

一行一个处理帧，ASCII，以 CRLF 结束。CAL 和 ACAL 字段完全相同，版本字段为 2。固定 76 列，序号从 0 开始；旧版 CAL/ACAL 解析器不可直接复用。

| 列序号 | 字段 | 单位与含义 |
| --- | --- | --- |
| 0 | record_type | CAL 或 ACAL |
| 1 | schema_version | 固定 2 |
| 2 | block_sequence | ADC 数据块序号，不要求连续；处理期间会丢弃来不及处理的块 |
| 3 | sample_rate_nominal_hz | 未乘 FFT 频率校准系数的名义采样率 |
| 4 | sample_rate_calibrated_hz | 乘现有系数后的采样率 |
| 5 | mode | 1 常规，2 抗干扰 |
| 6 | input_load_factor | 当前软件阻抗倍率：1.0 或 0.5 |
| 7 | voltage_scale | 阻抗倍率、总电压校准及抗干扰除数组合后的缩放 |
| 8 | valid | 1 表示已找到分量并联合拟合成功 |
| 9 | component_count | 当前入选的分量数，含基波 |
| 10 | fundamental_raw_hz | 联合拟合使用的连续基频，未乘频率校准系数，未作 500 Hz 网格取整 |
| 11 | fundamental_unsnapped_hz | 列10乘当前频率校准系数，未取整 |
| 12 | fundamental_frame_hz | 当前单帧基频，已经原网格取整 |
| 13 | fundamental_display_hz | 显示使用的平均基频 |
| 14 | vpp_frame_mv | 当前单帧重建峰峰值，含现有校准 |
| 15 | rms_frame_mv | 当前单帧交流有效值，含现有校准 |
| 16 | vpp_display_mv | 平滑后的显示峰峰值 |
| 17 | rms_display_mv | 平滑后的显示交流有效值 |
| 18 | dc_adc_fit_mv | ADC 输入端拟合的直流电平，包含模拟前端偏置，不等同于信号源偏置 |
| 19～68 | 五组分量 | 每组10列，按 H1、实际谐波阶次升序；未使用组全部0 |
| 69 | adc_min_mv | ADC 采样最小值 |
| 70 | adc_max_mv | ADC 采样最大值；列70−列69为采样峰峰值 |
| 71 | adc_mean_mv | 采样算术均值 |
| 72 | adc_ac_rms_mv | 直接去均值后的采样有效值，未作电压校准；有限帧可能不含整数周期 |
| 73 | saturated_count | 本帧采样≤2 mV 或≥3298 mV 的点数 |
| 74 | dma_overrun_count | DMA 软件来不及处理而丢弃的块累计数，不是串口丢行计数 |
| 75 | adc_error_code | ADC/DMA 错误位 |

第 r 组起始列为 19＋10r，r=0～4：

| 组内偏移 | 字段 | 含义 |
| --- | --- | --- |
| 0 | harmonic_order | 实际阶次 n |
| 1 | frequency_raw_hz | n×未校准连续基频；由谐波约束确定，并非各谐波独立测频 |
| 2 | frequency_calibrated_hz | 当前显示链路中的分量频率 |
| 3 | amplitude_raw_peak_mv | ADC 联合拟合峰值幅度，未乘电压倍率及幅度校准 |
| 4 | amplitude_frame_peak_mv | 当前单帧校准后峰值幅度 |
| 5 | amplitude_display_peak_mv | 当前平滑后的显示峰值幅度 |
| 6 | phase_raw_rad | 校准前、以当前采样帧为零点的正弦初相位，rad |
| 7 | relative_phase_raw_deg | 校准前 θn=wrap[0,360)(φn−nφ1)，度 |
| 8 | phase_calibrated_rad | 现有校准后的帧初相位，rad，供波形重建使用 |
| 9 | relative_phase_calibrated_deg | 当前显示相对相位，度；H1固定0 |

“raw”是旧软件幅相校准及总电压缩放前的拟合量，不是未经 ADC 标称参考电压换算的整数码。频率候选选择仍受现有校准、范围门限及谱线检测门限影响。valid=0、分量缺失或出现饱和的帧保留作诊断，不直接作为拟合样本。

不能把旧版“校准幅度÷总缩放”当作完全未校准幅度，旧多项式校准仍残留在其中；第2版直接保存联合拟合的幅相，避免这一问题。未校准分量的重建 Upp/Urms 在主机按同一组原始幅相计算，不能将 ADC 采样峰峰值当作连续波形精确峰峰值。

## 每个测试点要记录的参考值

1. 测试编号、模式、阻抗灯状态/软件倍率、信号源输出负载显示设置（50 Ω或高阻）、实际终端与接线。软件倍率不是物理终端电阻。
2. 基频 f1，各分量阶次、每个分量幅值及其单位、基波起始相位与逐阶谐波相位设置、输出直流偏置。
3. 能取得时记录输入端实际总 Upp、交流 Urms、分量幅值与相位的参考测量值及仪器。仅按信号源设置值计算得到的是理想参考，拟合精度受信号源输出误差及负载影响。
4. 每点稳定后至少采集32个有效串口记录；先剔除切换后的稳定过程，幅度/频率用中位数与离散程度，相位采用圆周统计。
5. 当前实际谱线检出门限为max(2.5 mV峰值，最大谱线峰值的2%)。按用户最新选择，停止新增单分量≤5 mVpp测量，撤销未采集C092；后续正式点暂按各分量≥10 mVpp留出门限余量，仍需全分量逐帧验收。已有弱分量诊断保留，降低门限需另行确认和验证。

信号源按 mVpp 输入时，板端分量峰值为 A=Upp/2。正交整数谐波、零输入偏置时理想交流有效值为 sqrt(ΣA²/2)。总峰峰值必须按各分量幅相合成后求极值，不能直接相加分量峰峰值。现有界面 Urms 为交流有效值，不包含输入直流分量。

## 分阶段测量

## 正式输入约束与第一点

正式输入必须为H1加1～4个不同阶次谐波，谐波阶次为2～16，总分量数2～5；所有频率满足fn=n×f1且fn≤500 kHz。因此，至少含H2时基频上限250 kHz；含H16时基频上限31.25 kHz。先前纯H1的C001/C002及抗干扰A001记录保留作频率/增益诊断，不用于当前正式主拟合或验收，原CSV不变，元数据已标为single_tone_diagnostic。

首个正式点C003（已完成）：常规模式、已匹配、源负载50 Ω，源偏置0 V，无外加干扰。只启用H1和H2：

| 分量 | 频率 | 分量峰峰值 | 正弦相位 |
| --- | --- | --- | --- |
| H1 | 20 kHz | 100 mVpp | 0° |
| H2 | 40 kHz | 40 mVpp | 90° |

分量峰值应为50/20 mV，H2相对相位90°。以θ=2πf1t，理想x=50sinθ+20cos2θ，最大值35.625 mV、最小值−70 mV，总Upp=105.625 mV，交流Urms=sqrt((50²+20²)/2)=38.078866 mV；分量峰峰值之和140 mV不是合成峰峰值。设定完成后采集32条，除mode=1/倍率1.0/valid=1/无饱和和ADC错误外，还必须核对每帧实际阶次恰为H1/H2且频率与设定一致，不能把单H1帧计为该点正式样本。

C003已采齐32条有效H1/H2，文件calibration16_records/C003_CONV_H1H2_20261204_224949_466.csv及同名参考、_summary.json。旧校准均值Upp=104.975126 mV、交流Urms=37.805085 mV、H1/H2峰值49.635348/19.868991 mV，H2相位89.731191°（误差-0.268809°，圆周标准差0.226650°）。

正式C004（10/20 kHz）已采齐32条，文件calibration16_records/C004_CONV_H1H2_20261204_225429_971.csv及同名参考和_summary.json。旧校准均值Upp=105.342401 mV、交流Urms=37.965151 mV，H2相位89.931071°。

正式C005（50/100 kHz）已采32条。旧输出均值Upp=105.169654 mV、交流Urms=37.866221 mV，H2相位89.724673°，最大绝对误差0.793182°；本点达到用户确认的1°目标。

正式C006（100/200 kHz）已采32条。旧输出均值Upp=105.511687 mV、交流Urms=38.008963 mV、H2相位90.025327°，最大绝对误差0.623474°，本点满足1°目标。

正式C007（150/300 kHz）已采32条。旧输出均值Upp=105.602975 mV、交流Urms=38.054021 mV、H2相位89.894610°，最大相位误差0.615952°；相位满足1°目标。基频显示151.000 kHz，对150 kHz参考误差+1 kHz，尚未达到500 Hz目标；原始连续基频149986.890625 Hz供统一频率拟合。

正式C008（200/400 kHz）已采32条。旧输出均值Upp=105.521607 mV、交流Urms=38.017807 mV、H2相位90.209524°，最大相位误差0.742950°，本点相位满足1°目标；基频显示201.000 kHz，误差+1 kHz，仍须重新拟合频率。

C009（245/490 kHz）已采齐32条，旧系数下基频246.500 kHz、相位最大误差2.034790°，两项未达标；其CSV与_summary.json完整保留。

已获用户明确同意，仅将FFT/FFT.h频率宏1.005574改为1.000075246；幅度/相位系数保持。7个正式频率点224帧初拟合，训练连续频率最大残差11.083 Hz，留一频点最大17.217 Hz，仅为离线结果。新固件EIDE/build/BoardTesting/frequency_initial_20261204_232640/完整35源编译0警告、HEX通过，相关105项及2503项合成检查通过；H16非网格端点另列已知问题，不计已通过。

最新固件：EIDE/build/BoardTesting/frequency_output_20261206_144716/BoardTesting.hex，SHA256 dc036d11adcd4553699f804c481d67b567c5918bf11fbc7c894e0c98805f0ede；常规最终频率输出连续值修正已烧录校验并复位，C082运行核对8条通过。频率宏仍1.000075246，幅相系数保持；C083/C084低高幅端点频率各32条通过（H16最大33.625/0Hz，按打印精度），幅相目标及独立验收仍待完成。回执EIDE/build/BoardTesting/frequency_output_20261206_144716/runtime_validation.json。

当前端接已由用户确认：51 Ω仍通过SMA三通并在滤波器输入端，已接牢，未移到偏置输出/ADC输入前。复测幅度恢复原水平；后续保持该实际端接位置，源50 Ω显示设置、软件倍率1.0及实际51 Ω电阻分别记录。

最新C009R2已采32条，文件docs/calibration16_records/C009R2_TERM_CHECK_CONV_H1H2_20261205_144250_245.csv及同名JSON、_summary.json；CAL/mode=1/倍率1.0，H1/H2完整，无饱和和ADC错误。频率245000/490000 Hz；总Upp=105.467081 mV、交流Urms=37.917313 mV、H1/H2峰值49.795179/19.896743 mV，均恢复此前匹配时水平。32条内频率/幅度/RMS均达现有目标；H2相位均值90.895551°、最大绝对误差1.787933°，仍未达到1°，后续相位拟合处理。

前一批C009R约201 mVpp的异常幅度记录继续隔离，用户报告当时51 Ω端接可能接触不良；不用于幅相拟合。

最新正式点C010（500 kHz端点）已采32条：H1/H2=250/500 kHz、100/40 mVpp、0/90°，均CAL/mode=1/倍率1.0且双分量完整，无饱和或ADC错误。文件docs/calibration16_records/C010_CONV_H1H2_20261205_144539_814.csv及同名JSON、_summary.json；该配置未用于初始频率拟合，频率输出250000/500000 Hz，端点通过。Upp均值105.337766 mV、交流Urms37.873371 mV、H1/H2峰值49.753711/19.832940 mV；H2相位90.944147°、最大绝对误差1.639191°，相位仍未达到1°。

最新正式点C011（10 kHz＋总50 mVpp下限）已采32条：H1/H2=10/20 kHz、50/10 mVpp、0/90°，均CAL/mode=1/倍率1.0、H1/H2完整，无饱和或ADC错误。文件docs/calibration16_records/C011_CONV_LOW50_H1H2_20261205_145011_629.csv及同名JSON、_summary.json；旧幅相模型下Upp均值50.228927 mV、交流Urms18.107871 mV、H1/H2峰值25.113757/5.008507 mV。频率/幅度/RMS达目标，H2相位均值90.020308°、最大误差2.053375°、圆周标准差0.756650°，相位波动未达到1°。

新观测：C011弱H2峰值5 mV时，相位均值仅偏+0.020308°，但帧间标准差0.756650°、最大误差2.053375°。单一固定相位补偿不能消除随机波动；后续达到1°目标需评估相对相位圆周滤波/有效幅度范围并实测，不把平均误差达标当作全部帧达标。本轮未改算法。

最新正式点C012（10 kHz＋总250 mVpp上限）采齐32条：H1/H2=10/20 kHz、250/50 mVpp、0/90°；CAL/mode=1/倍率1.0，双分量完整，无ADC饱和或错误。本点所有已有目标均通过；Upp均值248.713526 mV（均值误差−1.286474、最大1.539764 mV），交流Urms89.655982 mV（均值误差−0.482799、最大0.558071 mV），H1/H2峰值124.357429/24.730865 mV；H2相位89.915273°（均值误差-0.084727°、最大0.589928°）。数据为docs/calibration16_records/C012_CONV_HIGH250_H1H2_20261205_145240_158.csv及同名JSON、_summary.json、_report.md。

最新正式点C013（100 kHz＋总250 mVpp）已采32条：H1/H2=100/200 kHz、250/50 mVpp、0/90°；CAL/mode=1/倍率1.0、双分量完整，无饱和或ADC错误，另丢弃1条非协议格式行。本点各项通过：Upp均值248.605966 mV，交流Urms89.636471 mV，H1/H2峰值124.303641/24.859504 mV；H2相位90.102569°，最大相位误差0.458794°。文件docs/calibration16_records/C013_CONV_HIGH250_MID_H1H2_20261205_145547_461.csv及同名JSON、_summary.json、_report.md。

最新正式点C014（250/500 kHz＋总250 mVpp极端组合）采齐32条：H1/H2=250/500 kHz、250/50 mVpp、0/90°；CAL/mode=1/倍率1.0、双分量完整，无饱和或ADC错误。频率/总Upp/交流RMS/H2幅值通过；H1峰值均值123.885736 mV，对125 mV误差−1.114264 mV、最大1.277802 mV，超1 mV目标；H2相位90.900613°、最大误差1.424446°，超1°目标。总Upp247.782338 mV、交流Urms89.327615 mV。文件docs/calibration16_records/C014_CONV_HIGH250_HIGH_H1H2_20261205_150039_816.csv及同名JSON、_summary.json、_report.md。

最新正式点C015（250/500 kHz＋总50 mVpp极端组合）采齐32条：H1/H2=250/500 kHz、50/10 mVpp、0/90°；CAL/mode=1/倍率1.0，H1/H2完整，无饱和或ADC错误。频率、幅度和交流RMS通过；Upp均值50.133855 mV、Urms18.079165 mV、H1/H2峰值25.062362/5.057634 mV。H2相位91.238668°，均值偏差+1.238668°、最大误差3.316917°、圆周标准差1.147910°，相位未达1°。数据docs/calibration16_records/C015_CONV_LOW50_HIGH_H1H2_20261205_150420_952.csv及同名JSON、_summary.json、_report.md。

最新正式点C016（100/200 kHz＋总50 mVpp）采齐32条：H1/H2源幅度50/10 mVpp、相位0/90°；CAL/mode=1/倍率1.0，双分量完整，无饱和或ADC错误。频率、幅度和交流RMS通过：Upp均值50.231503 mV、Urms18.114874 mV、H1/H2峰值25.114638/5.054286 mV；H2相位90.284930°，最大误差1.844872°、圆周标准差0.865550°，未达1°。数据docs/calibration16_records/C016_CONV_LOW50_MID_H1H2_20261205_150815_363.csv及同名JSON、_summary.json、_report.md。

六个幅度边界组合已完成采集，后续进入谐波阶次与相位覆盖；新幅相模型和相位稳定性处理仍未完成。
最新正式点C017已通过完整复采收齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，相位均0°；每条五分量完整、无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度通过，Upp均值139.351028 mV、Urms35.113096 mV；H2～H5最大圆周误差分别1.077576°、1.343628°、1.963959°、2.302521°，均未达1°。正式CSV为docs/calibration16_records/C017R_CONV_H1_H5_PHASE0_20261205_151819_949.csv，同名JSON、_summary.json和_report.md已保存；原C017的11条不完整记录隔离保留。幅相新系数尚未拟合。

最新正式点C018已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均1°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值139.423024 mV、Urms35.127441 mV；H2～H5最大圆周误差分别1.030121°、1.503357°、1.601166°、2.066650°。未通过项：h2_relative_phase_deg,h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C018_CONV_H1_H5_PHASE1_20261205_152249_154.csv，同名JSON、_summary.json和_report.md已保存。幅相新系数尚未拟合。

最新正式点C019已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均45°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值135.772443 mV、Urms35.088000 mV；H2～H5最大圆周误差分别0.701050°、1.267052°、1.772850°、1.596191°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C019_CONV_H1_H5_PHASE45_20261205_152739_284.csv，同名JSON、_summary.json和_report.md已保存。幅相新系数尚未拟合。

最新正式点C020已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均90°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值125.931482 mV、Urms35.132287 mV；H2～H5最大圆周误差分别0.690399°、1.165558°、1.996002°、2.671387°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C020_CONV_H1_H5_PHASE90_20261205_153147_827.csv，同名JSON、_summary.json和_report.md已保存。幅相新系数尚未拟合。

最新正式点C021已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均135°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值110.523196 mV、Urms35.170614 mV；H2～H5最大圆周误差分别0.904068°、1.412369°、1.935089°、2.293945°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C021_CONV_H1_H5_PHASE135_20261205_153611_438.csv，同名JSON、_summary.json和_report.md已保存。幅相新系数尚未拟合。

最新正式点C022已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均180°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值105.362718 mV、Urms35.184908 mV；H2～H5最大圆周误差分别0.864365°、1.061783°、1.650513°、2.023438°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C022_CONV_H1_H5_PHASE180_20261205_154030_665.csv，同名JSON、_summary.json和_report.md已保存。幅相新系数尚未拟合。

最新正式点C023已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均225°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值110.541743 mV、Urms35.156043 mV；H2～H5最大圆周误差分别0.765289°、1.383698°、1.695190°、1.895447°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C023_CONV_H1_H5_PHASE225_20261205_154505_093.csv，同名JSON、_summary.json和_report.md已保存。幅相新系数尚未拟合。

最新正式点C024已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均270°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值126.002800 mV、Urms35.149621 mV；H2～H5最大圆周误差分别0.927246°、1.157043°、1.454468°、2.212646°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C024_CONV_H1_H5_PHASE270_20261205_155027_717.csv，同名JSON、_summary.json和_report.md已保存。幅相新系数尚未拟合。

最新正式点C025已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均315°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值135.880885 mV、Urms35.115760 mV；H2～H5最大圆周误差分别0.897766°、1.630310°、1.800873°、2.136108°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C025_CONV_H1_H5_PHASE315_20261205_155449_067.csv，同名JSON、_summary.json和_report.md已保存。幅相新系数尚未拟合。

最新正式点C026已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1相位0°、H2～H5均359°；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值139.316353 mV、Urms35.108214 mV；H2～H5最大圆周误差分别0.989716°、1.588440°、1.670074°、2.180908°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg；正式CSV为docs/calibration16_records/C026_CONV_H1_H5_PHASE359_20261205_155905_560.csv，同名JSON、_summary.json和_report.md已保存。本批校准后相位未实际跨0°；幅相新系数尚未拟合。

最新正式点C027已采齐32条：H1～H5=20/40/60/80/100 kHz，源幅度80/30/30/30/30 mVpp，H1源相位0°、H2～H5源相位360°（等价0°）；每条五分量完整，无饱和或ADC错误。频率、总Upp、交流RMS和各分量幅度全部通过，Upp均值139.349848 mV、Urms35.110569 mV；H2～H5最大圆周误差分别0.862061°、1.355591°、1.854797°、2.107239°。未通过项：h3_relative_phase_deg,h4_relative_phase_deg,h5_relative_phase_deg。与C017R同配置平均相位差最大0.214401°；仅作重复性检查，不混入新幅相训练，不视作独立物理配置验收。数据docs/calibration16_records/C027_CONV_H1_H5_PHASE360_20261205_160551_875.csv及同名JSON、_summary.json、_report.md保留。H2～H5全部11个预定源相位点已采齐（352条、10个独立物理相位），不等同所有误差已达标；新幅相系数尚未拟合。

最新正式点C028已完成稳定复采：H1/H6/H7/H8/H9=20/120/140/160/180 kHz，源幅度80/30/30/30/30 mVpp，相位均0°。初批记录34条，含2条valid=0、分量数0的低交流有效值记录（3.433608/3.584300 mV），用户报告仅重设过0°相位但对应时间未知；初批全部保留作诊断、不参与拟合。保持设置后的C028R复采32条全部有效、五分量完整，无饱和或ADC错误，未再次出现无效标志。复采频率、总Upp、交流RMS和分量幅度全部通过；Upp均值133.106788 mV、Urms35.131446 mV；H6～H9相位最大圆周误差分别2.879272°、2.929688°、3.309387°、4.055267°。未通过项：h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。正式候选数据C028R_CONV_H1_H6_H7_H8_H9_PHASE0_STABILITY_20261205_161822_444.csv及同名JSON、_summary.json、_report.md均在docs/calibration16_records。幅相新系数尚未拟合。

最新正式点C029已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/1/1/1/1°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值133.250976 mV、Urms35.163484 mV。H6～H9最大相位圆周误差分别2.424927°、2.718140°、2.538788°、3.355682°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C029_CONV_H1_H6_H7_H8_H9_PHASE1_20261205_162606_180.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新正式点C030已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/45/45/45/45°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值132.397416 mV、Urms35.161563 mV。H6～H9最大相位圆周误差分别2.140717°、2.710571°、3.072392°、3.654732°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C030_CONV_H1_H6_H7_H8_H9_PHASE45_20261205_163401_976.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新正式点C031已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/90/90/90/90°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值135.903747 mV、Urms35.173948 mV。H6～H9最大相位圆周误差分别2.327637°、2.753357°、2.887909°、3.455185°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C031_CONV_H1_H6_H7_H8_H9_PHASE90_20261205_163805_915.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新正式点C032已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/135/135/135/135°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值138.186162 mV、Urms35.178262 mV。H6～H9最大相位圆周误差分别2.552032°、2.408813°、3.221313°、3.489990°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C032_CONV_H1_H6_H7_H8_H9_PHASE135_20261205_164309_175.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新正式点C033已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/180/180/180/180°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值138.806924 mV、Urms35.145128 mV。H6～H9最大相位圆周误差分别2.348511°、2.693115°、3.006897°、3.615509°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C033_CONV_H1_H6_H7_H8_H9_PHASE180_20261205_164746_158.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新正式点C034已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/225/225/225/225°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值138.179216 mV、Urms35.170796 mV。H6～H9最大相位圆周误差分别2.191467°、2.820877°、2.910461°、3.016647°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C034_CONV_H1_H6_H7_H8_H9_PHASE225_20261205_165102_278.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新正式点C035已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/270/270/270/270°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值135.956603 mV、Urms35.182146 mV。H6～H9最大相位圆周误差分别2.685089°、3.411438°、3.093567°、4.140198°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C035_CONV_H1_H6_H7_H8_H9_PHASE270_20261205_165530_533.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新正式点C036已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/315/315/315/315°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值132.345076 mV、Urms35.159590 mV。H6～H9最大相位圆周误差分别2.654144°、3.611755°、3.203979°、3.964478°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C036_CONV_H1_H6_H7_H8_H9_PHASE315_20261205_165935_981.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新正式点C037已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/359/359/359/359°。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值133.127361 mV、Urms35.152557 mV。H6～H9最大相位圆周误差分别1.821686°、2.305511°、2.600098°、2.879028°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C037_CONV_H1_H6_H7_H8_H9_PHASE359_20261205_170314_347.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。

最新端点检查点C038已采32条，32条有效、0条无效，阶次[1,6,7,8,9]完整且无饱和或ADC错误。H1/H6/H7/H8/H9=20/120/140/160/180 kHz、80/30/30/30/30 mVpp，源相位0/360/360/360/360°（相对参考归一化为0°）。频率、总Upp、交流RMS和分量幅度全部通过；Upp均值133.136482 mV、Urms35.161261 mV。H6～H9最大相位圆周误差分别1.895142°、2.905029°、3.052490°、3.657593°；未通过项h6_relative_phase_deg,h7_relative_phase_deg,h8_relative_phase_deg,h9_relative_phase_deg。数据docs/calibration16_records/C038_CONV_H1_H6_H7_H8_H9_PHASE360_20261205_170808_241.csv及同名JSON、_summary.json和_report.md已保存，新幅相系数尚未拟合。 与C028R同配置平均相位差最大0.173750°，仅作端点重复性检查、不参与训练。H6～H9全部11个源相位设置共352条已采齐（10个不同物理相位），不等同各项误差全部达标。

最新C039已采32条，均有效、H1/H10/H11/H12/H13阶次完整，无饱和或ADC错误；但幅度参考待核实。原计划20/200/220/240/260 kHz、80/30/30/30/30 mVpp、相位均0°，总Upp参考138.224066 mV；实测总Upp271.139981 mV、Urms69.334259 mV，约为计划1.961597/1.961069倍。软件倍率均1.0，原始ADC交流有效值也约增为前批1.960520倍。用户已回复“需要重新核对幅度或端接”。整批隔离诊断，不参与拟合、不作参考已确认的误差验收；不推进1°相位。数据docs/calibration16_records/C039_CONV_H1_H10_H11_H12_H13_PHASE0_20261205_191715_053.csv及同名JSON、_summary.json、_report.md保留。未改固件或系数。

最新C039R已完成幅度/端接核对后复测：32条记录、32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、相位均0°，阶次完整，无饱和或ADC错误。幅度恢复，Upp均值137.816859 mV（参考138.224066 mV）、Urms35.206444 mV；原始ADC交流有效值34.838848 mV。频率、幅度和RMS全部通过；H10～H13最大相位误差分别2.931549°、3.236206°、3.677338°、3.971954°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C039R_CONV_H1_H10_H11_H12_H13_PHASE0_20261205_192049_214.csv及同名JSON、_summary.json、_report.md已保存。原C039约1.96倍幅度批次仍隔离，具体异常原因未确认，新幅相系数尚未拟合。

最新正式点C040已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/1/1/1/1°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值137.837216 mV、Urms35.202892 mV；H10～H13最大相位误差分别3.451050°、3.682251°、4.203613°、4.637207°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C040_CONV_H1_H10_H11_H12_H13_PHASE1_20261205_192411_253.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C041已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/45/45/45/45°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值137.536814 mV、Urms35.213107 mV；H10～H13最大相位误差分别3.296677°、3.532959°、4.012432°、4.366573°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C041_CONV_H1_H10_H11_H12_H13_PHASE45_20261205_192742_529.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C042已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/90/90/90/90°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值137.849077 mV、Urms35.190202 mV；H10～H13最大相位误差分别4.208618°、4.565186°、5.195312°、5.564087°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C042_CONV_H1_H10_H11_H12_H13_PHASE90_20261205_192944_565.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C043已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/135/135/135/135°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值138.879193 mV、Urms35.189183 mV；H10～H13最大相位误差分别3.650085°、3.995483°、5.117188°、4.790649°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C043_CONV_H1_H10_H11_H12_H13_PHASE135_20261205_193117_860.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C044已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/180/180/180/180°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值139.372293 mV、Urms35.210161 mV；H10～H13最大相位误差分别3.257568°、4.516174°、4.336060°、4.876953°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C044_CONV_H1_H10_H11_H12_H13_PHASE180_20261205_193254_043.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C045已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/225/225/225/225°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值138.870768 mV、Urms35.190037 mV；H10～H13最大相位误差分别3.676727°、4.123291°、4.602783°、4.684814°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C045_CONV_H1_H10_H11_H12_H13_PHASE225_20261205_193439_299.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C046已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/270/270/270/270°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值137.712091 mV、Urms35.160013 mV；H10～H13最大相位误差分别3.679260°、4.489014°、4.748535°、5.075684°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C046_CONV_H1_H10_H11_H12_H13_PHASE270_20261205_193619_428.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C047已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/315/315/315/315°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值137.487037 mV、Urms35.200971 mV；H10～H13最大相位误差分别3.491882°、3.900391°、4.069580°、4.275146°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C047_CONV_H1_H10_H11_H12_H13_PHASE315_20261205_193924_610.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C048已采32条，32条有效、0条无效，H1/H10/H11/H12/H13=20/200/220/240/260 kHz、80/30/30/30/30 mVpp、源相位0/359/359/359/359°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值137.628458 mV、Urms35.167211 mV；H10～H13最大相位误差分别3.532684°、4.071381°、4.971985°、4.763672°。未通过项h10_relative_phase_deg,h11_relative_phase_deg,h12_relative_phase_deg,h13_relative_phase_deg；数据docs/calibration16_records/C048_CONV_H1_H10_H11_H12_H13_PHASE359_20261205_194108_270.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新端点C049共33条记录，其中32条有效、1条无效，32条有效记录完整识别H1/H10/H11/H12/H13；源频率20/200/220/240/260 kHz、幅度80/30/30/30/30 mVpp、H1相位0°且H10～H13源相位360°（相对参考归一化0°）。无饱和或ADC错误。无效输出valid=0且分量数0、ADC交流有效值约3.12 mV，原因未确认，完整保留。本点只作同配置重复性和归一化检查，不参加训练；数据docs/calibration16_records/C049_CONV_H1_H10_H11_H12_H13_PHASE360_20261205_194255_358.csv及同名JSON、_summary.json、_report.md保留。H10～H13全部11个源相位设置共352条有效记录已采齐（10个不同物理相位），含无效输出的原始记录353条；不等同误差已全部达标，新幅相系数尚未拟合。

最新正式点C050已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/0/0/0°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值129.215846 mV、Urms33.504834 mV；H14～H16最大相位误差分别5.339844°、5.824463°、5.687500°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C050_CONV_H1_H14_H15_H16_PHASE0_20261205_194743_043.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C051已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/1/1/1°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值129.288336 mV、Urms33.525577 mV；H14～H16最大相位误差分别5.059235°、5.231812°、5.483185°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C051_CONV_H1_H14_H15_H16_PHASE1_20261205_195035_237.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C052已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/45/45/45°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值129.363361 mV、Urms33.577001 mV；H14～H16最大相位误差分别3.841309°、4.516350°、4.528137°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C052_CONV_H1_H14_H15_H16_PHASE45_20261205_195215_273.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C053已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/90/90/90°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值129.001325 mV、Urms33.587023 mV；H14～H16最大相位误差分别5.300293°、5.804199°、6.803467°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C053_CONV_H1_H14_H15_H16_PHASE90_20261205_195353_393.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C054已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/135/135/135°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值128.206842 mV、Urms33.545864 mV；H14～H16最大相位误差分别6.159912°、6.825684°、6.891357°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C054_CONV_H1_H14_H15_H16_PHASE135_20261205_195512_117.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C055已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/180/180/180°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值127.518144 mV、Urms33.539020 mV；H14～H16最大相位误差分别4.276428°、5.496582°、4.988770°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C055_CONV_H1_H14_H15_H16_PHASE180_20261205_195634_766.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C056已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/225/225/225°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值128.195664 mV、Urms33.562968 mV；H14～H16最大相位误差分别5.365662°、5.567505°、5.681885°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C056_CONV_H1_H14_H15_H16_PHASE225_20261205_195800_233.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C057已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/270/270/270°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值128.784329 mV、Urms33.539596 mV；H14～H16最大相位误差分别5.625244°、5.764893°、6.809326°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C057_CONV_H1_H14_H15_H16_PHASE270_20261205_195927_076.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C058已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/315/315/315°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值129.139409 mV、Urms33.531120 mV；H14～H16最大相位误差分别5.204224°、5.167114°、5.582520°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C058_CONV_H1_H14_H15_H16_PHASE315_20261205_200051_175.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C059已采32条，32条有效、0条无效，H1/H14/H15/H16=20/280/300/320 kHz、80/30/30/30 mVpp、源相位0/359/359/359°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值129.272068 mV、Urms33.516544 mV；H14～H16最大相位误差分别4.868042°、5.695007°、6.497375°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C059_CONV_H1_H14_H15_H16_PHASE359_20261205_200216_016.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新端点C060采32条记录，32条有效、0条无效；有效记录H1/H14/H15/H16完整，第5槽全零，源频率20/280/300/320 kHz、幅度80/30/30/30 mVpp，H1相位0°、H14～H16源相位360°（相对参考0°）。本点仅作与C050同配置的端点重复性和归一化检查，不参与训练。数据docs/calibration16_records/C060_CONV_H1_H14_H15_H16_PHASE360_20261205_200439_783.csv及同名JSON、_summary.json、_report.md保留。20kHz基频下四个阶次组的预定相位设置已采齐（每组352条有效记录，0°/360°物理等价），不代表全范围校准或误差验收已完成；新幅相系数尚未拟合，接下来覆盖其他频率及极端组合。

最新正式点C061已采32条，32条有效、0条无效，H1/H14/H15/H16=30/420/450/480 kHz、80/30/30/30 mVpp、源相位0/0/0/0°，阶次完整，无饱和或ADC错误。幅度保持正常，频率、幅度和RMS全部通过，Upp均值129.501400 mV、Urms33.583960 mV；H14～H16最大相位误差分别4.213745°、4.143738°、3.913330°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg；数据docs/calibration16_records/C061_CONV_H1_H14_H15_H16_F30K_PHASE0_20261205_201022_042.csv及同名JSON、_summary.json、_report.md保留，新幅相系数尚未拟合。

最新正式点C062已采32条，全部有效，基频30kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率30/420/450/480 kHz、幅度80/30/30/30 mVpp、相位0/90/90/90°，频率/幅度/RMS全部通过；总Upp均值129.017195 mV，交流Urms33.576814 mV。H14～H16最大相位误差分别4.895447°、5.149292°、5.476929°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C062_CONV_H1_H14_H15_H16_F30K_PHASE90_20261205_201803_672.csv及同名JSON、_summary.json、_report.md已保存；属于30kHz频率重复训练候选，新幅相系数尚未拟合。

最新正式点C063已采32条，全部有效，基频30kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率30/420/450/480 kHz、幅度80/30/30/30 mVpp、相位0/180/180/180°，频率/幅度/RMS全部通过；总Upp均值127.598862 mV，交流Urms33.539329 mV。H14～H16最大相位误差分别3.737732°、4.461914°、4.829529°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C063_CONV_H1_H14_H15_H16_F30K_PHASE180_20261205_202803_848.csv及同名JSON、_summary.json、_report.md已保存；属于30kHz频率重复训练候选，新幅相系数尚未拟合。

最新正式点C064已采32条，全部有效，基频30kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率30/420/450/480 kHz、幅度80/30/30/30 mVpp、相位0/270/270/270°，频率/幅度/RMS全部通过；总Upp均值128.791177 mV，交流Urms33.534693 mV。H14～H16最大相位误差分别4.201416°、4.727051°、4.429077°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C064_CONV_H1_H14_H15_H16_F30K_PHASE270_20261205_203016_694.csv及同名JSON、_summary.json、_report.md已保存；属于30kHz频率重复训练候选，新幅相系数尚未拟合。

最新正式点C065已采32条，全部有效，基频30kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率30/420/450/480 kHz、幅度80/30/30/30 mVpp、相位0/359/359/359°，频率/幅度/RMS全部通过；总Upp均值129.346868 mV，交流Urms33.528433 mV。H14～H16最大相位误差分别6.463135°、6.314697°、6.968506°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C065_CONV_H1_H14_H15_H16_F30K_PHASE359_20261205_203205_149.csv及同名JSON、_summary.json、_report.md已保存；属于30kHz频率重复训练候选，新幅相系数尚未拟合。

最新正式点C066已采32条，全部有效，基频10kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率10/140/150/160 kHz、幅度80/30/30/30 mVpp、相位0/0/0/0°，频率/幅度/RMS全部通过；总Upp均值129.786533 mV，交流Urms33.664247 mV。H14～H16最大相位误差分别7.913574°、8.043701°、8.593811°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C066_CONV_H1_H14_H15_H16_F10K_PHASE0_20261205_204705_970.csv及同名JSON、_summary.json、_report.md已保存；属于10kHz频率重复训练候选，新幅相系数尚未拟合。正式覆盖累计64组、2048条有效记录，诊断及额外复测另计。

最新正式点C067已采32条，全部有效，基频10kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率10/140/150/160 kHz、幅度80/30/30/30 mVpp、相位0/90/90/90°，频率/幅度/RMS全部通过；总Upp均值129.430548 mV，交流Urms33.718956 mV。H14～H16最大相位误差分别5.010498°、4.162598°、5.057373°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C067_CONV_H1_H14_H15_H16_F10K_PHASE90_20261205_205330_746.csv及同名JSON、_summary.json、_report.md已保存；属于10kHz频率重复训练候选，新幅相系数尚未拟合。正式覆盖累计65组、2080条有效记录，诊断及额外复测另计。

最新正式点C068已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率10/140/150/160 kHz、幅度80/30/30/30 mVpp、相位0/180/180/180°，频率/幅度/RMS全部通过；总Upp均值128.226663 mV，交流Urms33.738170 mV。H14～H16最大相位误差分别5.969971°、6.902832°、7.223877°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C068_CONV_H1_H14_H15_H16_F10K_PHASE180_20261205_205849_222.csv及同名JSON、_summary.json、_report.md已保存；属于10kHz频率重复训练候选，新幅相系数尚未拟合。正式覆盖累计66组、2112条有效记录，诊断及额外复测另计。

最新正式点C069已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率10/140/150/160 kHz、幅度80/30/30/30 mVpp、相位0/270/270/270°，频率/幅度/RMS全部通过；总Upp均值129.455551 mV，交流Urms33.733826 mV。H14～H16最大相位误差分别4.648438°、5.407715°、6.330078°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C069_CONV_H1_H14_H15_H16_F10K_PHASE270_20261205_210019_670.csv及同名JSON、_summary.json、_report.md已保存；属于10kHz频率重复训练候选，新幅相系数尚未拟合。正式覆盖累计67组、2144条有效记录，诊断及额外复测另计。

最新正式点C070已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率10/140/150/160 kHz、幅度80/30/30/30 mVpp、相位0/359/359/359°，频率/幅度/RMS全部通过；总Upp均值129.804466 mV，交流Urms33.673734 mV。H14～H16最大相位误差分别5.571838°、5.627655°、5.526642°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C070_CONV_H1_H14_H15_H16_F10K_PHASE359_20261205_210209_294.csv及同名JSON、_summary.json、_report.md已保存；属于10kHz频率重复训练候选，新幅相系数尚未拟合。正式覆盖累计68组、2176条有效记录，诊断及额外复测另计。

幅相离线初拟合已完成：64个不同源配置、2048帧，已排除纯基波诊断、异常原批、四组0°/360°物理重复及C009R2额外重复。幅度采用frequency_cubic，相位采用coupled_quartic；按整组配置交叉验证，全部为离线结果，新系数尚未应用到固件。155/194个谐波批次即使采用最优固定相位偏移仍无法使全部32条达到1°。报告docs/calibration16_records/amplitude_phase_fit_initial_20261205_211400_302987_report.md，机器数据同名JSON；可复现脚本docs/calibration16_fit_initial_after_C070.py。

最新正式点C071已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率10/140/150/160 kHz、幅度180/30/30/30 mVpp、相位0/180/180/180°，频率/幅度/RMS全部通过；总Upp均值218.030263 mV，交流Urms65.972939 mV。H14～H16最大相位误差分别3.838135°、3.882812°、4.265747°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C071_CONV_H1_H14_H15_H16_F10K_H1_180_PHASE180_20261205_212255_851.csv及同名JSON、_summary.json、_report.md已保存；属于基波强度对照训练候选；冻结初拟合已完成但截止C070，本批未用于拟合，新系数尚未应用。正式覆盖累计69组、2208条有效记录，诊断及额外复测另计。

最新正式点C072已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1,14,15,16]完整，第5槽全零，无饱和或ADC错误。源频率10/140/150/160 kHz、幅度20/30/30/30 mVpp、相位0/180/180/180°，频率/幅度/RMS全部通过；总Upp均值93.372074 mV，交流Urms19.709177 mV。H14～H16最大相位误差分别12.629761°、13.946930°、15.219330°。未通过项h14_relative_phase_deg,h15_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C072_CONV_H1_H14_H15_H16_F10K_H1_20_PHASE180_20261205_212742_952.csv及同名JSON、_summary.json、_report.md已保存；属于基波强度对照训练候选；冻结初拟合已完成但截止C070，本批未用于拟合，新系数尚未应用。正式覆盖累计70组、2240条有效记录，诊断及额外复测另计。

最新正式点C073已采32条有效记录（原始32条、不可用0条），基频20kHz、阶次[1, 3, 16]完整，未用槽[3, 4]全零，无饱和或ADC错误。源设置：H1=20 kHz/80 mVpp/0°，H3=60 kHz/40 mVpp/45°，H16=320 kHz/30 mVpp/225°。总Upp均值126.329094 mV、交流Urms33.185606 mV；未通过项h3_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C073_CONV_H1_H3_H16_F20K_MIXED_PHASE45_225_20261205_213216_255.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计71组、2272条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C074已采32条有效记录（原始32条、不可用0条），基频30kHz、阶次[1, 2, 5, 9, 16]完整，未用槽[]全零，无饱和或ADC错误。源设置：H1=30 kHz/145 mVpp/0°，H2=60 kHz/85 mVpp/45°，H5=150 kHz/60 mVpp/135°，H9=270 kHz/40 mVpp/225°，H16=480 kHz/30 mVpp/315°。总Upp均值241.638953 mV、交流Urms65.055951 mV；未通过项h5_relative_phase_deg,h9_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C074_CONV_H1_H2_H5_H9_H16_F30K_MIXED_HIGH_20261205_214431_498.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计72组、2304条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C075已采32条有效记录（原始32条、不可用0条），基频30kHz、阶次[1, 2, 5, 9, 16]完整，未用槽[]全零，无饱和或ADC错误。源设置：H1=30 kHz/29 mVpp/0°，H2=60 kHz/17 mVpp/45°，H5=150 kHz/12 mVpp/135°，H9=270 kHz/9 mVpp/225°，H16=480 kHz/8 mVpp/315°。总Upp均值50.972323 mV、交流Urms13.335635 mV；未通过项h2_relative_phase_deg,h5_relative_phase_deg,h9_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C075_CONV_H1_H2_H5_H9_H16_F30K_MIXED_LOW_20261205_214917_576.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计73组、2336条有效记录（含已有物理重复，诊断/额外复测另计）。

相位诊断已复现：C075两次8帧实板UART检查H16最大误差6.445526°、4.219727°，仍未达1°；16帧诊断另计。主机提取原函数的对照未支持大直流累加误差为主要原因；噪声/未建模能量仅为线索，目标CMSIS和原始ADC未回放，原因未定。报告docs/calibration16_records/diagnosis_after_C075/diagnosis_after_C075_20261205_222220_462139.md。

最新正式点C075R已采32条有效记录（原始32条、不可用0条），基频30kHz、阶次[1, 2, 5, 9, 16]完整，未用槽[]全零，无饱和或ADC错误。源设置：H1=30 kHz/29 mVpp/0°，H2=60 kHz/17 mVpp/45°，H5=150 kHz/12 mVpp/135°，H9=270 kHz/9 mVpp/225°，H16=480 kHz/8 mVpp/315°。总Upp均值51.393989 mV、交流Urms13.417353 mV；未通过项h2_relative_phase_deg,h5_relative_phase_deg,h9_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C075R_CONV_H1_H2_H5_H9_H16_F30K_MIXED_LOW_20261205_223319_080.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计73组、2336条有效记录（含已有物理重复，诊断/额外复测另计）。

已批准的3帧ADC读取完成（暂停224/211/202ms）且均恢复，随后UART2条记录验证继续运行。用户调好后C075R已32条完整复测并替换C075当前正式记录，旧批保留，总计仍73组2336条。调整前原始帧仅作诊断，原来准确源值与原因不能由复测反推；同样本单/双精度相位差最大0.005765°，噪声来源仍待分离。报告docs/calibration16_records/diagnosis_after_C075/raw_replay_after_C075R_20261205_224301_793970.md。

D076源输出关闭底噪诊断已收32条，均无检测分量、槽全零、无饱和/ADC错误；ADC交流RMS均值3.658582mV，ADC直流均值159.709798mV。valid=0是预期无信号标志，32条噪声记录均可用；不参加拟合、不计正式配置，总计仍73组2336条。报告docs/calibration16_records/D076_CONV_SOURCE_OFF_NOISE_20261206_125502_923_report.md。跨日偏置/累计计数/处理负载变化使旧源开/关比较不能视为严格单变量试验，噪声来源尚未确定。

D077隔离前端、PC2接地诊断已收32条，全部valid=0、槽全零、无ADC错误；观测交流RMS均值3.470833mV，ADC均值1.397188mV。32/32帧最小值0mV、带低端近轨标志，82.303%采样≤2mV；阈值计数不等于精确零码数。32条可作接地端点诊断，未削顶噪声样本0条，不能把该RMS视为未削顶ADC底噪或据此认定唯一噪声源。不参加拟合/相位验收，正式仍73组2336条；报告docs/calibration16_records/D077_CONV_PC2_GROUNDED_NOISE_20261206_130551_421_report.md。此次仅UART读取，无新暂停/固件操作。
D078已获用户“同意”并完成仅1帧4096点原始ADC读取：暂停214ms、读取/恢复均成功，随后UART2条确认mode1/倍率1.0/无ADC错误且序号前进；本次暂停授权已用完。接地原始帧交流RMS3.495278mV、最大30.615234mV，精确零码2697/4096；>10mV样点157个、连续段147个，三个mod3分组均值跨度0.161723mV，无单个固定分组主导的证据。低端截断使其不能作为未削顶底噪，物理原因仍未定；未改固件/复位/烧录，不参加拟合或正式统计，仍73组2336条。报告docs/calibration16_records/D078_CONV_PC2_GROUNDED_RAW_ADC_20261206_131225_971441_report.md，原始receipt位于docs/calibration16_records/diagnosis_after_C075/adc_snapshot_20261206_131225_971441/receipt.json。
D079外部电源模块/偏置/滤波整组断电诊断已收32条，用户确认关闭外部电源输入且保留共地，PC2仍接本地主控GND、滤波器输出隔离、主控/调试器继续供电。观测交流RMS均值3.237169mV（D077约3.470833mV），均值差-0.233664mV；波动仍明显且无重复A/B/A控制，来源未定。32/32帧最小值0mV、带低端标志，83.044%采样≤2mV；只作接地端点诊断，未削顶噪声样本0条，无ADC错误、分量槽全零。本次仅UART，无新暂停/固件操作，不计正式覆盖，仍73组2336条。报告docs/calibration16_records/D079_CONV_PC2_GROUND_MODULES_OFF_NOISE_20261206_132941_846_report.md。
D080打开指定外部组↔主控低压共地跳线后已收32条，PC2本地接地/主控调试器地/保护地保留，外部组断电、滤波器输出隔离、源输出关闭。观测交流RMS均值3.193144mV（D079约3.237169mV），波动仍在；全部帧最小值0mV、低端标志，84.443%采样≤2mV，不能当未削顶底噪或宣称全部外部地路径已隔离。无ADC错误、槽全零，仅UART、无新暂停，不计正式覆盖，仍73组2336条。源码/主机逐字节重演24576点未见明显PC2复用/倒序展开覆盖解释，未读取实时寄存器；来源未定。报告docs/calibration16_records/D080_CONV_PC2_GROUND_EXTERNAL_GND_OPEN_NOISE_20261206_133519_705_report.md。
源直流约束澄清：正式信号源直流偏置必须0V。原D081直连+0.200V仅为可选ADC隔离诊断，尚未执行，现撤下；D076已有32条实际链路无削顶底噪。前级偏置记录并固定，暂不调整；若更改，须复核削顶与原幅相校准。此决定不代表已解决噪声来源或逐帧1°误差。
最新正式点C076已采32条有效记录（原始32条、不可用0条），基频40kHz、阶次[1, 3, 7]完整，未用槽[3, 4]全零，无饱和或ADC错误。源设置：H1=40 kHz/80 mVpp/0°，H3=120 kHz/40 mVpp/135°，H7=280 kHz/30 mVpp/315°。总Upp均值128.108268 mV、交流Urms33.380733 mV；未通过项h3_relative_phase_deg,h7_relative_phase_deg。数据docs/calibration16_records/C076_CONV_H1_H3_H7_F40K_MIXED_PHASE135_315_20261206_135846_584.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计74组、2368条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C077已采32条有效记录（原始32条、不可用0条），基频40kHz、阶次[1, 3, 7]完整，未用槽[3, 4]全零，无饱和或ADC错误。源设置：H1=40 kHz/20 mVpp/0°，H3=120 kHz/40 mVpp/135°，H7=280 kHz/30 mVpp/315°。总Upp均值75.558371 mV、交流Urms19.148690 mV；未通过项h3_relative_phase_deg,h7_relative_phase_deg。数据docs/calibration16_records/C077_CONV_H1_H3_H7_F40K_WEAK_H1_PHASE135_315_20261206_140536_283.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计75组、2400条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C078已采32条有效记录（原始32条、不可用0条），基频40kHz、阶次[1, 3, 7]完整，未用槽[3, 4]全零，无饱和或ADC错误。源设置：H1=40 kHz/180 mVpp/0°，H3=120 kHz/40 mVpp/135°，H7=280 kHz/30 mVpp/315°。总Upp均值216.868041 mV、交流Urms65.925396 mV；未通过项row0_amplitude_frame_peak_mv,h3_relative_phase_deg,h7_relative_phase_deg。数据docs/calibration16_records/C078_CONV_H1_H3_H7_F40K_STRONG_H1_PHASE135_315_20261206_140945_709.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计76组、2432条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C079已采32条有效记录（原始32条、不可用0条），基频30kHz、阶次[1, 2, 9, 16]完整，未用槽[4]全零，无饱和或ADC错误。源设置：H1=30 kHz/100 mVpp/0°，H2=60 kHz/40 mVpp/90°，H9=270 kHz/30 mVpp/225°，H16=480 kHz/20 mVpp/45°。总Upp均值149.929287 mV、交流Urms40.041451 mV；未通过项h9_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C079_CONV_H1_H2_H9_H16_F30K_MIXED_PHASE90_225_45_20261206_141545_427.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计77组、2464条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C080已采32条有效记录（原始32条、不可用0条），基频30kHz、阶次[1, 2, 9, 16]完整，未用槽[4]全零，无饱和或ADC错误。源设置：H1=30 kHz/160 mVpp/0°，H2=60 kHz/64 mVpp/90°，H9=270 kHz/48 mVpp/225°，H16=480 kHz/32 mVpp/45°。总Upp均值239.352711 mV、交流Urms63.946213 mV；未通过项h9_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C080_CONV_H1_H2_H9_H16_F30K_MIXED_HIGH_20261206_142059_785.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计78组、2496条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C081已采32条有效记录（原始32条、不可用0条），基频30kHz、阶次[1, 2, 9, 16]完整，未用槽[4]全零，无饱和或ADC错误。源设置：H1=30 kHz/34 mVpp/0°，H2=60 kHz/14 mVpp/90°，H9=270 kHz/10 mVpp/225°，H16=480 kHz/7 mVpp/45°。总Upp均值51.458212 mV、交流Urms13.695210 mV；未通过项h2_relative_phase_deg,h9_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C081_CONV_H1_H2_H9_H16_F30K_MIXED_LOW_20261206_142538_658.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计79组、2528条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C082已采32条有效记录（原始32条、不可用0条），基频30kHz、阶次[1, 2, 5, 9, 16]完整，未用槽[]全零，无饱和或ADC错误。源设置：H1=30 kHz/20 mVpp/0°，H2=60 kHz/40 mVpp/45°，H5=150 kHz/30 mVpp/135°，H9=270 kHz/30 mVpp/225°，H16=480 kHz/30 mVpp/315°。总Upp均值99.191690 mV、交流Urms24.231696 mV；未通过项h2_relative_phase_deg,h5_relative_phase_deg,h9_relative_phase_deg,h16_relative_phase_deg。数据docs/calibration16_records/C082_CONV_H1_H2_H5_H9_H16_F30K_WEAK_H1_20261206_143214_009.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计80组、2560条有效记录（含已有物理重复，诊断/额外复测另计）。

C082五分量弱基波已采32条：H1/H2/H5/H9/H16=30/60/150/270/480kHz，20/40/30/30/30mVpp，0/45/135/225/315°。全部分量完整、无饱和或ADC错误，相位超标帧全部保留。源偏置0V、原链路/供电与前级偏置控制保持，正式80组2560条；本批未用于新拟合，无暂停/复位/固件更改。报告docs/calibration16_records/C082_CONV_H1_H2_H5_H9_H16_F30K_WEAK_H1_20261206_143214_009_report.md。
频率输出修正已按用户“同意”完成：仅在FFT.c原范围判定通过后，常规模式最终频率使用连续细化值，其他模式保留原逻辑；原CRLF及已有源码修改均保留。源码备份docs/backups/frequency_output_20261206_144716/，新构建EIDE/build/BoardTesting/frequency_output_20261206_144716/。ARMCC5完整35源零警告、五内存区未超限（代码+24字节，101个RAM数据符号地址/大小不变）；芯片512KiB备份与旧HEX的182228数据字节一致，烧录/校验/复位成功。C082设置下诊断8条CAL/mode1/倍率1.0、五分量完整、无饱和/ADC错误，运行核对通过，诊断不计正式覆盖，仍80组2560条；实板31.25/500kHz端点尚未测，1°相位及独立验收未通过。运行回执EIDE/build/BoardTesting/frequency_output_20261206_144716/runtime_validation.json。旧ADC快照脚本绑定旧构建，旧暂停授权0次；将来需按新map重新核对且另获具体暂停同意。
最新正式点C083已采32条有效记录（原始32条、不可用0条），基频31.25kHz、阶次[1, 16]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=31.25 kHz/44 mVpp/0°，H16=500 kHz/7 mVpp/359°。总Upp均值50.724698 mV、交流Urms15.716077 mV；未通过项h16_relative_phase_deg。数据docs/calibration16_records/C083_CONV_H1_H16_F31K25_ENDPOINT_LOW_PHASE359_20261206_145830_847.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计81组、2592条有效记录（含已有物理重复，诊断/额外复测另计）。

C083低幅频率端点已在新固件实测通过：32条均H1/H16完整、row2..row4全零、无饱和或ADC错误；H16频率最大误差33.625Hz≤500Hz，H16相位仍超1°，完整批次保留。正式81组2592条，源偏置0V、前级偏置控制保持，固件为frequency_output_20261206_144716。报告docs/calibration16_records/C083_CONV_H1_H16_F31K25_ENDPOINT_LOW_PHASE359_20261206_145830_847_report.md。结论仅覆盖低幅频率点，高幅C084及独立验收未完成。
最新正式点C084已采32条有效记录（原始32条、不可用0条），基频31.25kHz、阶次[1, 16]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=31.25 kHz/220 mVpp/0°，H16=500 kHz/30 mVpp/359°。总Upp均值246.682068 mV、交流Urms77.754996 mV；未通过项row0_amplitude_frame_peak_mv,h16_relative_phase_deg。数据docs/calibration16_records/C084_CONV_H1_H16_F31K25_ENDPOINT_HIGH_PHASE359_20261206_150633_210.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计82组、2624条有效记录（含已有物理重复，诊断/额外复测另计）。

C084高幅端点32条完整，频率检查通过；C083/C084已分别完成近50/250mVpp端点的实板频率检查，但C084的H1峰值幅度和H16相位仍超目标，完整批次保留。正式82组2624条，源偏置0V、前级偏置控制保持；无新暂停或固件修改。报告docs/calibration16_records/C084_CONV_H1_H16_F31K25_ENDPOINT_HIGH_PHASE359_20261206_150633_210_report.md。
截至C084扩展幅相离线拟合已完成：78个不同源配置2496帧（正式82组2624条，含4组物理重复），幅度初选frequency_cubic、相位初选coupled_quartic；184/231个非H1批次固定偏移误差下界>1°，仅固定系数不能完成逐帧1°。新参数未写入固件，独立实板验收未完成。报告docs/calibration16_records/amplitude_phase_refit_after_C084_20261206_151338_482518.md；机器数据同名JSON，复现脚本docs/calibration16_refit_after_C084.py；保留C070初拟合及参数专属历史角色。
最新正式点C085已采32条有效记录（原始32条、不可用0条），基频200kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=200 kHz/200 mVpp/0°，H2=400 kHz/6 mVpp/359°。总Upp均值199.577740 mV、交流Urms70.467082 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C085_CONV_H1_H2_F200K_WEAK_H2_6MVPP_PHASE359_20261206_152139_445.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计83组、2656条有效记录（含已有物理重复，诊断/额外复测另计）。

C085的32条均检出H1/H2（无H2缺失、无饱和/ADC错误），H2=6mVpp即3mV名义峰值，但逐帧相位仍超1°；正式83组2656条。已用截至C084扩展模型作离线预测，本点未参与该模型、也不是预留独立验收；新参数未应用。源偏置0V、前级偏置控制保持。报告docs/calibration16_records/C085_CONV_H1_H2_F200K_WEAK_H2_6MVPP_PHASE359_20261206_152139_445_report.md。
C086固定批次门限诊断已采原始32条、基波有效32条；H2检出1条、缺失31条，全部缺失帧保留、不补零相位或记通过。检出子集统计受门限筛选，不能代表整批相位准确度。无饱和/ADC错误0/0，仅UART、无新固件操作；诊断不拟合、不计正式覆盖，仍83组2656条。报告docs/calibration16_records/C086_CONV_H1_H2_F200K_WEAK_H2_5MVPP_PHASE359_20261206_152844_031_report.md。
C087固定批次门限诊断已采原始32条、基波有效32条；H2检出0条、缺失32条，全部缺失帧保留、不补零相位或记通过。检出子集统计受门限筛选，不能代表整批相位准确度。无饱和/ADC错误0/0，仅UART、无新固件操作；诊断不拟合、不计正式覆盖，仍83组2656条。报告docs/calibration16_records/C087_CONV_H1_H2_F200K_WEAK_H2_4MVPP_PHASE359_20261206_153808_206_report.md。
C088固定批次门限诊断已采原始32条、基波有效32条；H2检出32条、缺失0条，全部缺失帧保留、不补零相位或记通过。H2覆盖本批全部记录；检出完整性与相位误差分别记录，诊断不等于正式验收。饱和/ADC错误记录数0/0，仅UART、无新固件操作；诊断不拟合、不计正式覆盖，仍83组2656条。报告docs/calibration16_records/C088_CONV_H1_H2_F200K_WEAK_H2_10MVPP_PHASE359_20261206_154120_111_report.md。
C089固定批次门限诊断已采原始32条、基波有效32条；H2检出32条、缺失0条，全部缺失帧保留、不补零相位或记通过。H2覆盖本批全部记录；检出完整性与相位误差分别记录，诊断不等于正式验收。饱和/ADC错误记录数0/0，仅UART、无新固件操作；诊断不拟合、不计正式覆盖，仍83组2656条。报告docs/calibration16_records/C089_CONV_H1_H2_F20K_WEAK_H2_10MVPP_PHASE359_20261206_154547_573_report.md。
C090固定批次门限诊断已采原始32条、基波有效32条；H2检出32条、缺失0条，全部缺失帧保留、不补零相位或记通过。H2覆盖本批全部记录；检出完整性与相位误差分别记录，诊断不等于正式验收。饱和/ADC错误记录数0/0，仅UART、无新固件操作；诊断不拟合、不计正式覆盖，仍83组2656条。报告docs/calibration16_records/C090_CONV_H1_H2_F20K_WEAK_H2_6MVPP_PHASE359_20261206_154837_227_report.md。
C091固定批次门限诊断已采原始32条、基波有效32条；H2检出11条、缺失21条，全部缺失帧保留、不补零相位或记通过。检出子集统计受门限筛选，不能代表整批相位准确度。饱和/ADC错误记录数0/0，仅UART、无新固件操作；诊断不拟合、不计正式覆盖，仍83组2656条。报告docs/calibration16_records/C091_CONV_H1_H2_F20K_WEAK_H2_5MVPP_PHASE359_20261206_155124_666_report.md。
C092（H2=4mVpp）在采集前撤销：用户提出低于当前检出门限不应继续测量，采用跳过方案；本点未确认、未采集、正式增量0，原参考计划保留并标记withdrawn_before_execution。
当前后续测量规则：保持FFT_SIGNAL_MAG_MIN_MV=2.5mV峰值、FFT_SIGNAL_MAG_RELATIVE_MIN=0.02及现有固件；实际谱线门限为二者取大。停止新增≤5mVpp分量测量，5mVpp边界只保留既有门限诊断；后续正式配置暂按各分量≥10mVpp留余量，仍须检出完整性及逐帧幅相验收，不宣称1°目标已满足。历史CSV/诊断和冻结拟合不删除、不改角色。
最新正式点C093已采32条有效记录（原始32条、不可用0条），基频20kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=20 kHz/100 mVpp/0°，H2=40 kHz/20 mVpp/359°。总Upp均值106.489497 mV、交流Urms35.921307 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C093_CONV_H1_H2_F20K_H2_20MVPP_PHASE359_20261206_160607_675.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计84组、2688条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C094已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=10 kHz/51 mVpp/0°，H2=20 kHz/10.2 mVpp/90°。总Upp均值51.364427 mV、交流Urms18.503888 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C094_CONV_H1_H2_F10K_TOTAL51_PHASE90_20261206_161338_140.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计85组、2720条有效记录（含已有物理重复，诊断/额外复测另计）。

幅度中间矩阵进度：已采18/18组、576条，剩余0组；六个50/250mVpp端点已采齐。矩阵点亦在正式表，不重复计数；正式102组3264条。采齐不等于全部幅相目标通过。
剩余测量固定清单：原17组训练补点全部采齐544条，当前剩独立验收V001～V012共12组384条；先评估和冻结模型，再逐点确认源设置，V点不参与拟合。失败后必要修正/复测另计；原始记录、C096设置不符诊断及C096R替代关系保留。
最新正式点C095已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=10 kHz/75 mVpp/0°，H2=20 kHz/15 mVpp/90°。总Upp均值75.429858 mV、交流Urms27.186331 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C095_CONV_H1_H2_F10K_TOTAL75_PHASE90_20261206_165412_158.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计86组、2752条有效记录（含已有物理重复，诊断/额外复测另计）。

C096原批32条输入设置不符：用户确认H2实际15mVpp，预期20mVpp；全部原始记录保留作诊断，不拟合、不计正式覆盖，正式仍86组2752条。已纠正H2并稳定，重采C096R，同一矩阵槽位不增加剩余组数。

最新正式点C096R已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=10 kHz/100 mVpp/0°，H2=20 kHz/20 mVpp/90°。总Upp均值100.327471 mV、交流Urms36.163573 mV；未通过项无。数据docs/calibration16_records/C096R_CONV_H1_H2_F10K_TOTAL100_PHASE90_20261206_165853_352.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计87组、2784条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C097已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=10 kHz/150 mVpp/0°，H2=20 kHz/30 mVpp/90°。总Upp均值150.255846 mV、交流Urms54.164170 mV；未通过项无。数据docs/calibration16_records/C097_CONV_H1_H2_F10K_TOTAL150_PHASE90_20261206_170158_488.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计88组、2816条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C098已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=10 kHz/200 mVpp/0°，H2=20 kHz/40 mVpp/90°。总Upp均值200.618772 mV、交流Urms72.315825 mV；未通过项无。数据docs/calibration16_records/C098_CONV_H1_H2_F10K_TOTAL200_PHASE90_20261206_170501_447.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计89组、2848条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C099已采32条有效记录（原始32条、不可用0条），基频10kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=10 kHz/249 mVpp/0°，H2=20 kHz/50 mVpp/90°。总Upp均值249.817436 mV、交流Urms90.068926 mV；未通过项无。数据docs/calibration16_records/C099_CONV_H1_H2_F10K_TOTAL249_PHASE90_20261206_170641_810.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计90组、2880条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C100已采32条有效记录（原始32条、不可用0条），基频100kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=100 kHz/51 mVpp/0°，H2=200 kHz/10 mVpp/90°。总Upp均值51.664660 mV、交流Urms18.615755 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C100_CONV_H1_H2_F100K_TOTAL51_PHASE90_20261206_170824_036.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计91组、2912条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C101已采32条有效记录（原始32条、不可用0条），基频100kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=100 kHz/75 mVpp/0°，H2=200 kHz/15 mVpp/90°。总Upp均值75.799516 mV、交流Urms27.328234 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C101_CONV_H1_H2_F100K_TOTAL75_PHASE90_20261206_170949_280.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计92组、2944条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C102已采32条有效记录（原始32条、不可用0条），基频100kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=100 kHz/100 mVpp/0°，H2=200 kHz/20 mVpp/90°。总Upp均值100.612805 mV、交流Urms36.281120 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C102_CONV_H1_H2_F100K_TOTAL100_PHASE90_20261206_171124_760.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计93组、2976条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C103已采32条有效记录（原始32条、不可用0条），基频100kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=100 kHz/150 mVpp/0°，H2=200 kHz/30 mVpp/90°。总Upp均值150.467619 mV、交流Urms54.255875 mV；未通过项无。数据docs/calibration16_records/C103_CONV_H1_H2_F100K_TOTAL150_PHASE90_20261206_171300_609.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计94组、3008条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C104已采32条有效记录（原始32条、不可用0条），基频100kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=100 kHz/200 mVpp/0°，H2=200 kHz/40 mVpp/90°。总Upp均值200.072630 mV、交流Urms72.140820 mV；未通过项无。数据docs/calibration16_records/C104_CONV_H1_H2_F100K_TOTAL200_PHASE90_20261206_171426_695.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计95组、3040条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C105已采32条有效记录（原始32条、不可用0条），基频100kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=100 kHz/249 mVpp/0°，H2=200 kHz/50 mVpp/90°。总Upp均值248.900519 mV、交流Urms89.759372 mV；未通过项无。数据docs/calibration16_records/C105_CONV_H1_H2_F100K_TOTAL249_PHASE90_20261206_171543_888.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计96组、3072条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C106已采32条有效记录（原始32条、不可用0条），基频250kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=250 kHz/51 mVpp/0°，H2=500 kHz/10 mVpp/90°。总Upp均值51.422350 mV、交流Urms18.524453 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C106_CONV_H1_H2_F250K_TOTAL51_PHASE90_20261206_171720_312.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计97组、3104条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C107已采32条有效记录（原始32条、不可用0条），基频250kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=250 kHz/75 mVpp/0°，H2=500 kHz/15 mVpp/90°。总Upp均值75.408897 mV、交流Urms27.183068 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C107_CONV_H1_H2_F250K_TOTAL75_PHASE90_20261206_171852_582.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计98组、3136条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C108已采32条有效记录（原始32条、不可用0条），基频250kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=250 kHz/100 mVpp/0°，H2=500 kHz/20 mVpp/90°。总Upp均值100.216610 mV、交流Urms36.134111 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C108_CONV_H1_H2_F250K_TOTAL100_PHASE90_20261206_172021_444.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计99组、3168条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C109已采32条有效记录（原始32条、不可用0条），基频250kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=250 kHz/150 mVpp/0°，H2=500 kHz/30 mVpp/90°。总Upp均值149.804133 mV、交流Urms54.011708 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C109_CONV_H1_H2_F250K_TOTAL150_PHASE90_20261206_172320_767.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计100组、3200条有效记录（含已有物理重复，诊断/额外复测另计）。

最新正式点C110已采32条有效记录（原始32条、不可用0条），基频250kHz、阶次[1, 2]完整，未用槽[2, 3, 4]全零，无饱和或ADC错误。源设置：H1=250 kHz/200 mVpp/0°，H2=500 kHz/40 mVpp/90°。总Upp均值199.472967 mV、交流Urms71.915289 mV；未通过项h2_relative_phase_deg。数据docs/calibration16_records/C110_CONV_H1_H2_F250K_TOTAL200_PHASE90_20261206_175544_219.csv及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计101组、3232条有效记录（含已有物理重复，诊断/额外复测另计）。

C111已采32条完整记录，频率250/500kHz、源249/50mVpp、0/90°，无饱和/ADC错误；未通过项h2_relative_phase_deg。原始CSV及报告保留。正式102组3264条，训练采集完成；本点尚未用于本次重拟合，新系数未应用。
截至C111全训练离线拟合已完成：98配置3136帧，幅度模型frequency_cubic、相位模型coupled_quartic；193/251个非H1批次最优固定偏移仍不能让全帧≤1°。新参数未应用，独立验收12组384条尚未采集，当前需先诊断相位精度。报告docs/calibration16_records/amplitude_phase_refit_after_C111_20261206_180112_285639.md及同名JSON；复现docs/calibration16_refit_after_C111.py。C070/C084历史模型及数据角色保留。
阶段记录：C111后的弱基波/高次谐波原始诊断已在D113完成；下一步见已准备的1～2秒有效相位窗口方案，待算法与测量窗口变更确认。
C111原始诊断已完成：3次暂停228/208/227ms，三帧及8条恢复后UART均核对，主控恢复，剩余暂停授权0。单/双精度相位差<0.001°；DC预处理和频率微调影响小，模3额外模型仅解释<0.5%残余能量，Huber对高次谐波改善不一致，不能直接据此改固件。报告docs/calibration16_records/diagnosis_after_C111/diagnosis_after_C111.md；诊断不拟合/不计正式覆盖，正式102组3264条，V验收12组未采。
D113已完成32帧弱H1高次谐波诊断，暂停195～232ms/次，4条预检及两批各8条恢复UART正常；同类ADC抓取用户已授权不限次数，不再逐次询问。约99.6%去均值相位波动符合共同参考误差按阶次放大，H16单帧最大11.34°，单/双精度差<0.007°、联合频率优化和Huber均不能达1°。诊断不拟合/不计正式覆盖，正式102组3264条，V001～V012仍未采。报告docs/calibration16_records/diagnosis_after_C111/D113_weak_fundamental_diagnosis.md。
下一阶段：用户接受约1～2秒相位更新；有效长窗口相位方案已准备在docs/calibration16_phase_window_proposal_20261206.md，需明确同意算法及有效测量窗口变更后才能修改生产代码。保持原始4096点CAL及单帧幅度/频率统计，1°容差不放宽，相位验收拟用32个完整非重叠有效窗口，不能把显示平均或历史超标帧当通过；先主机原型/构建/map及耗时验证，再另行确认烧录。当前生产源码、硬件、固件均未改。

已知待处理：实际FFT.c合成管线在f1=31.25 kHz、H16=500 kHz时，将基频按500 Hz网格取成31.5 kHz，输出H16为504.000031 kHz；此网格问题未在本次单宏修改内修复，后续H16端点前需单独处理和验证。

用户报告用示波器验证滤波器输出与源输出一致；未提供逐频数值或具体相位误差。路径为源→偏置模块→滤波器→ADC，参考在偏置模块前，ADC直流电平单独记录。常规与抗干扰数据按模式分开。

后续测试按残差逐步确定，不要求一次调整完全部设置：

| 阶段 | 测量安排 | 目的 |
| --- | --- | --- |
| 频率基准 | 每点均H1＋H2，H1/H2为100/40 mVpp、0/90°；f1=10、20、50、100、150、200、245 kHz，对应H2最高490 kHz；初次频率拟合后验证f1=250 kHz/H2=500 kHz | 用连续原始基频拟合，两个分量均参与幅相及总量检查；旧系数可能排除500 kHz端点 |
| 幅度基准 | 每点至少H1＋一个谐波；在低、中、高频保持非零谐波比例，调整分量幅度覆盖50～250 mVpp合成总幅度，并计算/核验实际总Upp | 拟合频响及幅度残差，分量幅值、相对相位及总Upp/交流Urms一起验证 |
| 相位覆盖 | f1先20 kHz；四组分别 H2/3/4/5、H6/7/8/9、H10/11/12/13、H14/15/16；每组加H1 | 用最多五个分量覆盖全部阶次，最后一组只有四分量 |
| 相位扫描 | 初始H1=80 mVpp，各启用谐波=30 mVpp；H1起始相位0°；逐组谐波同设0、60、120、180、240、300、359° | 测相位偏差、符号及0/360°边界；后续可用不同逐阶相位验证组合波形 |
| 频率相关相位 | 用10、30 kHz基频复测选定组合，再补到高频范围；始终保证n×f1≤500 kHz | 避免只在单一基频标定，分离前端频响影响 |
| 组合验证 | 另取未用于拟合的2～5分量、不同阶次/幅度比例/相位组合，含H16、弱基波和接近50/250 mVpp总幅度 | 检验泛化，确认重建Upp、Urms、分量幅相与显示 |
| 抗干扰 | 无干扰先重复必要基准，再按实际需要设置≥1 MHz的单频干扰并记录其频率/幅度和叠加条件 | 分别拟合两种模式；不能将常规模式系数直接视为抗干扰已标定 |
| 阻抗倍率 | 主标定完成后，按实际终端条件分别核验两种软件倍率 | 防止把负载设置差异吸收进校准系数 |

80＋4×30=200 mVpp 是该相位覆盖安排的总峰峰值上界；总峰峰值随相位变化，仍需检查实际输入与检测结果。H16在20 kHz时为320 kHz，在30 kHz时为480 kHz；若最高分量限制500 kHz，则H16要求f1≤31.25 kHz。

基波起始相位先固定0°，避免仪器“起始相位”菜单语义尚未实测确认的问题；已有核查见 ndg2030_harmonic_phase_definition_20261204.md。H1相位恒为0，无需把任意帧初相位当作可校准绝对相位。

## 拟合与验收约束

- 先校准连续频率，再幅度与相对相位，再核验重建的Upp/Urms。频谱图及波形图的物理量随同一组参数检查。
- 相位误差使用wrap[-180,180)(θ测−θ参考)，禁止对359°与1°作普通线性平均或直接得到358°误差。
- 相对相位补偿约束为h(nf1)−n·h(f1)。单路输入无法由相对相位识别共同纯时延对应的频率一次项；不拟合无依据的绝对时间零点。
- 从原始幅相重建波形后，交流Urms与分量幅度应自洽；峰峰值随相位非线性变化，不能仅用单一电压倍率强行消除所有误差。抗干扰模式现有的经验Upp校正也要用4/5分量实测复核。
- 标定集与保留验证集分开。记录均值/中位数、重复性、最大误差、缺失分量及无效帧比例，不只报拟合训练误差。
- 当前readme课设目标：Upp绝对误差≤5 mV，Urms及分量幅值绝对误差≤1 mV，基频绝对误差≤0.5 kHz；相位范围0～360°，用户现已明确相位绝对误差≤1°；按每组32条有效记录的最大绝对圆周误差核验，不能只用均值判定。
- 收集本轮数据前不覆盖旧标定系数，不宣称已完成重新标定。合成测试和编译只证明软件路径，不能代替实板校准。

## 全范围及极端参数覆盖矩阵

用户要求尽可能覆盖10～500 kHz频率成分、50～250 mVpp合成总幅度、0～360°相对相位，尤其端点及组合极端；相位绝对误差目标为1°。以下为计划，不是已通过声明；机器可读版本在calibration16_records/coverage_plan.json。

| 维度 | 计划覆盖 | 当前进度/验收重点 |
| --- | --- | --- |
| 频率 | H1/H2基频10、20、50、100、150、200、245、250 kHz，对应最高分量至500 kHz；额外非500 Hz网格频率验证 | 10/20/50/100/150/200/245 kHz七点已各32条；500 kHz端点C010已在新频率系数下检出并通过频率验证，幅相覆盖仍在进行 |
| 合成总幅度 | 50、51、75、100、150、200、249、250 mVpp，在低/中/高频重复 | 总量不是分量峰峰值之和；同时验证各分量峰值、总Upp和交流Urms，逐点检查饱和 |
| 相位 | H2～H16分四组，逐组设置0、1、45、90、135、180、225、270、315、359、360°；补低/高频子集 | H1固定0°；0和360等价但分别验证设定及跨零处理；检查32条最大误差≤1°，另报圆周均值/标准差 |
| 分量数量/阶次 | H1＋1/2/3/4个谐波，含稀疏H3/H7/H9/H16、强谐波/弱基波 | 每个正式点核对全部预期阶次，单H1或缺失谐波不计合格样本 |
| 弱分量 | 已有4/5/6/10 mVpp附近H2的诊断记录保留，低频4 mVpp的C092撤销 | 后续停止新增≤5 mVpp分量测量，正式点暂按各分量≥10 mVpp留余量；代码门限不变，缺失不作相位0°或通过，逐帧1°目标不放宽 |
| 组合极端 | 低频近50mVpp、500kHz分量近250mVpp、H16配近低高总幅度、五分量弱基波与不同相位的代表性组合 | 最终0.5kHz步进下H16最高用31/496kHz；500kHz通过250/500kHz双分量验收。历史31.25/500kHz实验保留，最终新清单不要求31.25kHz |
| 独立验证 | 按最终输入步进预留12.5/37.5/87.5/175/225 kHz及10/31/250 kHz边界组合，12组完整清单已固定；各分量幅度0.5mVpp、频率0.5kHz、相位1°整数倍 | V001～V012先冻结模型后验收，不参与拟合；合成参考按实际分量重算，不能把名义60/125/240mVpp当精确真值；不穷举参数笛卡尔积 |

H1/H2=100/40 mVpp、0/90°时总Upp=105.625 mV。保持这组比例和相位时，欲得到总Upp=T，可设H1=160T/169 mVpp、H2=64T/169 mVpp：总50 mVpp对应约47.337278/18.934911 mVpp，总250 mVpp对应236.686391/94.674556 mVpp。实际参考以仪器可输入的分辨率设置值重新计算，并用示波器复核，不强行把四舍五入后的数值写成精确端点。

先完成频率扫描并作初步频率拟合，再做幅度/相位/阶次扫描，最后冻结模型、使用保留组合验收。每点至少32条，报告无效/缺失比例、最大误差及重复性。若出现饱和、漏分量或相位波动超标，单列失败原因；不能仅靠拟合系数掩盖采样或检测问题。

## 幅度端点的简化设定

为让源设置使用简单数值，正式幅度扫描增加H1/H2峰峰值比1:0.2、相位0/90°的组合。H1设T mVpp、H2设0.2T mVpp时，理想x=(T/2)sinθ+(T/10)cos2θ；写成s=sinθ后在s∈[-1,1]单调，因此总Upp恰为T，交流Urms=T·sqrt(0.13)。此处T为源分量设定，不把分量峰峰值相加。

- 低端总50 mVpp：H1/H2=50/10 mVpp，Urms=18.027756 mV，峰值25/5 mV。
- 高端总250 mVpp：H1/H2=250/50 mVpp，Urms=90.138782 mV，峰值125/25 mV。

最终输入步进补充：以上精确1:0.2比例适用于两分量均落在0.5mVpp网格的设定；未来总51mVpp采用51/10，总249mVpp采用249/50，比例相应改变。由于H2≤H1/4且相位0/90°，理想总Upp仍等于H1；RMS按sqrt(((H1/2)^2+(H2/2)^2)/2)重算，不能沿用固定T·sqrt(0.13)。历史C094的51/10.2mVpp已确认，保持原实际参考。

两种设置都保留至少一个谐波，源偏置0 V、相位0/90°。输入端实际51 Ω端接位置固定，实际输出量同时以示波器复核；改变相位或比例后必须重新计算合成峰峰值。


## 每次测量的表格输出

用户最新呈现要求：对话中不再列举测量结果或误差表，只给出下一次信号源设置。原始串口数据、参考值和完整误差统计继续在本地记录，圆周相位及最大误差验收规则保持。此偏好替代此前每次在对话展示测量表格的要求。

每次另外保存与CSV同名的_report.md表格；下一组信号源设置也用分量/频率/分量mVpp/相位表给出。表中达标仅限已采集的该点，不能据此宣称全范围拟合完成。


## 2026-12-06 独立相位窗口候选（尚未烧录）

用户已同意改变相位有效测量窗口；1°容差保持，采用连续32个完整、互不复用纳入块的窗口，按最大最短圆周误差验收，全部失败结果保留。旧4096点CAL/历史批次不重新标记通过。当前候选和板上旧镜像必须分开，完整实现/资源/限制见docs/calibration16_phase_window_candidate_20261206.md。

PCAL v1固定52列，0～21依次为record_type=PCAL、schema_version=1、window_id、valid、flags、sample_rate_hz、start_sequence、end_sequence、verify_sequence、blocks、sample_count、start_tick_ms、end_tick_ms、elapsed_ms、skipped_blocks、overrun_delta、adc_error、max_processing_cycles、raw_fundamental_hz、voltage_scale、max_residual_rms_mv、count。22～51为五组，每组order、raw_phase_deg、phase_deg、coherence、min_peak_mv、max_peak_mv，阶次升序，未使用组补0。相位单位度、幅度为ADC原始峰值mV。PCAL只用于常规模式，模式/端接/源设置另由参考与原CAL核实。

flags位0～8分别为RESET、ADC_ERROR、CLIPPED、MODEL_CHANGED、FIT_FAILED、TIMEOUT、LOW_COHERENCE、BAD_SEQUENCE、INSUFFICIENT。valid只表示窗口质量门通过，不表示对外部参考的相位误差≤1°。elapsed_ms包含发现/验证/显示死区等发布周期，ADC有效样本数只由blocks×4096定义；允许软件跳块但明确记录，不称连续采样。起始/末尾完整FFT守卫块不纳入相位累计，PCAL.verify_sequence对应原76列CAL的block_sequence。CAL字段不改，只增加每个验证边界强制一行。幅度/频率/总Upp/交流RMS仍按原CAL单帧32条核验。

采集器为docs/calibration16_phase_window_records.py；不会发送串口命令或置DTR/RTS。必须先获得烧录/复位许可、完成镜像校验与新map运行核对，再以同一镜像的参考计划采集。不得用旧CAL脚本丢弃PCAL、只取足32个有效窗，或把历史不连续ADC块复制造成256块实测窗口。无效PCAL、ID缺口、实际发布间隔和接收时间均须保留。V001～V012在新模型冻结前继续禁止作为调参输入。


## 2026-12-06 D114实测后的执行状态

首次候选9d26864e...已获同意烧录并读回核实；D114连续32个结果均因TIMEOUT|INSUFFICIENT无效，不计相位通过。源守卫及全部失败原文已保留。下一优化版f20d6445...仅改投影循环遍历，256～512块、1～2秒和1°标准保持，尚未再次烧录；D115需新的烧录确认。详见docs/calibration16_phase_window_D114_and_component_major_20261206.md。

本机实时接收改用docs/calibration16_capture_phase_window.ps1（系统.NET，无需安装依赖），PCAL/CAL分别保存CSV、全部原始行保存jsonl，默认连续收32个结果；Python脚本用于离线解析。首次候选在质量无效时屏幕保持旧值，不能以屏幕残留值判断测量有效。正式102组3264条和留出的V001～V012均未增加。


## 2026-12-06 D115与冻结相位参数候选

分量遍历优化版f20d6445...已获同意烧录并读回核实。D115连续32窗valid均1，每窗256块，1453～1454ms发布，原32条CAL配对齐全，本配置时间要求通过；原参数下H9/H16相位仍超1°。不得把valid误当作精度通过。

使用D115之前冻结的C111 coupled_quartic四系数做离线复核，本点32窗误差可≤1°，未用D115重新拟合，不计独立验收。仅四个常规相位宏的暂存候选7808840f...已构建验证，但生产头文件和板上参数未写入；后续需要单独同意参数应用与新镜像烧录，保持C082设置做D116真实32窗并同时核对32原CAL。新镜像仅4浮点常量字（12字节）不同，不能用离线结果代替实板精度验收。详见docs/calibration16_D115_runtime_and_frozen_phase_proposal_20261206.md。正式102组3264条、V001～V012保留状态不变。

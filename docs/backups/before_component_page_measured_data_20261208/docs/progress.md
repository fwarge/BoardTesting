# 当前进度

- **常规模式相位窗口（2026-12-08）**：沿用现有校准参数，分量页采用 256～512 块的圆周平均，CAL v1 保留单帧含义，PCAL v1 输出窗口相位。ARMCC 全量编译、链接和 HEX 校验通过，0 警告，主机回归 14044 项通过。25 kHz H1/H3/H5/H7/H9 实板验收 32/32 窗有效，与 CAL 逐窗配对，H3/H5/H7/H9 最大圆周误差 0.188/0.340/0.404/0.531°，发布间隔 1.460～1.461 秒。每窗纳入 256 块，序号记录跳过 452～454 块，配对 CAL 中无削顶或 ADC 错误。

- 最新进展（2026-12-06）：
  1. **HMI 底图更新**：[docs/image/6_h1_h5_phase.svg](file:///C:/Users/23077/.gemini/antigravity/worktrees/BoardTesting/continue_project_handoff/docs/image/6_h1_h5_phase.svg) 已重新生成，移除了左侧胶囊区静态 `H1`～`H5` 文本并将 `t_tag0～4` 赋予胶囊 `<rect>`，列标题已改为 `相位/ °`，XML 解析校验通过。
  2. **校准固件编译与烧录**：开启 `Core/Src/main.c` 中 `FFT_Calibration_Print` 与 `FFT_AntiInterferenceCalibration_Print` 调用；将 `FFT/FFT.h` 中 `FFT_FREQUENCY_CALIBRATION_FACTOR` 从 `1.005574f` 改为 `1.0f`；在 `FFT/FFT.c` 的 `CAL`/`ACAL` 输出末尾增加 `,%.3f` 未吸附连续细化基频字段。使用 ARMCC 5 编译全部 35 个源文件并通过链接与 HEX 校验（Code=50908, RO=131500, RW=200, ZI=176444；CCM 65536/65536, SRAM1 93976/114688, SRAM2 16384/16384, BKPSRAM 748/4096）。
  3. **全频段校准拟合与实板验证（2026-12-07）**：已完成当前板卡固定 ~608～613 mV 偏置下四组常规模式测量（`10～50 kHz`、`60～300 kHz`、`100～500 kHz` 与高低动态范围 `H1=75 mV / H2=5 mV / H3=30 mV / H5=30 mV`），完成频率（`1.000110f`）、6 参数幅频多项式及 4 参数相频多项式最小二乘拟合（全频段拟合残差：幅值 `≤0.043 mV`、相位 `≤0.22°` [5 mV 弱信号 `+0.78°`]、Upp `≤0.123 mV`）。
  4. **固件更新与实板复测**：已将拟合系数写入 `FFT/FFT.h`，注释旧抗干扰系数并在其下方新增与常规模式一致的抗干扰幅相及中性 Vpp 宏，在 `FFT/FFT.c` 为抗干扰模式补齐相位校准函数 `FFT_GetAntiInterferencePhaseCalibrationRad`；同时已将 `FFT_SIGNAL_MAG_MIN_MV` 由 `2.5f` 放宽至 `1.5f`、`FFT_SIGNAL_MAG_RELATIVE_MIN` 由 `0.02f` 放宽至 `0.01f`，以确保 `5 mV` 峰值弱分量在整数频点栅栏损耗及大基波共存下稳定检出。重新编译（Code=50444, RO=131500, RW=200, ZI=176444）并烧录开发板后，读取 `COM14` 实测第 5 组信号连续 8 帧，`H2 (5 mV)` 8/8 帧 100% 检出（均值 `4.967 mV`，无噪声假峰）。
  5. **综合验收与同步定档（2026-12-08）**：
     - **跨阶次非零相位验收**：实测 `H1=50kHz/50mVpk/0°`、`H3=150kHz/30mVpk/130°`、`H5=250kHz/25mVpk/30°`、`H9=450kHz/5mVpk/60°`，抗干扰模式 `ACAL`（`Upp` 误差 `-0.334 mV`、`Urms` 误差 `-0.070 mV`、各次谐波峰值误差 `≤0.14 mV`、相位误差 `<0.35°`）与常规模式 `CAL`（复测 `Upp` 误差 `-0.116 mV`、`Urms` 误差 `-0.052 mV`、相位误差 `<1°`）均 100% 稳定检出。
     - **240 mVpp 满量程 + 5 mV 弱谐波反相验收**：实测 `H1=10kHz/115mVpk/0°` + `H3=30kHz/5mVpk/180°`，连续 12 帧零饱和，`Upp=240.925 mV`（误差 `+0.925 mV`）、`Urms=81.749 mV`（误差 `+0.355 mV`）、`H1=115.504 mV`、`H3=4.960 mV / 180.16°`（12/12 帧 100% 检出）。
     - **记录导出、指标更新与主工程同步**：已将全部 17 批共 126 帧原始校准与验收记录导出至 [calibration_records_20261208.xlsx](file:///D:/desktop/STM32/HAL/STM32F407VET6/BoardTesting/docs/calibration_records_20261208.xlsx)，同步更新 [readme.md](file:///D:/desktop/STM32/HAL/STM32F407VET6/BoardTesting/readme.md) 测量指标与频谱图要求，并将本轮全部校准源码、底图与文档同步回桌面主工程目录（主工程原未提交内容已备份至 `docs/backups/pre_worktree_sync_20261208/`）；`Core/Src/main.c` 仍保留 `CAL`/`ACAL` 串口 1 输出开启以便后续极端参数抽检。
- 此前显示调整：未测得谐波的序号留空，实际发送 t_tagN.txt=""；对应频率、幅值和相位仍为 0。源码仅修改 SerialScreen/tjc_usart_hmi.c 的空行分支一行。
- 最新固件与记录：EIDE/build/BoardTesting/blank_harmonic_labels_20261204_173039/；修改前备份 docs/backups/blank_harmonic_labels_20261204_173039/。串口模块增量编译、整工程链接及 HEX 校验通过，0 警告，其余 34 个未变对象复用上一轮已验证产物，未烧录。
- 已完成用户最新要求：分量页改为五行槽位，基波第一行，最多四个实际测得的谐波按阶次从低到高填入后续行；不再限制为 H1～H5。t_tag0～4 动态显示实际阶次，未使用行标签留空，频率、峰值幅值和相位均为 0。
- 用户图片输入为 H1=50 kHz/100 mVpp/0°，H3=150 kHz/60 mVpp/130°，H5=250 kHz/50 mVpp/30°，H9=450 kHz/10 mVpp/60°；H2/H4 不启用。修复后应显示 H1、H3、H5、H9、空白，第四行使用 x_freq3/x_amp3/x_phase3，末行 x_freq4/x_amp4/x_phase4 清零。
- 幅值单位说明：串口屏显示峰值 mV，因此上述输入的理想分量幅值应为 50、30、25、5 mV，不能与源设置的 100、60、50、10 mVpp 直接逐项比较。
- 已定位并复现第二处问题：FFT_SelectHarmonicComponents 先把基波和候选峰分别吸附到 500 Hz 网格，再判定整数倍关系；取整误差被谐波阶次放大。当前采样率/频率标定系数组合下，50 kHz 基波取整成 50.5 kHz，9 倍参考为 454.5 kHz，H9 独立取整约 452.5 kHz，差 2 kHz 超过原 1 kHz 门限，H9 被排除。现匹配使用未取整的校准频率，门限、频率范围和所有标定系数保持。
- 最小和完整测试修复前会丢 H9；使用实际 FFT.c 的修复前完整合成管线仅保留 H1/H3/H5，修复后保留 H1/H3/H5/H9。现有非谐波容差仍有效，越界杂散测试继续被排除。原始峰检测上限与同时拟合上限均为 5，最高谐波阶次仍为 50。
- 峰峰值诊断：按用户输入的正弦分量直接合成，理想峰峰值 187.917982 mV、交流有效值 45.000000 mV；去掉 H9 后为 181.923017 mV、44.860896 mV。按图片显示的 H1/H3/H5 幅相重建约为 178.948030 mV、44.221268 mV，与屏幕 178.927 mV、44.215 mV 接近，支持漏 H9 是偏差因素之一。未取得实板 ADC 原始帧，不能据此保证所有误差已消除。
- H9 一旦入选，会随其他分量参与联合拟合、重建波形、峰峰值和有效值；本次不增加电压倍率或新标定。照片中的 50 kHz→50.5 kHz 频率差及残余幅相误差仍需当前板卡标定验证。
- 上一轮高次谐波修复的源码修改为 FFT/FFT.c（谐波匹配中的两处取整移除）和 SerialScreen/tjc_usart_hmi.c（行选择与清零），外加三份 docs 记录。保留先前未提交的基波归零修改，FFT/FFT.h 本次未改；没有改 GPIO、定时器、DMA、波特率或时钟。
- 相位继续为 θn=wrap[0,360)(φn−nφ1)，基波 0.00°；每行相位跟随动态谐波阶次，0°～360°两位小数。every_peak_phase_rad 保留帧初相位供重建，CAL/ACAL 相位仍为原始 rad。当前不需要新增同步参考线。
- 最新增量构建使用 ARM Compiler 5.06 update 5，编译/链接与 HEX 校验通过，0 警告。Code=49144、RO-data=131352、RW-data=200、ZI-data=176444；CCM 65536/65536、SRAM1 93976/114688、SRAM2 16384/16384、备份 SRAM 748/4096 字节，无溢出。
- 上一轮高次谐波回归验证：3115 项检查、0 失败，包含两种模式、1/2/3/4/5 分量、H9、H16、H49、幅值排序与阶次排序不同、单基波切换清除旧行、相位归零及采样帧起点变化、峰峰值和有效值重建。测试执行实际 FFT.c 和提取的实际串口函数，本机三角函数/RFFT 替代 CMSIS，不代表实板校准或运行速度已验证。
- 上一轮高次谐波产物：EIDE/build/BoardTesting/higher_harmonics_20261204_172051/，包括 BoardTesting.hex/.axf/.map、build.log、build_manifest.json、changes.patch、native_tests/before.log（失败复现）、after.log、regression.json 和截图参数分析。修改前备份：docs/backups/higher_harmonics_20261204_172051/。
- Git 当前 main，保留 ab9cf81 和此前相位更新等已有工作区内容。本次未提交、未推送、未烧录。下一步为更新实板固件，复核 H1/H3/H5/H9/0 的行数据和峰峰值；原有 HSE 起振、测量标定及最终 HMI 控件覆盖效果待实测事项保留。

# 当前进度

- 已实现上电默认常规测量模式与已匹配状态：PB7、PD8 低电平点亮，PB6 高电平熄灭；GPIO 初始电平和 BoardTesting.ioc 已同步。
- MeasurementMode_Set 只更新测量模式及 PB6/PB7 指示，不再改写 FFT_50OhmCalibrationFactor。串口屏原有 cg/kgr 数据分别进入常规/抗干扰模式，接收协议未改动。
- main.c 内部独立记录 InputLoad_Matched；InputLoad_SetMatched 统一更新该状态、PD8 和阻抗补偿倍率。已匹配为 1.0，未匹配为 0.5；PA0 的 30 ms 消抖过程只切换该状态，不再调用测量模式切换。
- FFT.c 的倍率初值同步为 1.0。FFT 算法与其他校准系数保留；切换模式或阻抗状态时分别重置平均结果，避免混用结果。ADCs、DSP、SerialScreen、Backup_SRAM 模块保持原实现。
- 本次代码/配置修改范围：Core/Src/main.c、Core/Src/gpio.c、FFT/FFT.c、BoardTesting.ioc；FFT.c 保留原有字节和换行风格，仅修改倍率初值。时钟与其他外设参数未修改。
- 验证：ARM Compiler 5.06 update 5 编译 35 个源文件、链接与 HEX 生成通过，0 条警告。静态核查确认模式与匹配状态互不改写、串口屏命令仍通过统一模式接口处理、GPIO 上电电平与 .ioc 一致。
- 产物：EIDE/build/BoardTesting/impedance_20261203_215521/，包含 BoardTesting.axf、BoardTesting.hex、BoardTesting.map、build.log、build_manifest.json。
- HEX 校验通过：179848 字节，地址 0x08000000–0x0802BE87，初始栈与复位向量有效。内存使用：CCM 65536/65536、SRAM1 93680/114688、SRAM2 16384/16384、备份 SRAM 728/4096 字节，未溢出。
- 未烧录、未实板运行。既有 hsi_test/README.txt 记录过 HSE 至少约 1.1 秒未就绪，本次没有新的起振验证；源频率校准系数 1.005574 及幅值/相位标定值仍需在当前板卡实测核验。
- 修改前备份：docs/backups/impedance_20261203_215521/；历史备份与固件保留，源工程未改写。

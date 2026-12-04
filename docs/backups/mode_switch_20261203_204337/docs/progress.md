# 当前进度

- 主程序已迁入三 ADC 交错采样、FFT 分析、串口屏处理、备份 SRAM 初始化与源程序异常处理；DDS 初始化保持源 main.c 中的注释状态。
- PA0 使用 30 ms 非阻塞消抖，每次有效按下在 1.0 和 0.5 校准系数间切换。PB6 只表示测量模式，不跟随每次按键切换；模式由 MeasurementMode_Set 统一更新。
- ADCs、FFT、DSP、SerialScreen、Backup_SRAM 模块与源工程内容一致。保留当前 GPIO 外部上拉方案、额外按键/LED 初始化、USART2 DMA，以及现有 DDS 模块。
- 配套更新：main.h 补齐类型和测量模式接口；EIDE 添加 ADC/DMA/TIM 源文件、ADC/TIM HAL、DSP 库与共享散装加载文件；MDK 补齐应用模块、DSP 宏/头文件/库，并使用同一分区。两者输入清单一致（35 个编译单元与 1 个 DSP 库）。
- 编译验证通过：ARM Compiler 5.06 update 5，35 个源文件编译、链接和 HEX 生成均完成，0 条警告。产物位于 EIDE/build/BoardTesting/main_port_20261203_202936/；build_manifest.json 记录参数和输入哈希。
- HEX 数据量 179808 字节，地址 0x08000000–0x0802BE5F，校验和与初始向量有效。
- 内存：CCM 65536/65536 字节，SRAM1 93680/114688 字节，SRAM2 16384/16384 字节，备份 SRAM 728/4096 字节；ADC DMA 缓冲区位于 DMA 可访问的 SRAM1，非 CCM。
- 未进行烧录或实板运行。既有 hsi_test/README.txt 曾记录 HSE 至少约 1.1 秒未就绪，本次没有证据表明该硬件问题已经解决。
- 保留源 FFT_FREQUENCY_CALIBRATION_FACTOR=1.005574 及其幅值/相位校准系数；更换板卡并从 HSI 改用 HSE 后，需要实测重新标定，不将源板校准值视为本板精度保证。
- 修改前文件与 docs 备份：docs/backups/main_port_20261203_202936/。源码和已有固件产物未删除，源工程未改写。

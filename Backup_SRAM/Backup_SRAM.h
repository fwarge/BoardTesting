#ifndef BACKUP_SRAM_H
#define BACKUP_SRAM_H

#include "main.h"

#define BACKUP_SRAM_SIZE                    (0x1000U)
#define BACKUP_SRAM_FAULT_MAGIC             (0x46544C54UL)
#define BACKUP_SRAM_FAULT_VERSION           (1UL)

#define BACKUP_SRAM_FAULT_NONE              (0UL)
#define BACKUP_SRAM_FAULT_HARDFAULT         (1UL)
#define BACKUP_SRAM_FAULT_ERROR_HANDLER     (2UL)

#if defined(__CC_ARM)
#define BACKUP_SRAM_DATA __attribute__((section("BACKUP_SRAM"), zero_init))
#elif defined(__GNUC__)
#define BACKUP_SRAM_DATA __attribute__((section(".backup_sram")))
#else
#define BACKUP_SRAM_DATA
#endif

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t size;
    uint32_t boot_count;
    uint32_t reset_flags;
    uint32_t fault_count;
    uint32_t fault_type;
    uint32_t exception_return;
    uint32_t stack_pointer;
    uint32_t stacked_r0;
    uint32_t stacked_r1;
    uint32_t stacked_r2;
    uint32_t stacked_r3;
    uint32_t stacked_r12;
    uint32_t stacked_lr;
    uint32_t stacked_pc;
    uint32_t stacked_xpsr;
    uint32_t cfsr;
    uint32_t hfsr;
    uint32_t dfsr;
    uint32_t afsr;
    uint32_t mmfar;
    uint32_t bfar;
    uint32_t shcsr;
    uint32_t checksum;
} Backup_SRAM_FaultRecord_t;

extern volatile Backup_SRAM_FaultRecord_t Backup_SRAM_FaultRecord;
extern bool Backup_SRAM_Ready;

bool Backup_SRAM_Init(void);
bool Backup_SRAM_FaultRecordIsValid(void);
void Backup_SRAM_ClearFaultRecord(void);
void Backup_SRAM_SaveSoftwareFault(uint32_t fault_type);
void Backup_SRAM_SaveHardFault(const uint32_t *stack_pointer,
                               uint32_t exception_return);

#endif /* BACKUP_SRAM_H */

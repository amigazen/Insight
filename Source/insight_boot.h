/*
 * Insight reset-proof startup module ("insight.rescue") and CPU trap
 * handler: data shared between C and insight_bootmod.a / insight_trap.a.
 * Field offsets are repeated as equates in the .a files; keep them in step.
 */

#ifndef INSIGHT_BOOT_H
#define INSIGHT_BOOT_H

#include <exec/types.h>
#include <exec/memory.h>

#define INSIGHT_RESCUE_MAGIC   0x49525343UL  /* "IRSC" */
#define INSIGHT_RESCUE_VERSION 1UL
#define INSIGHT_BOOT_MAGIC     0x494E5342UL  /* "INSB" */

#define RESCUE_NAME_LEN    32
#define RESCUE_COMMAND_LEN 64

#define RESCUE_SOURCE_NONE    0UL
#define RESCUE_SOURCE_BOOT    1UL   /* read from the old task structure at boot */
#define RESCUE_SOURCE_INSIGHT 2UL   /* captured by Insight before ColdReboot() */

/*
 * Written by the module during every boot. pending* is filled by Insight
 * just before it reboots from its own requester; the module moves it into
 * alertNum/alertTask/taskName/command at the next boot.
 */
struct InsightRescue {
    ULONG magic;                            /* 0 */
    ULONG version;                          /* 4 */
    ULONG boots;                            /* 8: module runs */
    ULONG alertNum;                         /* 12: alert of this boot, 0 = none */
    ULONG alertTask;                        /* 16 */
    ULONG source;                           /* 20: RESCUE_SOURCE_* */
    ULONG pendingAlert;                     /* 24 */
    ULONG pendingTask;                      /* 28 */
    UBYTE taskName[RESCUE_NAME_LEN];        /* 32 */
    UBYTE command[RESCUE_COMMAND_LEN];      /* 64 */
    UBYTE pendingName[RESCUE_NAME_LEN];     /* 128 */
    UBYTE pendingCommand[RESCUE_COMMAND_LEN]; /* 160 */
};

/*
 * One MEMF_KICK block on KickMemPtr. Its MemList has a single entry that
 * describes the block itself (journal blocks have two, so the journal
 * code never mistakes this for a journal). The module code follows.
 */
struct InsightBootBlock {
    struct MemList bb_List;
    ULONG bb_Magic;
    ULONG bb_CodeSize;
    ULONG bb_CodeSum;           /* of the module as built, to spot a new build */
    ULONG bb_TagTable[2];       /* RomTag, link to the previous KickTagPtr */
    struct InsightRescue bb_Rescue;
};

/* Resident: find the module from an earlier boot, or install it */
BOOL InsightBootInstall(VOID);
/* Viewers: find the module from an earlier boot without installing */
BOOL InsightBootAttach(VOID);
/* RELEASEJOURNAL: unlink and free the module */
BOOL InsightBootRelease(VOID);
/* Just before ColdReboot(): names of the task while it still exists */
VOID InsightBootSetPending(ULONG alertNum, ULONG taskAddr, CONST_STRPTR taskName,
    CONST_STRPTR command);
/* Names the module found for this alert, if it is the one it saw at boot */
BOOL InsightBootLookup(ULONG alertNum, ULONG taskAddr, STRPTR *taskName,
    STRPTR *command);

/*
 * CPU trap records (insight_trap.a). Written in supervisor mode by the trap
 * handler, read by the resident when the faulting task's Alert() arrives.
 */
#define INSIGHT_TRAP_RECORDS 8      /* power of two, see insight_trap.a */

struct InsightTrapRecord {
    ULONG tr_Task;
    ULONG tr_Trap;
    ULONG tr_PC;
    ULONG tr_Fault;             /* bus/address error address, 0 = unknown */
};

extern volatile struct InsightTrapRecord gTrapRecords[INSIGHT_TRAP_RECORDS];
extern volatile ULONG gTrapNextRecord;
extern volatile ULONG gTrapEnabled;
extern APTR gTrapOldCode;
extern ULONG gTrapExcludeA;
extern ULONG gTrapExcludeB;

/* insight_trap.a */
/*
 * Declared as data, not a function: with PARMS=REGISTERS SAS/C names
 * function references @Name, but the assembler exports _Name. Only the
 * address is ever taken (it is installed as TaskTrapCode).
 */
extern UBYTE InsightTrapHandler[];
extern UBYTE InsightTrapResume[];
extern UBYTE InsightTrapResumeEnd[];

/* insight_bootmod.a */
extern UBYTE InsightBootModule[];
extern UBYTE InsightBootModuleEnd[];

#endif /* INSIGHT_BOOT_H */

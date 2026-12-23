/*
 * KickMem-backed task name journal.
 *
 * The journal survives a warm reset because its memory is listed on
 * SysBase->KickMemPtr (exec AllocAbs()es every KickMem entry early in the
 * reset path when KickCheckSum matches). It holds:
 *   - a periodic snapshot of Exec's task lists (address -> name)
 *   - a copy of the previous boot's last snapshot, rotated in when the
 *     resident starts on the next boot, so a fresh snapshot cannot overwrite
 *     the evidence before the user has looked at it.
 * The alert itself is not recorded here: Exec keeps the alert number and
 * task address across the reset (LastAlert / $100), and the journal only
 * supplies the name for that task address.
 */

#ifndef PERSISTENT_MEMORY_H
#define PERSISTENT_MEMORY_H

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/nodes.h>
#include <exec/tasks.h>

#define PERSISTENT_MAGIC     0x47555255UL  /* "GURU" */
#define INSIGHT_KICK_TAG     0x4B534E49UL  /* "INSK" */
/*
 * Major 2 keeps the V2 layout and size (9344 bytes) so journals already on
 * KickMemPtr stay readable; minor 1 reuses the old crash-record bytes.
 */
#define PERSISTENT_VERSION   0x00020001UL
#define PERSISTENT_MAX_TASKS 128
#define PERSISTENT_NAME_LEN  32

/*
 * Fixed sizes of older layouts. Only used to recognise (and release) blocks
 * left on KickMemPtr by older builds; they are never attached.
 */
#define PERSISTENT_SIZE_V1   4636UL
#define PERSISTENT_SIZE_V11  4640UL

/*
 * ENV: lives in RAM: and is therefore empty after every reboot. The resident
 * sets this variable once it has rotated the journal for the current boot.
 */
#define INSIGHT_BOOT_VAR "InsightJournalBoot"

/* Chip + kickable, top-down (ramdrive KICKMEMTYPE + chip per persistent_memory.md) */
#define INSIGHT_KICKMEM_TYPE (MEMF_KICK | MEMF_CHIP | MEMF_REVERSE | MEMF_NO_EXPUNGE)

struct PersistentTaskInfo {
    ULONG taskAddress;
    UBYTE taskName[PERSISTENT_NAME_LEN];
};

struct PersistentMemory {
    ULONG magic;
    ULONG version;
    ULONG size;
    ULONG checksum;
    ULONG lastUpdate;
    struct {
        ULONG taskCount;
        ULONG lastTaskUpdate;
        struct PersistentTaskInfo tasks[PERSISTENT_MAX_TASKS];
    } taskInfo;
    ULONG kickTag;
    /* V2 */
    ULONG bootCount;
    /*
     * The alert exec already held ($100/$104, else LastAlert) when the
     * resident rotated the journal at the start of this boot. An alert that
     * still matches it belongs to the previous boot (look in prevTasks);
     * any other alert was raised during this boot (look in tasks).
     */
    ULONG bootAlertNum;
    ULONG bootAlertTask;
    ULONG reserved[20];     /* V2.0 crash records; keeps the V2 size */
    ULONG prevTaskCount;
    struct PersistentTaskInfo prevTasks[PERSISTENT_MAX_TASKS];
};

/*
 * RAD-style MemList on KickMemPtr: header + two MemEntry (list struct + journal).
 * sizeof(struct MemList) only includes ml_ME[0]; we need two entries inline.
 */
struct InsightKickMemList {
    struct Node ml_Node;
    UWORD ml_NumEntries;
    struct MemEntry ml_ME[2];
};

/*
 * Locate the journal on KickMemPtr without registering anything.
 * Use from Workbench and CLI.
 */
BOOL AttachRecoveredJournal(void);

/*
 * Resident only: attach (and rotate) the recovered journal, or allocate and
 * register a new one on KickMemPtr.
 */
BOOL InitializePersistentMemory(ULONG bootAlertNum, ULONG bootAlertTask);
VOID ShutdownPersistentMemory(void);
BOOL ReleasePersistentMemory(void);
struct PersistentMemory *GetPersistentMemory(void);
BOOL ValidatePersistentMemory(void);
VOID UpdatePersistentMemory(void);
VOID CalculatePersistentChecksum(void);

VOID UpdateTaskListInPersistentMemory(void);
/*
 * Name for the task of a given alert. *fromPreviousBoot is set TRUE when the
 * alert belongs to the boot before this one, so live Exec lists (whose
 * addresses are reused) must not be consulted for it.
 */
BOOL FindTaskNameByAddress(ULONG alertNum, ULONG taskAddress, STRPTR *taskName,
    BOOL *fromPreviousBoot);
VOID ClearTaskList(void);

/*
 * Name a live task the way the journal does (shell command basename for CLI
 * processes). out must hold PERSISTENT_NAME_LEN bytes.
 */
VOID GetTaskDisplayName(struct Task *task, UBYTE *out);

ULONG CalculateChecksum(UBYTE *data, ULONG size);
BOOL IsMemoryValid(struct PersistentMemory *memory);

BOOL WasPersistentMemoryRecovered(void);
VOID PrintPersistentJournalReport(CONST_STRPTR context);

#endif /* PERSISTENT_MEMORY_H */

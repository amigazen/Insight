/*
 * KickMem-backed persistent task journal for post-warm-boot guru diagnosis.
 *
 * Normal launches only attach to an existing KickMem journal; they never
 * register memory on KickMemPtr. RESIDENT mode registers a new journal via
 * AllocEntry + KickMemPtr, or attaches the one recovered from the last boot
 * and rotates its contents into the prev* fields.
 */

#include "persistent_memory.h"
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/var.h>
#include <proto/exec.h>
#include <proto/dos.h>

#define KICKMEM_WALK_LIMIT 64
#define NAME_SCAN_LIMIT    255

extern struct ExecBase *SysBase;

static struct InsightKickMemList *gKickList = NULL;
static struct PersistentMemory *persistentMemory = NULL;
static BOOL gKickWeRegistered = FALSE;
static BOOL gJournalRecovered = FALSE;

static VOID SetMem(APTR dest, UBYTE value, ULONG size);
static ULONG StrLen(CONST_STRPTR str);
static BOOL JournalMemoryReadable(struct PersistentMemory *pm, ULONG expectedSize);
static BOOL JournalHasInsightTag(struct PersistentMemory *pm);
static struct InsightKickMemList *FindKickList(struct PersistentMemory **outJournal,
    BOOL forRelease);
static BOOL RegisterKickList(struct InsightKickMemList *list);
static VOID UnregisterKickList(struct InsightKickMemList *list);
static VOID DetachAndFreeKickList(struct InsightKickMemList *list);
static VOID FreeKickBlocks(struct InsightKickMemList *list);
static VOID InitNewJournal(struct PersistentMemory *pm);
static BOOL ValidateJournalPtr(struct PersistentMemory *pm);
static BOOL AllocateNewKickJournal(void);
static BOOL BindRecoveredJournal(struct InsightKickMemList *list,
    struct PersistentMemory *pm);
static struct ExecBase *InsightEnsureSysBase(void);
static BOOL KickMemLinkNode(struct Node *node);
static VOID KickMemUnlinkNode(struct Node *node);
static VOID UpdateKickChecksum(void);
static VOID CopyTaskName(struct Task *task, UBYTE *out);
static BOOL JournalRotatedThisBoot(void);
static VOID MarkJournalRotatedThisBoot(void);
static VOID RotateJournalForNewBoot(struct PersistentMemory *pm,
    ULONG bootAlertNum, ULONG bootAlertTask);
static BOOL NamePointerReadable(APTR p);
static BOOL FindInTable(struct PersistentTaskInfo *table, ULONG count,
    ULONG taskAddress, STRPTR *taskName);
static VOID PrintTaskTable(CONST_STRPTR label, struct PersistentTaskInfo *table,
    ULONG count);

static struct ExecBase *InsightEnsureSysBase(void)
{
    if (SysBase == NULL) {
        SysBase = *(struct ExecBase **)4;
    }
    return SysBase;
}

/*
 * KickMemPtr is an APTR singly-linked list (ln_Succ only), not a struct List.
 * Do not use AddHead/Remove on &KickMemPtr (that corrupts KickTagPtr).
 */
static BOOL KickMemLinkNode(struct Node *node)
{
    if (node == NULL || InsightEnsureSysBase() == NULL) {
        return FALSE;
    }

    node->ln_Pred = NULL;
    node->ln_Succ = (struct Node *)SysBase->KickMemPtr;
    SysBase->KickMemPtr = (APTR)node;
    return TRUE;
}

static VOID KickMemUnlinkNode(struct Node *node)
{
    struct Node *n;
    struct Node **prev;

    if (node == NULL || InsightEnsureSysBase() == NULL) {
        return;
    }

    prev = (struct Node **)&SysBase->KickMemPtr;
    n = (struct Node *)SysBase->KickMemPtr;
    while (n != NULL) {
        if (n == node) {
            *prev = n->ln_Succ;
            break;
        }
        prev = &n->ln_Succ;
        n = n->ln_Succ;
    }
}

static VOID UpdateKickChecksum(void)
{
    if (InsightEnsureSysBase() == NULL) {
        return;
    }

    SysBase->KickCheckSum = (APTR)SumKickData();
    CacheClearU();
}

static VOID SetMem(APTR dest, UBYTE value, ULONG size)
{
    UBYTE *ptr;
    ULONG i;

    ptr = (UBYTE *)dest;
    for (i = 0; i < size; i++) {
        ptr[i] = value;
    }
}

static ULONG StrLen(CONST_STRPTR str)
{
    ULONG len;

    len = 0;
    if (str != NULL) {
        while (str[len] != '\0') {
            len++;
        }
    }
    return len;
}

/*
 * TypeOfMem() only knows RAM, but ROM-resident tasks (input.device,
 * trackdisk, filesystems) keep ln_Name in the Kickstart image.
 */
static BOOL NamePointerReadable(APTR p)
{
    ULONG a;

    a = (ULONG)p;
    if (TypeOfMem(p) != 0) {
        return TRUE;
    }
    if (a >= 0x00F80000UL && a <= 0x00FFFFFFUL) {
        return TRUE;    /* 512K Kickstart ROM */
    }
    if (a >= 0x00E00000UL && a <= 0x00E7FFFFUL) {
        return TRUE;    /* extended ROM */
    }
    return FALSE;
}

/*
 * Name to remember for a task. A process running a shell command has
 * ln_Name "Shell Process" / "Background CLI", which is useless after a
 * crash, so the command name (basename of cli_CommandName) is used instead.
 */
static VOID CopyTaskName(struct Task *task, UBYTE *out)
{
    struct Process *proc;
    struct CommandLineInterface *cli;
    UBYTE *bstr;
    UBYTE *src;
    ULONG len;
    ULONG start;
    ULONG i;

    SetMem(out, 0, PERSISTENT_NAME_LEN);
    if (task == NULL) {
        return;
    }

    src = NULL;
    len = 0;

    if (task->tc_Node.ln_Type == NT_PROCESS) {
        proc = (struct Process *)task;
        if (proc->pr_CLI != 0) {
            cli = (struct CommandLineInterface *)BADDR(proc->pr_CLI);
            if (cli != NULL && TypeOfMem(cli) != 0 &&
                cli->cli_Module != 0 && cli->cli_CommandName != 0) {
                bstr = (UBYTE *)BADDR(cli->cli_CommandName);
                if (bstr != NULL && TypeOfMem(bstr) != 0 && bstr[0] != 0) {
                    len = (ULONG)bstr[0];
                    src = bstr + 1;
                    start = 0;
                    for (i = 0; i < len; i++) {
                        if (src[i] == ':' || src[i] == '/') {
                            start = i + 1;
                        }
                    }
                    src += start;
                    len -= start;
                }
            }
        }
    }

    if (src == NULL || len == 0) {
        src = (UBYTE *)task->tc_Node.ln_Name;
        if (src == NULL || !NamePointerReadable(src)) {
            return;
        }
        len = 0;
        while (len < NAME_SCAN_LIMIT && src[len] != '\0') {
            len++;
        }
    }

    if (len > PERSISTENT_NAME_LEN - 1) {
        len = PERSISTENT_NAME_LEN - 1;
    }
    for (i = 0; i < len; i++) {
        out[i] = src[i];
    }
    out[len] = '\0';
}

VOID GetTaskDisplayName(struct Task *task, UBYTE *out)
{
    if (out == NULL) {
        return;
    }
    Forbid();
    CopyTaskName(task, out);
    Permit();
}

static BOOL JournalRotatedThisBoot(void)
{
    UBYTE buf[8];

    if (DOSBase == NULL) {
        return FALSE;
    }
    return (BOOL)(GetVar((STRPTR)INSIGHT_BOOT_VAR, (STRPTR)buf, (LONG)sizeof(buf),
        GVF_GLOBAL_ONLY) >= 0);
}

static VOID MarkJournalRotatedThisBoot(void)
{
    if (DOSBase == NULL) {
        return;
    }
    SetVar((STRPTR)INSIGHT_BOOT_VAR, (STRPTR)"1", -1L, GVF_GLOBAL_ONLY);
}

/*
 * First resident start after a reboot: freeze what the previous boot
 * recorded so the live snapshot can start over without destroying it.
 */
static VOID RotateJournalForNewBoot(struct PersistentMemory *pm,
    ULONG bootAlertNum, ULONG bootAlertTask)
{
    if (pm == NULL) {
        return;
    }

    CopyMem(pm->taskInfo.tasks, pm->prevTasks, sizeof(pm->prevTasks));
    pm->prevTaskCount = pm->taskInfo.taskCount;
    pm->bootCount++;
    pm->bootAlertNum = bootAlertNum;
    pm->bootAlertTask = bootAlertTask;
    SetMem(pm->reserved, 0, sizeof(pm->reserved));
    /* bootAlert* are only meaningful from 2.1 on; older 2.0 data was a crash record */
    pm->version = PERSISTENT_VERSION;
    CalculatePersistentChecksum();
}

static BOOL JournalMemoryReadable(struct PersistentMemory *pm, ULONG expectedSize)
{
    if (pm == NULL || expectedSize == 0) {
        return FALSE;
    }
    if (TypeOfMem(pm) == 0) {
        return FALSE;
    }
    if (TypeOfMem((APTR)((UBYTE *)pm + expectedSize - 1)) == 0) {
        return FALSE;
    }
    return TRUE;
}

static BOOL JournalHasInsightTag(struct PersistentMemory *pm)
{
    if (pm == NULL) {
        return FALSE;
    }
    return (BOOL)(pm->kickTag == INSIGHT_KICK_TAG);
}

/*
 * Walk KickMemPtr for our journal. Strict match (kickTag) unless forRelease.
 * kickTag sits at the same offset in V1.1 and V2, so older tagged blocks are
 * found here too; ValidateJournalPtr() then rejects them by size/version.
 */
static struct InsightKickMemList *FindKickList(struct PersistentMemory **outJournal,
    BOOL forRelease)
{
    struct Node *n;
    struct InsightKickMemList *list;
    struct PersistentMemory *pm;
    ULONG num;
    ULONG walks;
    ULONG journalLen;
    BOOL tagged;

    if (outJournal != NULL) {
        *outJournal = NULL;
    }

    if (InsightEnsureSysBase() == NULL || SysBase->KickMemPtr == NULL) {
        return NULL;
    }

    walks = 0;
    n = (struct Node *)SysBase->KickMemPtr;
    while (n != NULL && walks < KICKMEM_WALK_LIMIT) {
        walks++;
        if (TypeOfMem(n) == 0) {
            break;
        }

        list = (struct InsightKickMemList *)n;
        num = (ULONG)list->ml_NumEntries;
        pm = NULL;
        journalLen = 0;

        /*
         * Self-describing list (entry 0 is the list itself) is the only
         * layout we attach. Builds before that registered the AllocEntry()
         * header instead; accept it for release so it can be removed.
         */
        if (num == 2 &&
            (list->ml_ME[0].me_Addr == (APTR)list || forRelease) &&
            list->ml_ME[1].me_Addr != NULL &&
            TypeOfMem(list->ml_ME[1].me_Addr) != 0) {
            journalLen = list->ml_ME[1].me_Length;
            pm = (struct PersistentMemory *)list->ml_ME[1].me_Addr;
        }

        if (pm != NULL && journalLen >= PERSISTENT_SIZE_V1) {
            tagged = JournalHasInsightTag(pm);
            if (!tagged && !forRelease) {
                pm = NULL;
            } else if (!JournalMemoryReadable(pm, journalLen)) {
                pm = NULL;
            } else if (pm->magic != PERSISTENT_MAGIC) {
                pm = NULL;
            } else if (pm->size != journalLen &&
                       !(forRelease && pm->size == PERSISTENT_SIZE_V1)) {
                pm = NULL;
            }

            if (pm != NULL) {
                if (outJournal != NULL) {
                    *outJournal = pm;
                }
                return list;
            }
        }

        n = n->ln_Succ;
    }

    return NULL;
}

static BOOL BindRecoveredJournal(struct InsightKickMemList *list,
    struct PersistentMemory *pm)
{
    if (list == NULL || pm == NULL) {
        return FALSE;
    }

    gKickList = list;
    persistentMemory = pm;
    gKickWeRegistered = FALSE;
    gJournalRecovered = TRUE;
    return TRUE;
}

static BOOL RegisterKickList(struct InsightKickMemList *list)
{
    if (list == NULL || TypeOfMem(list) == 0) {
        return FALSE;
    }
    if (InsightEnsureSysBase() == NULL) {
        return FALSE;
    }

    Forbid();
    if (!KickMemLinkNode(&list->ml_Node)) {
        Permit();
        return FALSE;
    }
    UpdateKickChecksum();
    Permit();

    gKickWeRegistered = TRUE;
    return TRUE;
}

static VOID UnregisterKickList(struct InsightKickMemList *list)
{
    if (!gKickWeRegistered || list == NULL) {
        return;
    }
    if (InsightEnsureSysBase() == NULL) {
        return;
    }

    Forbid();
    KickMemUnlinkNode(&list->ml_Node);
    UpdateKickChecksum();
    Permit();

    gKickWeRegistered = FALSE;
}

static VOID DetachAndFreeKickList(struct InsightKickMemList *list)
{
    if (list == NULL) {
        return;
    }
    if (InsightEnsureSysBase() == NULL) {
        return;
    }

    Forbid();
    KickMemUnlinkNode(&list->ml_Node);
    UpdateKickChecksum();
    Permit();

    gKickWeRegistered = FALSE;

    if (list->ml_ME[0].me_Addr == (APTR)list) {
        FreeKickBlocks(list);
    } else {
        FreeEntry((struct MemList *)list);
    }
}

/*
 * The registered list lives inside its own first block (entry 0 points at
 * itself), so FreeEntry() would free it twice. Free the journal first, then
 * the block holding the list, using copies taken before either is released.
 */
static VOID FreeKickBlocks(struct InsightKickMemList *list)
{
    APTR listAddr;
    ULONG listLen;
    APTR journalAddr;
    ULONG journalLen;

    if (list == NULL) {
        return;
    }

    listAddr = list->ml_ME[0].me_Addr;
    listLen = list->ml_ME[0].me_Length;
    journalAddr = NULL;
    journalLen = 0;
    if (list->ml_NumEntries >= 2) {
        journalAddr = list->ml_ME[1].me_Addr;
        journalLen = list->ml_ME[1].me_Length;
    }

    if (journalAddr != NULL && journalLen != 0) {
        FreeMem(journalAddr, journalLen);
    }
    if (listAddr != NULL && listLen != 0) {
        FreeMem(listAddr, listLen);
    }
}

static VOID InitNewJournal(struct PersistentMemory *pm)
{
    if (pm == NULL) {
        return;
    }

    SetMem(pm, 0, sizeof(struct PersistentMemory));
    pm->magic = PERSISTENT_MAGIC;
    pm->version = PERSISTENT_VERSION;
    pm->size = sizeof(struct PersistentMemory);
    pm->kickTag = INSIGHT_KICK_TAG;
    CalculatePersistentChecksum();
}

static BOOL AllocateNewKickJournal(void)
{
    struct InsightKickMemList tpl;
    struct MemList *ml;
    struct InsightKickMemList *list;
    struct PersistentMemory *journal;
    ULONG result;

    SetMem(&tpl, 0, sizeof(tpl));
    tpl.ml_NumEntries = 2;
    tpl.ml_ME[0].me_Reqs = INSIGHT_KICKMEM_TYPE;
    tpl.ml_ME[0].me_Length = sizeof(struct InsightKickMemList);
    tpl.ml_ME[1].me_Reqs = INSIGHT_KICKMEM_TYPE;
    tpl.ml_ME[1].me_Length = sizeof(struct PersistentMemory);

    ml = AllocEntry((struct MemList *)&tpl);
    result = (ULONG)ml;
    if (ml == NULL || (result & 0x80000000UL) != 0) {
        return FALSE;
    }

    /*
     * AllocEntry() returns a header it allocated from ordinary memory (often
     * Fast RAM, which is not configured yet when exec walks KickMemPtr on
     * reset) and which is not one of its own entries. As in ramdrive.device,
     * copy the header into entry 0, which is MEMF_KICK and describes itself,
     * and drop the AllocEntry() header.
     */
    list = (struct InsightKickMemList *)ml->ml_ME[0].me_Addr;
    if (list == NULL) {
        FreeEntry(ml);
        return FALSE;
    }
    CopyMem(ml, list, sizeof(struct InsightKickMemList));
    FreeMem(ml, sizeof(struct InsightKickMemList));
    list->ml_Node.ln_Succ = NULL;
    list->ml_Node.ln_Pred = NULL;
    list->ml_Node.ln_Type = NT_MEMORY;
    list->ml_Node.ln_Pri = 0;
    list->ml_Node.ln_Name = NULL;

    journal = (struct PersistentMemory *)list->ml_ME[1].me_Addr;
    if (journal == NULL || TypeOfMem(journal) == 0) {
        FreeKickBlocks(list);
        return FALSE;
    }

    gKickList = list;
    persistentMemory = journal;
    InitNewJournal(journal);

    if (!RegisterKickList(list)) {
        FreeKickBlocks(list);
        gKickList = NULL;
        persistentMemory = NULL;
        return FALSE;
    }

    gJournalRecovered = FALSE;
    return TRUE;
}

BOOL AttachRecoveredJournal(void)
{
    struct InsightKickMemList *list;
    struct PersistentMemory *recovered;

    gJournalRecovered = FALSE;
    gKickWeRegistered = FALSE;
    gKickList = NULL;
    persistentMemory = NULL;

    list = FindKickList(&recovered, FALSE);
    if (list == NULL || recovered == NULL) {
        return FALSE;
    }

    if (!ValidateJournalPtr(recovered)) {
        return FALSE;
    }

    return BindRecoveredJournal(list, recovered);
}

BOOL InitializePersistentMemory(ULONG bootAlertNum, ULONG bootAlertTask)
{
    struct InsightKickMemList *list;
    struct PersistentMemory *recovered;
    BOOL ok;

    gJournalRecovered = FALSE;
    gKickWeRegistered = FALSE;
    gKickList = NULL;
    persistentMemory = NULL;

    list = FindKickList(&recovered, FALSE);
    if (list != NULL && recovered != NULL && ValidateJournalPtr(recovered)) {
        ok = BindRecoveredJournal(list, recovered);
        if (ok && !JournalRotatedThisBoot()) {
            RotateJournalForNewBoot(recovered, bootAlertNum, bootAlertTask);
            MarkJournalRotatedThisBoot();
        }
        return ok;
    }

    /* Tagged but corrupt or an older layout: only resident may remove our own block */
    if (list != NULL && recovered != NULL && JournalHasInsightTag(recovered)) {
        DetachAndFreeKickList(list);
    }

    ok = AllocateNewKickJournal();
    if (ok) {
        /* A restart later in this boot must not rotate this boot's data into prev */
        persistentMemory->bootAlertNum = bootAlertNum;
        persistentMemory->bootAlertTask = bootAlertTask;
        CalculatePersistentChecksum();
        MarkJournalRotatedThisBoot();
    }
    return ok;
}

VOID ShutdownPersistentMemory(void)
{
    struct InsightKickMemList *list;

    list = gKickList;

    if (gKickWeRegistered && list != NULL) {
        UnregisterKickList(list);
        FreeKickBlocks(list);
    }

    gKickList = NULL;
    persistentMemory = NULL;
    gKickWeRegistered = FALSE;
    gJournalRecovered = FALSE;
}

BOOL ReleasePersistentMemory(void)
{
    struct InsightKickMemList *list;
    struct PersistentMemory *recovered;
    BOOL released;

    released = FALSE;
    while ((list = FindKickList(&recovered, TRUE)) != NULL) {
        DetachAndFreeKickList(list);
        released = TRUE;
    }

    gKickList = NULL;
    persistentMemory = NULL;
    gJournalRecovered = FALSE;
    return released;
}

struct PersistentMemory *GetPersistentMemory(void)
{
    return persistentMemory;
}

static BOOL ValidateJournalPtr(struct PersistentMemory *pm)
{
    ULONG originalChecksum;
    ULONG calculatedChecksum;

    if (pm == NULL) {
        return FALSE;
    }
    if (pm->magic != PERSISTENT_MAGIC || !JournalHasInsightTag(pm)) {
        return FALSE;
    }
    if ((pm->version & 0xFFFF0000UL) != (PERSISTENT_VERSION & 0xFFFF0000UL)) {
        return FALSE;
    }
    if (pm->size != sizeof(struct PersistentMemory)) {
        return FALSE;
    }
    if (!JournalMemoryReadable(pm, pm->size)) {
        return FALSE;
    }
    if (pm->taskInfo.taskCount > PERSISTENT_MAX_TASKS ||
        pm->prevTaskCount > PERSISTENT_MAX_TASKS) {
        return FALSE;
    }

    originalChecksum = pm->checksum;
    pm->checksum = 0;
    calculatedChecksum = CalculateChecksum((UBYTE *)pm, pm->size);
    pm->checksum = originalChecksum;

    return (BOOL)(calculatedChecksum == originalChecksum);
}

BOOL ValidatePersistentMemory(void)
{
    return ValidateJournalPtr(persistentMemory);
}

VOID UpdatePersistentMemory(void)
{
    if (persistentMemory == NULL) {
        return;
    }
    UpdateTaskListInPersistentMemory();
}

VOID CalculatePersistentChecksum(void)
{
    if (persistentMemory == NULL) {
        return;
    }

    persistentMemory->checksum = 0;
    persistentMemory->checksum = CalculateChecksum((UBYTE *)persistentMemory,
        sizeof(struct PersistentMemory));
}

VOID UpdateTaskListInPersistentMemory(void)
{
    struct List *readyList;
    struct List *waitList;
    struct Node *node;
    struct Node *readyTail;
    struct Node *waitTail;
    struct PersistentTaskInfo *slot;
    ULONG taskCount;

    if (persistentMemory == NULL) {
        return;
    }
    if (InsightEnsureSysBase() == NULL) {
        return;
    }

    taskCount = 0;

    Forbid();

    ClearTaskList();

    /* The running task is in neither list */
    if (SysBase->ThisTask != NULL) {
        slot = &persistentMemory->taskInfo.tasks[taskCount];
        slot->taskAddress = (ULONG)SysBase->ThisTask;
        CopyTaskName(SysBase->ThisTask, slot->taskName);
        taskCount++;
    }

    /*
     * Exec doubly-linked list (lists.h): lh_Head is struct Node *.
     * Walk until node reaches lh_Tail sentinel (lists.i NEWLIST/TSTNODE).
     */
    readyList = &SysBase->TaskReady;
    readyTail = (struct Node *)&readyList->lh_Tail;
    node = readyList->lh_Head;
    while (node != NULL && node != readyTail && taskCount < PERSISTENT_MAX_TASKS) {
        slot = &persistentMemory->taskInfo.tasks[taskCount];
        slot->taskAddress = (ULONG)node;
        CopyTaskName((struct Task *)node, slot->taskName);
        taskCount++;
        node = node->ln_Succ;
    }

    waitList = &SysBase->TaskWait;
    waitTail = (struct Node *)&waitList->lh_Tail;
    node = waitList->lh_Head;
    while (node != NULL && node != waitTail && taskCount < PERSISTENT_MAX_TASKS) {
        slot = &persistentMemory->taskInfo.tasks[taskCount];
        slot->taskAddress = (ULONG)node;
        CopyTaskName((struct Task *)node, slot->taskName);
        taskCount++;
        node = node->ln_Succ;
    }

    persistentMemory->taskInfo.taskCount = taskCount;
    persistentMemory->taskInfo.lastTaskUpdate++;
    persistentMemory->lastUpdate++;
    CalculatePersistentChecksum();

    Permit();
}

static BOOL FindInTable(struct PersistentTaskInfo *table, ULONG count,
    ULONG taskAddress, STRPTR *taskName)
{
    ULONG i;

    if (count > PERSISTENT_MAX_TASKS) {
        count = PERSISTENT_MAX_TASKS;
    }
    for (i = 0; i < count; i++) {
        if (table[i].taskAddress == taskAddress && table[i].taskName[0] != '\0') {
            *taskName = (STRPTR)table[i].taskName;
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Pick the snapshot table for the boot the alert was raised in.
 *
 * Not rotated this boot (resident not started yet): tasks still holds the
 * previous boot's last snapshot, and that is the boot the alert is from.
 *
 * Rotated: an alert equal to the one exec held when the resident started
 * (bootAlert*) is from the previous boot, so prevTasks; any other alert
 * was raised in this boot, so the live snapshot in tasks.
 */
BOOL FindTaskNameByAddress(ULONG alertNum, ULONG taskAddress, STRPTR *taskName,
    BOOL *fromPreviousBoot)
{
    struct PersistentMemory *pm;
    BOOL previous;

    pm = persistentMemory;
    previous = TRUE;
    if (fromPreviousBoot != NULL) {
        *fromPreviousBoot = FALSE;
    }
    if (pm == NULL || taskName == NULL || taskAddress == 0) {
        return FALSE;
    }

    if (JournalRotatedThisBoot()) {
        /* A 2.0 journal rotated by an older build has no boot alert recorded */
        if (pm->version >= 0x00020001UL &&
            (alertNum != pm->bootAlertNum || taskAddress != pm->bootAlertTask)) {
            previous = FALSE;
        }
        if (fromPreviousBoot != NULL) {
            *fromPreviousBoot = previous;
        }
        if (previous) {
            return FindInTable(pm->prevTasks, pm->prevTaskCount, taskAddress, taskName);
        }
    }

    return FindInTable(pm->taskInfo.tasks, pm->taskInfo.taskCount, taskAddress, taskName);
}

VOID ClearTaskList(void)
{
    if (persistentMemory == NULL) {
        return;
    }

    persistentMemory->taskInfo.taskCount = 0;
    SetMem(persistentMemory->taskInfo.tasks, 0, sizeof(persistentMemory->taskInfo.tasks));
}

ULONG CalculateChecksum(UBYTE *data, ULONG size)
{
    ULONG checksum;
    ULONG i;

    checksum = 0;
    for (i = 0; i < size; i++) {
        checksum = (checksum << 1) + data[i];
    }
    return checksum;
}

BOOL IsMemoryValid(struct PersistentMemory *memory)
{
    if (memory == NULL) {
        return FALSE;
    }
    if ((ULONG)memory < 0x1000UL) {
        return FALSE;
    }
    if (memory->magic != PERSISTENT_MAGIC) {
        return FALSE;
    }
    return TRUE;
}

BOOL WasPersistentMemoryRecovered(void)
{
    return gJournalRecovered;
}

static VOID PrintTaskTable(CONST_STRPTR label, struct PersistentTaskInfo *table,
    ULONG count)
{
    ULONG i;
    STRPTR tname;

    if (count > PERSISTENT_MAX_TASKS) {
        Printf("Insight: WARNING: taskCount=%lu exceeds max %lu\n",
            count, (ULONG)PERSISTENT_MAX_TASKS);
        count = PERSISTENT_MAX_TASKS;
    }

    Printf("Insight: Task snapshots, %s (%lu):\n", label, count);
    if (count == 0) {
        Printf("Insight:   (none)\n");
        return;
    }
    for (i = 0; i < count; i++) {
        tname = (STRPTR)table[i].taskName;
        if (tname[0] == '\0') {
            tname = (STRPTR)"(no name)";
        }
        Printf("Insight:   [%lu] task=0x%08lx name=\"%s\"\n",
            i, table[i].taskAddress, tname);
    }
}

VOID PrintPersistentJournalReport(CONST_STRPTR context)
{
    struct PersistentMemory *pm;
    struct PersistentMemory *orphan;
    BOOL valid;
    BOOL rotated;
    CONST_STRPTR label;

    label = context;
    if (label == NULL) {
        label = (CONST_STRPTR)"Insight";
    }

    Printf("\nInsight: --- KickMem journal [%s] ---\n", label);

    pm = persistentMemory;
    if (pm == NULL) {
        FindKickList(&orphan, FALSE);
        if (orphan != NULL) {
            Printf("Insight: KickMem block at 0x%08lx not attached "
                "(size=%lu version=0x%08lx, expected size=%lu version=0x%08lx)\n",
                (ULONG)orphan, orphan->size, orphan->version,
                (ULONG)sizeof(struct PersistentMemory), PERSISTENT_VERSION);
            Printf("Insight: Run \"Insight RELEASEJOURNAL\" to drop an old or corrupt block\n");
        } else {
            Printf("Insight: No persistent journal in KickMem (not found)\n");
        }
        Printf("Insight: --- end ---\n\n");
        return;
    }

    if (gJournalRecovered) {
        Printf("Insight: Attached recovered journal at 0x%08lx\n", (ULONG)pm);
    } else {
        Printf("Insight: Attached new journal at 0x%08lx\n", (ULONG)pm);
    }

    if (gKickList != NULL) {
        Printf("Insight: Kick list 0x%08lx entries=%lu registered=%s\n",
            (ULONG)gKickList,
            (ULONG)gKickList->ml_NumEntries,
            gKickWeRegistered ? "yes" : "no");
    }

    valid = ValidateJournalPtr(pm);
    rotated = JournalRotatedThisBoot();
    Printf("Insight: Header: magic=0x%08lx version=0x%08lx size=%lu boot=%lu\n",
        pm->magic, pm->version, pm->size, pm->bootCount);
    Printf("Insight:          checksum=0x%08lx (%s) snapshots=%lu rotated=%s\n",
        pm->checksum, valid ? "valid" : "INVALID", pm->taskInfo.lastTaskUpdate,
        rotated ? "yes" : "no");
    if (rotated && pm->version >= 0x00020001UL) {
        Printf("Insight:          alert at boot=0x%08lx task=0x%08lx (previous boot)\n",
            pm->bootAlertNum, pm->bootAlertTask);
    }

    if (rotated) {
        PrintTaskTable((CONST_STRPTR)"previous boot", pm->prevTasks, pm->prevTaskCount);
        PrintTaskTable((CONST_STRPTR)"this boot", pm->taskInfo.tasks,
            pm->taskInfo.taskCount);
    } else {
        PrintTaskTable((CONST_STRPTR)"last snapshot", pm->taskInfo.tasks,
            pm->taskInfo.taskCount);
    }

    Printf("Insight: --- end ---\n\n");
}

/*
 * Insight reset-proof startup module: installation and rescue record.
 *
 * The module (insight_bootmod.a) is copied into one MEMF_KICK block that
 * is listed on KickMemPtr (so exec keeps it across a reset) and whose
 * RomTag is listed on KickTagPtr (so exec runs it during every boot). The
 * block also holds the rescue record the module fills in. Like the journal
 * it stays installed when the resident quits, until RELEASEJOURNAL.
 *
 * C89 / ANSI C.
 */

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/nodes.h>
#include <proto/exec.h>

#include "persistent_memory.h"
#include "insight_boot.h"

#define KICK_WALK_LIMIT 64
#define KICKTAG_WALK_LIMIT 256

extern struct ExecBase *SysBase;

typedef APTR __asm (*BootFixupFunc)(register __a0 APTR rescue);

static struct InsightBootBlock *gBootBlock = NULL;

static ULONG ModuleCodeSize(VOID);
static ULONG ModuleCodeSum(VOID);
static struct InsightBootBlock *FindBootBlock(VOID);
static BOOL TagTableLinked(ULONG *table);
static VOID UnlinkTagTable(ULONG *table);
static VOID UnlinkKickNode(struct Node *node);
static VOID RemoveBootBlock(struct InsightBootBlock *bb);
static VOID CopyBounded(UBYTE *dst, CONST_STRPTR src, ULONG size);

static ULONG ModuleCodeSize(VOID)
{
    return (ULONG)(InsightBootModuleEnd - InsightBootModule);
}

static ULONG ModuleCodeSum(VOID)
{
    ULONG sum;
    ULONG size;
    ULONG i;

    sum = 0;
    size = ModuleCodeSize();
    for (i = 0; i < size; i++) {
        sum = (sum << 1) + (sum >> 31) + (ULONG)InsightBootModule[i];
    }
    return sum;
}

/*
 * Our block on KickMemPtr: a single-entry MemList that describes itself
 * and carries INSIGHT_BOOT_MAGIC.
 */
static struct InsightBootBlock *FindBootBlock(VOID)
{
    struct Node *n;
    struct InsightBootBlock *bb;
    ULONG walks;
    ULONG len;

    walks = 0;
    n = (struct Node *)SysBase->KickMemPtr;
    while (n != NULL && walks < KICK_WALK_LIMIT) {
        walks++;
        if (TypeOfMem(n) == 0) {
            break;
        }
        bb = (struct InsightBootBlock *)n;
        if (bb->bb_List.ml_NumEntries == 1 &&
            bb->bb_List.ml_ME[0].me_Addr == (APTR)bb) {
            len = bb->bb_List.ml_ME[0].me_Length;
            if (len >= sizeof(struct InsightBootBlock) &&
                TypeOfMem((APTR)((UBYTE *)bb + len - 1)) != 0 &&
                bb->bb_Magic == INSIGHT_BOOT_MAGIC &&
                sizeof(struct InsightBootBlock) + bb->bb_CodeSize <= len &&
                bb->bb_Rescue.magic == INSIGHT_RESCUE_MAGIC) {
                return bb;
            }
        }
        n = n->ln_Succ;
    }
    return NULL;
}

/*
 * KickTagPtr: arrays of RomTag pointers ending in 0; an entry with bit 31
 * set links to the next array.
 */
static BOOL TagTableLinked(ULONG *table)
{
    ULONG *p;
    ULONG walks;

    p = (ULONG *)SysBase->KickTagPtr;
    walks = 0;
    while (p != NULL && walks < KICKTAG_WALK_LIMIT) {
        walks++;
        if (p == table) {
            return TRUE;
        }
        if (TypeOfMem(p) == 0 || *p == 0) {
            break;
        }
        if ((*p & 0x80000000UL) != 0) {
            p = (ULONG *)(*p & 0x7FFFFFFFUL);
        } else {
            p++;
        }
    }
    return FALSE;
}

/* Called in Forbid() */
static VOID UnlinkTagTable(ULONG *table)
{
    ULONG *p;
    ULONG next;
    ULONG walks;

    next = table[1];
    if ((ULONG *)SysBase->KickTagPtr == table) {
        SysBase->KickTagPtr = (next != 0) ? (APTR)(next & 0x7FFFFFFFUL) : NULL;
        return;
    }

    p = (ULONG *)SysBase->KickTagPtr;
    walks = 0;
    while (p != NULL && walks < KICKTAG_WALK_LIMIT) {
        walks++;
        if (TypeOfMem(p) == 0 || *p == 0) {
            break;
        }
        if ((*p & 0x80000000UL) != 0) {
            if ((ULONG *)(*p & 0x7FFFFFFFUL) == table) {
                *p = next;
                return;
            }
            p = (ULONG *)(*p & 0x7FFFFFFFUL);
        } else {
            p++;
        }
    }
}

/* Called in Forbid(). KickMemPtr is singly linked through ln_Succ. */
static VOID UnlinkKickNode(struct Node *node)
{
    struct Node **prev;
    struct Node *n;
    ULONG walks;

    prev = (struct Node **)&SysBase->KickMemPtr;
    n = (struct Node *)SysBase->KickMemPtr;
    walks = 0;
    while (n != NULL && walks < KICK_WALK_LIMIT) {
        walks++;
        if (n == node) {
            *prev = n->ln_Succ;
            n->ln_Succ = NULL;
            return;
        }
        prev = &n->ln_Succ;
        n = n->ln_Succ;
    }
}

static VOID RemoveBootBlock(struct InsightBootBlock *bb)
{
    ULONG len;

    if (bb == NULL) {
        return;
    }
    len = bb->bb_List.ml_ME[0].me_Length;

    Forbid();
    if (TagTableLinked(bb->bb_TagTable)) {
        UnlinkTagTable(bb->bb_TagTable);
    }
    UnlinkKickNode(&bb->bb_List.ml_Node);
    SysBase->KickCheckSum = (APTR)SumKickData();
    if (gBootBlock == bb) {
        gBootBlock = NULL;
    }
    bb->bb_Magic = 0;
    Permit();

    FreeMem(bb, len);
}

static VOID CopyBounded(UBYTE *dst, CONST_STRPTR src, ULONG size)
{
    ULONG i;

    i = 0;
    if (src != NULL) {
        while (i < size - 1 && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    while (i < size) {
        dst[i] = '\0';
        i++;
    }
}

BOOL InsightBootInstall(VOID)
{
    struct InsightBootBlock *bb;
    UBYTE *code;
    APTR romTag;
    ULONG codeSize;
    ULONG codeSum;
    ULONG size;

    codeSize = ModuleCodeSize();
    codeSum = ModuleCodeSum();

    /* Keep the module from an earlier boot: its record describes this boot */
    bb = FindBootBlock();
    if (bb != NULL) {
        if (bb->bb_CodeSize == codeSize && bb->bb_CodeSum == codeSum &&
            TagTableLinked(bb->bb_TagTable)) {
            gBootBlock = bb;
            return TRUE;
        }
        RemoveBootBlock(bb);
    }

    size = sizeof(struct InsightBootBlock) + codeSize;
    bb = (struct InsightBootBlock *)AllocMem(size, INSIGHT_KICKMEM_TYPE | MEMF_CLEAR);
    if (bb == NULL) {
        return FALSE;
    }

    bb->bb_List.ml_Node.ln_Type = NT_MEMORY;
    bb->bb_List.ml_NumEntries = 1;
    bb->bb_List.ml_ME[0].me_Reqs = INSIGHT_KICKMEM_TYPE;
    bb->bb_List.ml_ME[0].me_Addr = (APTR)bb;
    bb->bb_List.ml_ME[0].me_Length = size;
    bb->bb_Magic = INSIGHT_BOOT_MAGIC;
    bb->bb_CodeSize = codeSize;
    bb->bb_CodeSum = codeSum;
    bb->bb_Rescue.magic = INSIGHT_RESCUE_MAGIC;
    bb->bb_Rescue.version = INSIGHT_RESCUE_VERSION;

    code = (UBYTE *)(bb + 1);
    CopyMem(InsightBootModule, code, codeSize);
    CacheClearU();
    romTag = ((BootFixupFunc)code)((APTR)&bb->bb_Rescue);
    CacheClearU();

    Forbid();
    bb->bb_TagTable[0] = (ULONG)romTag;
    bb->bb_TagTable[1] = (SysBase->KickTagPtr != NULL) ?
        ((ULONG)SysBase->KickTagPtr | 0x80000000UL) : 0;
    SysBase->KickTagPtr = (APTR)bb->bb_TagTable;
    bb->bb_List.ml_Node.ln_Succ = (struct Node *)SysBase->KickMemPtr;
    SysBase->KickMemPtr = (APTR)bb;
    SysBase->KickCheckSum = (APTR)SumKickData();
    Permit();

    gBootBlock = bb;
    return TRUE;
}

BOOL InsightBootAttach(VOID)
{
    gBootBlock = FindBootBlock();
    return (BOOL)(gBootBlock != NULL);
}

BOOL InsightBootRelease(VOID)
{
    struct InsightBootBlock *bb;
    BOOL released;

    released = FALSE;
    while ((bb = FindBootBlock()) != NULL) {
        RemoveBootBlock(bb);
        released = TRUE;
    }
    gBootBlock = NULL;
    return released;
}

VOID InsightBootSetPending(ULONG alertNum, ULONG taskAddr, CONST_STRPTR taskName,
    CONST_STRPTR command)
{
    struct InsightRescue *rs;

    if (gBootBlock == NULL || alertNum == 0) {
        return;
    }

    Forbid();
    /* RELEASEJOURNAL from another Insight may have freed it meanwhile */
    if (FindBootBlock() != gBootBlock) {
        gBootBlock = NULL;
        Permit();
        return;
    }
    rs = &gBootBlock->bb_Rescue;
    CopyBounded(rs->pendingName, taskName, RESCUE_NAME_LEN);
    CopyBounded(rs->pendingCommand, command, RESCUE_COMMAND_LEN);
    rs->pendingTask = taskAddr;
    rs->pendingAlert = alertNum;
    Permit();
}

BOOL InsightBootLookup(ULONG alertNum, ULONG taskAddr, STRPTR *taskName,
    STRPTR *command)
{
    struct InsightRescue *rs;

    if (taskName != NULL) {
        *taskName = NULL;
    }
    if (command != NULL) {
        *command = NULL;
    }
    if (gBootBlock == NULL || taskAddr == 0) {
        return FALSE;
    }
    rs = &gBootBlock->bb_Rescue;
    if (rs->source == RESCUE_SOURCE_NONE ||
        rs->alertNum != alertNum || rs->alertTask != taskAddr) {
        return FALSE;
    }
    if (rs->taskName[RESCUE_NAME_LEN - 1] != '\0' ||
        rs->command[RESCUE_COMMAND_LEN - 1] != '\0') {
        return FALSE;
    }

    if (taskName != NULL && rs->taskName[0] != '\0') {
        *taskName = (STRPTR)rs->taskName;
    }
    if (command != NULL && rs->command[0] != '\0') {
        *command = (STRPTR)rs->command;
    }
    return (BOOL)(rs->taskName[0] != '\0' || rs->command[0] != '\0');
}

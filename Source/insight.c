/*
 * After meditiation comes... Insight
 *
 * Copyright (c) 2025-26 amigazen project
 * Licensed under BSD 2-Clause License
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/alerts.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/classusr.h>
#include <classes/requester.h>
#include <reaction/reaction_macros.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <clib/alib_protos.h>
#include <intuition/classes.h>
#include <proto/intuition.h>
#include <proto/dos.h>
#include <proto/requester.h>
#include <proto/utility.h>
#include <proto/graphics.h>
#include <dos/rdargs.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <proto/icon.h>
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <exec/lists.h>
#include <devices/timer.h>
#include "error_codes.h"
#include "persistent_memory.h"
#include "insight_resident.h"
#include "insight_boot.h"

extern void exit(int status);

/* External error table reference */
extern struct ErrorInfo errorTable[];
extern const ULONG ERROR_TABLE_SIZE;

/* Forward declarations */
VOID ShowErrorDialog(ULONG errorCode, STRPTR description, STRPTR explanation, ULONG taskID);
BOOL InitializeLibraries(VOID);
VOID Cleanup(VOID);
BOOL InitializeApplication(VOID);
STRPTR WordWrapText(STRPTR text, ULONG maxWidth, struct Screen *screen);
VOID SafeExit(int status);  /* Safe exit with cleanup */
ULONG HexStringToULong(STRPTR hexString);  /* Convert hex string to ULONG */
ULONG ParseLastAlert(ULONG *taskID);  /* Parse LastAlert array and return error code */
BOOL LooksLikeHexNumber(STRPTR str);  /* Check if string looks like a hex number */
BOOL ValidateHexErrorCode(STRPTR hexString);  /* Validate that string is exactly 8 hex digits */
static STRPTR ResolveTaskNameFromAddress(ULONG alertNum, ULONG taskID);
static VOID PrintInsightReport(ULONG errorCode, ULONG taskID, STRPTR description, STRPTR explanation);
static VOID FormatTaskLine(char *out, ULONG outSize, ULONG alertNum, ULONG taskID,
    CONST_STRPTR boldOn, CONST_STRPTR boldOff);
static VOID FormatTaskLineNamed(char *out, ULONG outSize, ULONG taskID,
    CONST_STRPTR name, CONST_STRPTR command, CONST_STRPTR boldOn, CONST_STRPTR boldOff);
static LONG ShowInsightRequester(CONST_STRPTR title, ULONG image, CONST_STRPTR gadgets,
    STRPTR body);
static BOOL ReadLastAlertZeroPageBlitter(ULONG *outAlert, ULONG *outTask);
static BOOL WriteLastAlertZeroPageBlitter(ULONG alertNum, ULONG taskAddr);
static BOOL BlitZeroPageAlert(ULONG *alertNum, ULONG *taskAddr, BOOL toZeroPage);
static BOOL ArgEquals(const char *arg, const char *keyword);
static BOOL ToolTypeEnabled(struct WBStartup *wbs, const char *name);
static VOID ResidentNotify(BOOL fromWorkbench, CONST_STRPTR text);
static int HandleResidentMode(BOOL fromWorkbench, struct WBStartup *wbs, BOOL alertPatch);
static VOID __saveds ResidentEntry(VOID);
struct InsightPortMsg;
static struct MsgPort *InsightFindResidentPort(VOID);
static BOOL InsightInstallResidentSemaphore(VOID);
static VOID InsightRemoveResidentSemaphore(VOID);
static BOOL InsightSendResidentQuit(struct Process *launcher, BPTR *segList);
static VOID ResidentDrainControlPort(VOID);
static VOID ResidentDetachControlPort(VOID);
static VOID ResidentShutdown(VOID);
static VOID InsightDetachLoadSegment(BOOL fromWorkbench, struct WBStartup *wbs);
static VOID ResidentSignalParent(VOID);
static VOID ResidentHandleQuit(struct InsightPortMsg *pm);
static BOOL ResidentJournalTimerStart(VOID);
static VOID ResidentJournalTimerStop(VOID);
static VOID ResidentJournalTimerQueue(VOID);
static VOID ResidentJournalTimerHandle(VOID);
static BOOL InsightWaitForResidentExit(VOID);
static BOOL ResidentProcessControlPort(BOOL *done);
static VOID InsightCleanupOrphanPort(struct MsgPort *port);
static VOID InsightReleasePortMsg(struct InsightPortMsg *pm);
struct InsightAlertMsg;
static VOID AlertMsgComplete(struct InsightAlertMsg *am, ULONG choice);
static BOOL InstallAlertPatch(VOID);
static VOID RemoveAlertPatch(VOID);
static VOID ResidentShowAlert(struct InsightAlertMsg *am);
static BOOL ResidentOpenLibraries(VOID);
static VOID ResidentSelectLibraries(VOID);
static VOID ResidentCloseLibraries(VOID);
VOID __saveds __asm InsightAlertPatch(register __d7 ULONG alertNum,
                                      register __a0 ULONG *callerSP,
                                      register __a6 struct ExecBase *sysBase);
static BOOL AddressReadable(ULONG address);
static VOID ReadTaskNames(struct Task *task, char *taskName, ULONG taskNameSize,
    char *command, ULONG commandSize);
static BOOL GetTaskStackBounds(struct Task *task, ULONG sp, ULONG *lower, ULONG *upper);
static BOOL SegTrackerLookup(ULONG address, ULONG lineAddr, char *out, ULONG outSize);
static VOID FormatAlertLocation(char *out, ULONG outSize, struct Task *task, ULONG *callerSP,
    struct InsightTrapRecord *trap, ULONG *locAddr);
static BOOL LooksLikeReturnAddress(ULONG addr);
static VOID FormatAlertStack(char *out, ULONG outSize, struct Task *task, ULONG *callerSP);
static VOID FormatAlertTrace(char *out, ULONG outSize, struct Task *task, ULONG *callerSP,
    struct InsightTrapRecord *trap, ULONG skipAddr);
static CONST_STRPTR CommandToShow(CONST_STRPTR taskName, CONST_STRPTR command);
static BOOL InstallTrapHandler(VOID);
static VOID RemoveTrapHandler(VOID);
static VOID ReplaceTaskTrapCode(APTR from, APTR to);
static BOOL TakeTrapRecord(ULONG taskAddr, ULONG alertNum, struct InsightTrapRecord *out);


/* Library base pointers */
extern struct ExecBase *SysBase;
extern struct IntuitionBase *IntuitionBase;
extern struct Library *UtilityBase;
extern struct GfxBase *GfxBase;

/* Reaction class library bases */
struct ClassLibrary *RequesterBase = NULL;

/* Reaction class handles */
Class *RequesterClass = NULL;

const char verstag[] = "$VER: Insight 47.8 (27.12.2026)\n";
const char stack_cookie[] = "$STACK: 8192\n";
long oslibversion  = 47L; 

/* Resident mode globals */
struct MsgPort *gInsightPort = NULL;
struct Task *gResidentTask = NULL;
static struct Task *gResidentParentTask = NULL;
static BOOL gInsightPortPublic = FALSE;
static BPTR gResidentSegList = 0;

/* Resident port messages (keep simple) */
struct InsightPortMsg {
    struct Message msg;
    ULONG command;
    ULONG alertNum;
    ULONG taskPtr;
    /*
     * QUIT reply only: the resident's detached seglist. The resident cannot
     * UnLoadSeg the code it is running, so the stopping instance does it once
     * the resident process has gone. External senders (TestAlert) use the
     * shorter layout without this field; mn_Length tells them apart.
     */
    BPTR segList;
};

#define INSIGHT_CMD_QUIT      1UL
#define INSIGHT_CMD_ALERT     2UL   /* sent by unittest/TestAlert */
#define INSIGHT_CMD_SHOWALERT 3UL   /* sent by the Alert() patch */

/*
 * ALERTPATCH: the patched Alert() runs on the faulting task's stack, which
 * may be small and is not trusted, so it only posts this message (built on
 * that stack) to the resident and sleeps on SIGF_SINGLE. The resident shows
 * the requester on its own stack and writes the choice back. The prefix
 * matches struct InsightPortMsg so the port can be drained by command.
 */
struct InsightAlertMsg {
    struct Message msg;
    ULONG command;
    ULONG alertNum;
    ULONG taskPtr;
    volatile ULONG choice;
    volatile ULONG done;
    ULONG *callerSP;            /* caller's SP at Alert(): [0] = return address */
};

#define ALERT_CHOICE_CONTINUE 0UL   /* return from Alert() */
#define ALERT_CHOICE_SUSPEND  1UL   /* dead-end: put the task to sleep */
#define ALERT_CHOICE_REBOOT   2UL   /* dead-end: resident records + ColdReboot() */
#define ALERT_CHOICE_FALLBACK 3UL   /* hand over to the original Alert() */

/* Exec Alert() LVO */
#define LVO_ALERT (-108)

typedef VOID __asm (*AlertFunc)(register __d7 ULONG, register __a6 struct ExecBase *);

/*
 * The vector points at a small jump stub rather than at our code (SFPatch
 * style): if someone patches Alert() on top of us, removal retargets the
 * stub to the original and leaves it allocated, so our code can still be
 * unloaded without breaking their chain.
 *
 * The stub first copies the caller's SP into A0 (scratch for Alert(),
 * which only takes D7), so the patch knows the return address and where
 * the caller's stack is without relying on the compiler's frame layout.
 */
struct AlertJmpStub {
    UWORD as_MoveSP;            /* 0x204F = MOVEA.L A7,A0 */
    UWORD as_Jmp;               /* 0x4EF9 = JMP abs.l */
    APTR  as_Target;
};

/*
 * SegTracker's public semaphore. The fields through seg_Find exist in
 * every version. From version 47, LOADSYMBOLS fills seg_FindSymbol:
 * with lineOut NULL it returns the nearest symbol and the offset from
 * it in *segOut; with lineOut non-NULL it returns the source file,
 * the offset from the start of that line in *segOut, and the line
 * number in *lineOut. Both calls must be made in Forbid(), and the
 * returned string copied before Permit().
 */
#define SEGTRACKER_SEM_NAME "SegTracker"
#define SEGTRACKER_SYMBOL_VERSION 47
typedef STRPTR __asm (*SegTrackFindFunc)(register __a0 ULONG address,
                                         register __a1 ULONG *segOut,
                                         register __a2 ULONG *lineOut);
struct SegTrackSem {
    struct SignalSemaphore seg_Semaphore;
    SegTrackFindFunc seg_Find;
    struct MinList seg_List;
    UWORD seg_Version;
    APTR seg_Self;
    BPTR seg_Segment;
    ULONG seg_UseCount;
    VOID (*seg_Remove)(VOID);
    SegTrackFindFunc seg_FindSymbol;
    ULONG seg_LoadSymbols;
};

/* How far up the caller's stack to look for a return address into a program */
#define ALERT_STACK_SCAN_LONGS 256
/* Stack trace: how far to scan, and how many frames fit in the requester */
#define ALERT_TRACE_SCAN_LONGS 512
#define ALERT_TRACE_FRAMES     8

/*
 * CPU trap handler (insight_trap.a), installed with ALERTPATCH. These are
 * referenced by name from the assembler code, so they are not static.
 */
volatile struct InsightTrapRecord gTrapRecords[INSIGHT_TRAP_RECORDS];
volatile ULONG gTrapNextRecord = 0;
volatile ULONG gTrapEnabled = 0;
APTR gTrapOldCode = NULL;
ULONG gTrapExcludeA = 0;
ULONG gTrapExcludeB = 0;

/* JMP stub on TaskTrapCode / tc_TrapCode, for the same reason as AlertJmpStub */
struct TrapJmpStub {
    UWORD ts_Jmp;               /* 0x4EF9 = JMP abs.l */
    APTR  ts_Target;
};
static struct TrapJmpStub *gTrapStub = NULL;

static BOOL gResidentAlertPatch = FALSE;      /* set by launcher before CreateNewProc */
static BOOL gResidentLibsOpen = FALSE;

/*
 * The resident's own library opens. IntuitionBase/GfxBase/UtilityBase are
 * the SAS/C auto-open globals, shared with the launcher (same seglist): the
 * launcher's exit code closes and may clear them after the resident has
 * started, so the resident keeps its bases here and puts them back into the
 * globals before each use (ResidentSelectLibraries).
 */
static struct Library *gResIntuitionBase = NULL;
static struct Library *gResGfxBase = NULL;
static struct Library *gResUtilityBase = NULL;
static struct AlertJmpStub *gAlertStub = NULL;
static AlertFunc gOldAlert = NULL;
static struct MsgPort *gAlertPort = NULL;     /* NULL = pass everything through */
static struct Task *gInputTask = NULL;
static volatile LONG gAlertPatchUsers = 0;    /* tasks inside InsightAlertPatch */

static struct MsgPort *gResSnapPort = NULL;
static struct TimeRequest *gResSnapReq = NULL;
static BOOL gResSnapPending = FALSE;

/* SegTracker-style semaphore in the resident process (like MySem in segtracker.c) */
static struct InsightSem gInsightSem;
static BOOL gInsightSemInstalled = FALSE;
static BOOL gResidentShutdownDone = FALSE;

#define INSIGHT_PORT_NAME "INSIGHT"
#define RESIDENT_SNAPSHOT_SECS 5

/* Application variables - none needed for this simple app */

/* Main entry point */
int main(int argc, char *argv[])
{
    struct ErrorInfo *errorInfo;
    ULONG guruCode;
    ULONG taskID;
    struct RDArgs *rdargs;
    BOOL testMode = FALSE;
    BOOL success;
    BOOL fromWorkbench;

    /*
     * SAS/C: a Workbench launch sets argc to 0 and passes the WBStartup
     * message as argv itself, not as argv[0]. The startup code replies
     * to Workbench when main returns, so the message is not replied here.
     */
    fromWorkbench = (argc == 0);

    if (fromWorkbench) {
        struct WBStartup *wbs = NULL;
        if (argv != NULL) {
            wbs = (struct WBStartup *)argv;
        }
        if (ToolTypeEnabled(wbs, "RELEASEJOURNAL")) {
            struct DosLibrary *wbDos;

            wbDos = NULL;
            if (DOSBase == NULL) {
                wbDos = (struct DosLibrary *)OpenLibrary("dos.library", 37);
                if (wbDos != NULL) {
                    DOSBase = wbDos;
                }
            }
            ReleasePersistentMemory();
            InsightBootRelease();
            if (wbDos != NULL) {
                CloseLibrary(wbDos);
                DOSBase = NULL;
            }
            SafeExit(RETURN_OK);
        }
        /* Support RESIDENT tooltype early */
        if (ToolTypeEnabled(wbs, "RESIDENT")) {
            return HandleResidentMode(TRUE, wbs, ToolTypeEnabled(wbs, "ALERTPATCH"));
        }
    }
    
    if (fromWorkbench) {
        /* Workbench mode: check SysBase LastAlert and show requester if error exists */
        /* Note: do not reply the WBStartup message; the startup code does that */
        /* The startup code will handle removing the message and replying to Workbench */
        
        /* Check SysBase LastAlert for errors */
        /* LastAlert[4] is an array containing the last 4 system alert codes */
        /* The 4 LONG values together form the complete error code */
        /* Note: We must be careful accessing SysBase fields - ensure system is stable */
        /* Validate that SysBase is accessible before accessing its fields */
        if (SysBase == NULL) {
            /* SysBase not available - exit cleanly */
            SafeExit(RETURN_FAIL);
        }

        /* Read resident journal only; do not register KickMem from Workbench */
        AttachRecoveredJournal();
        InsightBootAttach();

        /* Parse the LastAlert array to get the complete error code and task ID */
        guruCode = ParseLastAlert(&taskID);
        
        /* Check if there's actually an error code (not -1) */
        /* According to Amiga documentation, LastAlert[0] = -1 (0xFFFFFFFF) means no error */
        /* Additional safety check: ensure the value is reasonable (not corrupted) */
        if (guruCode == (ULONG)-1) {
            /* No error - LastAlert[0] = 0xFFFFFFFF means no error exists */
            SafeExit(RETURN_OK);
        } else if (guruCode == 0) {
            /* No error - LastAlert[0] = 0 means no error exists */
            SafeExit(RETURN_OK);
        } else {
            /* Error exists - parse the error code and show requester */
            if (!InitializeLibraries()) {
                SafeExit(RETURN_FAIL);
            }
            if (!InitializeApplication()) {
                Cleanup();
                SafeExit(RETURN_FAIL);
            }
            
            /* Parse the error code to get description and explanation */
            errorInfo = GainInsight(guruCode);
            if (errorInfo != NULL) {
                /* Found error in database - show with proper description */
                ShowErrorDialog(guruCode, errorInfo->description, errorInfo->insight, taskID);
                FreeErrorInfo(errorInfo);  /* Free allocated memory */
            } else {
                /* Error code not in database - show generic error dialog */
                ShowErrorDialog(guruCode, "Unknown Error", "This error is not recognized.", taskID);
            }
            
            Cleanup();
            
            SafeExit(RETURN_FAIL);  /* Exit with failure status since there was an error */
        }
    } else {
        /* Command line mode: parse arguments and handle accordingly */
        STRPTR args[5] = {NULL, NULL, NULL, NULL, NULL};
        STRPTR errorArg = NULL;
        int i;  /* C89 compliance - declare at start of block */
        int j;  /* C89 compliance - for implicit hex check */
        BOOL alertPatch;

        alertPatch = FALSE;
        
        /* First, check for implicit hex numbers before ReadArgs processing */
        /* This handles cases like "insight 8000000B" where no ERROR keyword is used */
        for (j = 1; j < argc; j++) {
            if (LooksLikeHexNumber(argv[j])) {
                /* Found a hex number - copy to buffer */
                static char errorBufferImplicit[32];
                int k;
                
                InsightZeroMem(errorBufferImplicit, sizeof(errorBufferImplicit));
                k = 0;
                while (k < sizeof(errorBufferImplicit) - 1 && argv[j][k] != '\0') {
                    errorBufferImplicit[k] = argv[j][k];
                    k++;
                }
                errorBufferImplicit[k] = '\0';
                errorArg = errorBufferImplicit;
                break;  /* Use first hex number found */
            }
        }
        
        /* Parse command line arguments */
        
        rdargs = ReadArgs("ERROR/K,GURU/S,RESIDENT/S,RELEASEJOURNAL/S,ALERTPATCH/S", (LONG *)args, NULL);
        if (rdargs != NULL) {
            /* Set flags */
            testMode = (args[1] != NULL);      /* GURU/S is a switch */
            alertPatch = (args[4] != NULL);    /* only used with RESIDENT */
            if (args[3] != NULL) {
                FreeArgs(rdargs);
                if (ReleasePersistentMemory()) {
                    Printf("Insight: KickMem journal released\n");
                } else {
                    Printf("Insight: No KickMem journal to release\n");
                }
                if (InsightBootRelease()) {
                    Printf("Insight: Startup module released\n");
                }
                return RETURN_OK;
            }
            if (args[2] != NULL) {
                FreeArgs(rdargs);
                return HandleResidentMode(FALSE, NULL, alertPatch);
            }
            
            /* Copy the string content before freeing the args */
            /* Only use ReadArgs result if we didn't already find an implicit hex number */
            if (args[0] != NULL && errorArg == NULL) {
                /* Use a local buffer to store the error argument */
                static char errorBuffer[32];  /* Buffer for error code (max 8 hex chars + 0x prefix + null) */
                
                /* Clear the buffer first */
                InsightZeroMem(errorBuffer, sizeof(errorBuffer));
                
                /* Try to copy the string manually character by character */
                i = 0;
                while (i < sizeof(errorBuffer) - 1 && args[0][i] != '\0') {
                    errorBuffer[i] = args[0][i];
                    i++;
                }
                errorBuffer[i] = '\0';  /* Ensure null termination */
                
                errorArg = errorBuffer;
            }
            /* If errorArg is still NULL here, we'll check for implicit hex numbers below */
            
            FreeArgs(rdargs);
        } else {
            /* Try manual parsing as fallback */
            for (i = 1; i < argc; i++) {
                if (ArgEquals(argv[i], "ALERTPATCH")) {
                    alertPatch = TRUE;
                }
            }
            for (i = 1; i < argc; i++) {
                /* Manual string comparison for ERROR= */
                if (argv[i][0] == 'E' && argv[i][1] == 'R' && argv[i][2] == 'R' && 
                    argv[i][3] == 'O' && argv[i][4] == 'R' && argv[i][5] == '=') {
                    /* Handle ERROR=value format for compatibility */
                    errorArg = argv[i] + 6;
                    break;
                } else if (argv[i][0] == 'E' && argv[i][1] == 'R' && argv[i][2] == 'R' && 
                           argv[i][3] == 'O' && argv[i][4] == 'R' && argv[i][5] == '\0' && i + 1 < argc) {
                    /* Handle ERROR value format (space separated) */
                    errorArg = argv[i + 1];
                    break;
                } else if (argv[i][0] == 'G' && argv[i][1] == 'U' && argv[i][2] == 'R' && 
                           argv[i][3] == 'U' && argv[i][4] == '\0') {
                    testMode = TRUE;
                } else if (argv[i][0] == 'R' && argv[i][1] == 'E' && argv[i][2] == 'S' &&
                           argv[i][3] == 'I' && argv[i][4] == 'D' && argv[i][5] == 'E' &&
                           argv[i][6] == 'N' && argv[i][7] == 'T' && argv[i][8] == '\0') {
                    return HandleResidentMode(FALSE, NULL, alertPatch);
                } else if (argv[i][0] == 'R' && argv[i][1] == 'E' && argv[i][2] == 'L' &&
                           argv[i][3] == 'E' && argv[i][4] == 'A' && argv[i][5] == 'S' &&
                           argv[i][6] == 'E' && argv[i][7] == 'J' && argv[i][8] == 'O' &&
                           argv[i][9] == 'U' && argv[i][10] == 'R' && argv[i][11] == 'N' &&
                           argv[i][12] == 'A' && argv[i][13] == 'L' && argv[i][14] == '\0') {
                    if (ReleasePersistentMemory()) {
                        Printf("Insight: KickMem journal released\n");
                    } else {
                        Printf("Insight: No KickMem journal to release\n");
                    }
                    if (InsightBootRelease()) {
                        Printf("Insight: Startup module released\n");
                    }
                    return RETURN_OK;
                } else if (errorArg == NULL && LooksLikeHexNumber(argv[i])) {
                    /* Implicit ERROR: if argument looks like a hex number, treat it as error code */
                    /* Copy to buffer to avoid issues with string pointers */
                    static char errorBufferFallback[32];
                    int k;
                    
                    InsightZeroMem(errorBufferFallback, sizeof(errorBufferFallback));
                    k = 0;
                    while (k < sizeof(errorBufferFallback) - 1 && argv[i][k] != '\0') {
                        errorBufferFallback[k] = argv[i][k];
                        k++;
                    }
                    errorBufferFallback[k] = '\0';
                    errorArg = errorBufferFallback;
                }
            }
        }
        
        /* If ReadArgs succeeded but didn't find ERROR, and we haven't found an implicit hex number yet, check again */
        /* (This handles the case where ReadArgs processed the arguments but didn't match ERROR keyword) */
        if (rdargs != NULL && errorArg == NULL) {
            for (j = 1; j < argc; j++) {
                if (LooksLikeHexNumber(argv[j])) {
                    /* Use a local buffer to store the error argument */
                    static char errorBufferReadArgs[32];  /* Buffer for error code (max 8 hex chars + 0x prefix + null) */
                    int k;  /* C89 compliance - character index */
                    
                    /* Clear the buffer first */
                    InsightZeroMem(errorBufferReadArgs, sizeof(errorBufferReadArgs));
                    
                    /* Copy the string manually character by character */
                    k = 0;
                    while (k < sizeof(errorBufferReadArgs) - 1 && argv[j][k] != '\0') {
                        errorBufferReadArgs[k] = argv[j][k];
                        k++;
                    }
                    errorBufferReadArgs[k] = '\0';  /* Ensure null termination */
                    
                    errorArg = errorBufferReadArgs;
                    break;
                }
            }
        }
        
        /* If we have arguments but ReadArgs failed and we didn't find any valid parameters, exit */
        if (argc > 1 && errorArg == NULL && !testMode) {
            SafeExit(RETURN_OK);
        }
        
        /* Initialize libraries */
        if (!InitializeLibraries()) {
            SafeExit(RETURN_FAIL);
        }
        
        /* Initialize application */
        if (!InitializeApplication()) {
            Cleanup();
            SafeExit(RETURN_FAIL);
        }
        
        /* Determine what to do based on parameters */
        if (errorArg != NULL) {
            /* ERROR parameter specified - parse and show specific error */
            /* First validate that it's exactly 8 hex digits */
            if (!ValidateHexErrorCode(errorArg)) {
                Printf("Error: Invalid error code format. Error code must be exactly 8 hexadecimal digits.\n");
                Printf("Example: 8000000B or 0x8000000B\n");
                success = FALSE;
            } else {
                guruCode = HexStringToULong(errorArg);
                
                /* Check if parsing was successful - HexStringToULong returns (ULONG)-1 for invalid input */
                if (guruCode != (ULONG)-1) {
                    errorInfo = GainInsight(guruCode);
                    if (errorInfo != NULL) {
                        if (testMode) {
                            ShowErrorDialog(guruCode, errorInfo->description, errorInfo->insight, 0);
                        }
                        /* Always show error information when ERROR parameter is specified */
                        PrintInsightReport(guruCode, 0, errorInfo->description, errorInfo->insight);
                        success = TRUE;  /* Successfully parsed and displayed error */
                        FreeErrorInfo(errorInfo);  /* Free allocated memory */
                    } else {
                        Printf("Unknown error code: 0x%08lX\n", guruCode);
                        success = FALSE;  /* Error code not found */
                    }
                } else {
                    Printf("Error: Failed to parse error code. Use format: 8000000B or 0x8000000B\n");
                    success = FALSE;  /* Invalid format */
                }
            }
        } else if (testMode) {
            /* GURU parameter - show random error */
            ULONG randomIndex;

            randomIndex = (ULONG)(SysBase->IdleCount + SysBase->DispCount) % ERROR_TABLE_SIZE;
            guruCode = errorTable[randomIndex].code;
            
            /* Use GainInsight to get expanded explanation with token expansion */
            errorInfo = GainInsight(guruCode);
            if (errorInfo != NULL) {
                ShowErrorDialog(guruCode, errorInfo->description, errorInfo->insight, 0);
                success = TRUE;  /* Successfully showed random error */
                
                FreeErrorInfo(errorInfo);  /* Free allocated memory */
            } else {
                Printf("Failed to lookup error code 0x%08lX\n", guruCode);
                success = FALSE;
            }
        } else {
            /* No special parameters - check SysBase LastAlert */
            AttachRecoveredJournal();
            InsightBootAttach();
            PrintPersistentJournalReport("CLI");
            guruCode = ParseLastAlert(&taskID);
            
            if (guruCode == (ULONG)-1) {
                success = TRUE;
            } else {
                errorInfo = GainInsight(guruCode);
                if (errorInfo != NULL) {
                    PrintInsightReport(guruCode, taskID, errorInfo->description, errorInfo->insight);
                    FreeErrorInfo(errorInfo);
                } else {
                    PrintInsightReport(guruCode, taskID, "Unknown Error",
                        "No Insight for this error code.");
                }
                success = FALSE;
            }
        }
        
        /* Clean up and exit */
        Cleanup();
        
        /* Exit with appropriate code */
        SafeExit(success ? RETURN_OK : RETURN_FAIL);
    }
}

/*
 * Word wrap text to fit within specified width
 */
STRPTR WordWrapText(STRPTR text, ULONG maxWidth, struct Screen *screen)
{
    static char wrappedText[2048];
    char *src = (char *)text;
    char *dst = wrappedText;
    char *wordStart = src;
    ULONG currentWidth = 0;
    ULONG wordWidth;
    
    /* Clear the output buffer */
    InsightZeroMem(wrappedText, sizeof(wrappedText));
    
    /* Safety check - if screen is invalid, just return original text */
    if (screen == NULL || screen->Width <= 0 || screen->Height <= 0) {
        Strncpy(wrappedText, text, sizeof(wrappedText));
        return wrappedText;
    }
    
    while (*src && (dst - wrappedText) < sizeof(wrappedText) - 1) {
        if (*src == ' ' || *src == '\n' || *src == '\0') {
            /* End of word, calculate its width - use temporary buffer */
            char tempChar = *src;
            char tempWord[256];
            ULONG wordLen = src - wordStart;
            
            /* Copy word to temporary buffer safely */
            if (wordLen < sizeof(tempWord) - 1) {
                InsightZeroMem(tempWord, sizeof(tempWord));
                CopyMem(wordStart, tempWord, wordLen);
                tempWord[wordLen] = '\0';
                wordWidth = TextLength(&screen->RastPort, tempWord, wordLen);
            } else {
                /* Word too long, truncate safely */
                Strncpy(tempWord, wordStart, sizeof(tempWord));
                wordWidth = TextLength(&screen->RastPort, tempWord, InsightStrLen(tempWord));
            }
            
            /* Check if adding this word would exceed line width */
            if (currentWidth + wordWidth > maxWidth && currentWidth > 0) {
                /* Start new line */
                *dst++ = '\n';
                currentWidth = 0;
            }
            
            /* Copy the word */
            Strncpy(dst, tempWord, sizeof(wrappedText) - (ULONG)(dst - wrappedText));
            dst += InsightStrLen(tempWord);
            currentWidth += wordWidth;
            
            /* Add space or newline */
            if (tempChar == ' ') {
                *dst++ = ' ';
                currentWidth += TextLength(&screen->RastPort, " ", 1);
            } else if (tempChar == '\n') {
                *dst++ = '\n';
                currentWidth = 0;
            }
            
            /* Move to next word */
            wordStart = src + 1;
        }
        src++;
    }
    
    /* Handle the last word if any */
    if (*wordStart && (dst - wrappedText) < sizeof(wrappedText) - 1) {
        Strncpy(dst, wordStart, sizeof(wrappedText) - (ULONG)(dst - wrappedText));
    }
    
    return wrappedText;
}

/*
 * One line: "Task: <name> (0x<address>)", or "Task: 0x<address>" when no
 * name is known. A shell command runs as "Shell Process", which says
 * nothing, so the command is shown in its place. boldOn/boldOff are the
 * requester ("\33b" / "\33n") or console (CSI 1m / CSI 0m) style codes,
 * or "" for plain text.
 */
static VOID FormatTaskLineNamed(char *out, ULONG outSize, ULONG taskID,
    CONST_STRPTR name, CONST_STRPTR command, CONST_STRPTR boldOn, CONST_STRPTR boldOff)
{
    CONST_STRPTR shown;

    if (out == NULL || outSize == 0) {
        return;
    }

    out[0] = '\0';
    if (taskID == 0) {
        return;
    }

    shown = name;
    if (command != NULL && command[0] != '\0' &&
        (name == NULL || name[0] == '\0' ||
         Stricmp(name, (CONST_STRPTR)"Shell Process") == 0)) {
        shown = command;
    }

    if (shown != NULL && shown[0] != '\0') {
        SNPrintf(out, outSize, "Task: %s%s%s (0x%08lX) \n\n",
            boldOn, shown, boldOff, taskID);
    } else {
        SNPrintf(out, outSize, "Task: 0x%08lX \n\n", taskID);
    }
}

/*
 * The command, when it says more than the task name: not when the task
 * name is the command or its file name (a Workbench-started program).
 */
static CONST_STRPTR CommandToShow(CONST_STRPTR taskName, CONST_STRPTR command)
{
    ULONG base;
    ULONG i;

    if (command == NULL || command[0] == '\0') {
        return NULL;
    }
    if (taskName == NULL || taskName[0] == '\0') {
        return command;
    }
    base = 0;
    for (i = 0; command[i] != '\0'; i++) {
        if (command[i] == ':' || command[i] == '/') {
            base = i + 1;
        }
    }
    if (Stricmp(taskName, command) == 0 || Stricmp(taskName, command + base) == 0) {
        return NULL;
    }
    return command;
}

/*
 * Names for the alert's task: the startup module's record when it saw this
 * alert at boot (read from the task structure itself), else the journal.
 */
static VOID FormatTaskLine(char *out, ULONG outSize, ULONG alertNum, ULONG taskID,
    CONST_STRPTR boldOn, CONST_STRPTR boldOff)
{
    STRPTR name;
    STRPTR command;

    name = NULL;
    command = NULL;
    if (taskID != 0) {
        if (!InsightBootLookup(alertNum, taskID, &name, &command)) {
            name = ResolveTaskNameFromAddress(alertNum, taskID);
        }
    }
    FormatTaskLineNamed(out, outSize, taskID, (CONST_STRPTR)name,
        CommandToShow((CONST_STRPTR)name, (CONST_STRPTR)command), boldOn, boldOff);
}

/*
 * Print error report to CLI. Bold task name only on an interactive console
 * so redirected output stays free of escape codes.
 */
static VOID PrintInsightReport(ULONG errorCode, ULONG taskID, STRPTR description, STRPTR explanation)
{
    char taskLine[320];
    CONST_STRPTR boldOn;
    CONST_STRPTR boldOff;

    boldOn = (CONST_STRPTR)"";
    boldOff = (CONST_STRPTR)"";
    if (Output() != 0 && IsInteractive(Output())) {
        boldOn = (CONST_STRPTR)"\033[1m";
        boldOff = (CONST_STRPTR)"\033[0m";
    }

    if (taskID != 0) {
        FormatTaskLine(taskLine, sizeof(taskLine), errorCode, taskID, boldOn, boldOff);
        Printf("Error Code: 0x%08lX\n\n%sError: %s\n\n%s\n",
               errorCode, taskLine, description, explanation);
    } else {
        Printf("Error Code: 0x%08lX\nError: %s\n%s\n",
               errorCode, description, explanation);
    }
}

/*
 * Word-wrap body to the active screen and run a requester.class requester.
 * Returns the gadget number as RM_OPENREQ reports it (rightmost gadget = 0),
 * or -1 when the requester could not be created.
 */
static LONG ShowInsightRequester(CONST_STRPTR title, ULONG image, CONST_STRPTR gadgets,
    STRPTR body)
{
    static char wrappedMessage[2048];
    Object *reqobj;
    struct Screen *screen;
    ULONG screenWidth;
    ULONG maxTextWidth;
    LONG result;

    if (IntuitionBase == NULL || RequesterClass == NULL) {
        return -1;
    }

    /* Get the default screen information - use ActiveScreen for simplicity */
    screen = (struct Screen *)IntuitionBase->ActiveScreen;
    
    /* Set default values first */
    screenWidth = 640;
    
    /* Only try to access screen if it's valid */
    if (screen != NULL && screen->Width > 0) {
        screenWidth = screen->Width;
    }
    
    /* Calculate maximum text width - smart sizing for different screen sizes */
    if (screenWidth <= 320) {
        /* Small screens (PAL, NTSC) - use most of the width */
        maxTextWidth = (screenWidth * 90) / 100;
    } else if (screenWidth <= 640) {
        /* Medium screens - use 80% */
        maxTextWidth = (screenWidth * 80) / 100;
    } else if (screenWidth <= 1024) {
        /* Large screens - use 70% */
        maxTextWidth = (screenWidth * 70) / 100;
    } else {
        /* Very large screens - use 60% for readability */
        maxTextWidth = (screenWidth * 60) / 100;
    }
    
    /* Ensure minimum readable width */
    if (maxTextWidth < 200) {
        maxTextWidth = 200;
    }
    
    /* Word wrap the message if we have a valid screen */
    if (screen != NULL && screen->Width > 0) {
        Strncpy(wrappedMessage, WordWrapText(body, maxTextWidth, screen), sizeof(wrappedMessage));
    } else {
        Strncpy(wrappedMessage, body, sizeof(wrappedMessage));
    }
    
    /* Create the requester object with all attributes */
    reqobj = NewObject(RequesterClass, NULL,
                       REQ_TitleText, title,
                       REQ_BodyText, wrappedMessage,
                       REQ_Type, REQTYPE_INFO,
                       REQ_GadgetText, gadgets,
                       REQ_Image, image,
                       TAG_END);
    
    if (reqobj == NULL) {
        return -1;
    }

    /* Show the requester and wait for user response */
    result = (LONG)DoMethod(reqobj, RM_OPENREQ, NULL, 0L, NULL, TAG_DONE);
    
    /* Clean up the requester object */
    DisposeObject(reqobj);
    return result;
}

/*
 * Show error dialog using Reaction requester
 * Automatically detects test mode when taskID is 0
 */
VOID ShowErrorDialog(ULONG errorCode, STRPTR description, STRPTR explanation, ULONG taskID)
{
    static char message[1024];
    char taskLine[320];

    if (taskID == 0) {
        /* Test mode - show that this is a random selected Insight */
        SNPrintf(message, sizeof(message),
                 "\n\n"
                 "Error Code: 0x%08lX \n\n"
                 "Task ID: (Test Mode) \n\n"
                 "Error: %s \n\n"
                 "\33i%s\33n \n\n",
                 errorCode, description, explanation);
    } else {
        /* Normal mode - show actual task ID from LastAlert */
        FormatTaskLine(taskLine, sizeof(taskLine), errorCode, taskID,
            (CONST_STRPTR)"\33b", (CONST_STRPTR)"\33n");
        SNPrintf(message, sizeof(message),
                 "\n\n"
                 "Error Code: 0x%08lX \n\n"
                 "%s"
                 "Error: %s \n\n"
                 "\33i%s\33n \n\n",
                 errorCode, taskLine, description, explanation);
    }

    ShowInsightRequester((CONST_STRPTR)"Guru Meditation Insight", REQIMAGE_ERROR,
        (CONST_STRPTR)"Ok", (STRPTR)message);
}

/*
 * Try to resolve a Task name from the Task address (Task ID).
 *
 * Notes:
 * - The Task ID in LastAlert is effectively a task pointer.
 * - After reboot or once a task has exited, the address may no longer be valid.
 * - Consult the KickMem journal first. Live Exec lists only help for an
 *   alert raised in this boot: after a reboot the same address usually
 *   belongs to a different task.
 */
static STRPTR ResolveTaskNameFromAddress(ULONG alertNum, ULONG taskID)
{
    static UBYTE liveName[PERSISTENT_NAME_LEN];
    struct ExecBase *sysBase;
    struct Task *t;
    struct Node *n;
    struct List *readyList;
    struct List *waitList;
    struct Node *readyTail;
    struct Node *waitTail;
    STRPTR name;
    STRPTR journalName;
    BOOL fromPreviousBoot;

    name = NULL;
    journalName = NULL;
    fromPreviousBoot = FALSE;

    if (taskID == 0) {
        return NULL;
    }

    if (FindTaskNameByAddress(alertNum, taskID, &journalName, &fromPreviousBoot)) {
        return journalName;
    }
    if (fromPreviousBoot) {
        return NULL;
    }

    sysBase = *(struct ExecBase **)4;
    if (sysBase == NULL && SysBase != NULL) {
        sysBase = SysBase;
    }
    if (sysBase == NULL) {
        return NULL;
    }

    /* Prevent task list mutation while we scan */
    Forbid();

    t = NULL;

    /* Check the currently running task first */
    if (sysBase->ThisTask != NULL && (ULONG)sysBase->ThisTask == taskID) {
        t = sysBase->ThisTask;
    }

    /* Scan ready list (lists.h: lh_Head is Node *; end at lh_Tail sentinel) */
    if (t == NULL) {
        readyList = &sysBase->TaskReady;
        readyTail = (struct Node *)&readyList->lh_Tail;
        n = readyList->lh_Head;
        while (n != NULL && n != readyTail) {
            if ((ULONG)n == taskID) {
                t = (struct Task *)n;
                break;
            }
            n = n->ln_Succ;
        }
    }

    /* Scan wait list if not found */
    if (t == NULL) {
        waitList = &sysBase->TaskWait;
        waitTail = (struct Node *)&waitList->lh_Tail;
        n = waitList->lh_Head;
        while (n != NULL && n != waitTail) {
            if ((ULONG)n == taskID) {
                t = (struct Task *)n;
                break;
            }
            n = n->ln_Succ;
        }
    }

    /* Same naming as the journal: shell command name rather than "Shell Process" */
    if (t != NULL) {
        GetTaskDisplayName(t, liveName);
        if (liveName[0] != '\0') {
            name = (STRPTR)liveName;
        }
    }

    Permit();
    return name;
}

/*
 * Initialize required libraries
 */
BOOL InitializeLibraries(VOID)
{
    /* Open intuition.library - use conservative version requirement */
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 47);
    if (IntuitionBase == NULL) {
        return FALSE;
    }
    
    /* Open utility.library - use conservative version requirement */
    UtilityBase = OpenLibrary("utility.library", 47);
    if (UtilityBase == NULL) {
        CloseLibrary((struct Library *)IntuitionBase);
        IntuitionBase = NULL;
        return FALSE;
    }
    
    /* Open graphics.library - use conservative version requirement */
    GfxBase = (struct GfxBase *) OpenLibrary("graphics.library", 47);
    if (GfxBase == NULL) {
        CloseLibrary(UtilityBase);
        UtilityBase = NULL;
        CloseLibrary((struct Library *)IntuitionBase);
        IntuitionBase = NULL;
        return FALSE;
    }
    
    return TRUE;
}

/*
 * Initialize Reaction classes
 */
BOOL InitializeApplication(VOID)
{
    /* Open requester.class */
    RequesterBase = (struct ClassLibrary *)OpenLibrary("requester.class", 47);
    if (RequesterBase == NULL) {
        return FALSE;
    }
    
    /* Get the requester class */
    RequesterClass = REQUESTER_GetClass();
    if (RequesterClass == NULL) {
        CloseLibrary(RequesterBase);
        RequesterBase = NULL;
        return FALSE;
    }
    
    return TRUE;
}

/*
 * Clean up resources
 */
VOID Cleanup(VOID)
{
    /* Close Reaction classes first - be extra careful with order */
    if (RequesterClass != NULL) {
        /* For Reaction classes, we don't call FreeClass - just clear the pointer */
        /* The class will be cleaned up when the library is closed */
        RequesterClass = NULL;
    }
    
    if (RequesterBase != NULL) {
        CloseLibrary(RequesterBase);
        RequesterBase = NULL;
    }
    
    /* Close libraries in reverse order of opening */
    if (GfxBase != NULL) {
        CloseLibrary((struct Library *)GfxBase);
        GfxBase = NULL;
    }
    
    if (UtilityBase != NULL) {
        CloseLibrary(UtilityBase);
        UtilityBase = NULL;
    }
    
    if (IntuitionBase != NULL) {
        CloseLibrary((struct Library *)IntuitionBase);
        IntuitionBase = NULL;
    }
}

/*
 * Safe exit function that ensures proper cleanup
 */
VOID SafeExit(int status)
{
    /* Final cleanup pass */
    Cleanup();
    
    /* Exit with proper status */
    exit(status);
}

/*
 * Check if running from Workbench
 */
BOOL CheckWorkbenchStartup(VOID)
{
    /* SAS/C sets argc to 0 and passes the WBStartup message as argv */
    /* We need to check if we're in main() with argc == 0, which indicates Workbench startup */
    /* This function will be called from main() where we can check the argc parameter */
    
    /* For now, return FALSE - we'll handle this in main() by checking argc */
    return FALSE;
}

/*
 * Case-insensitive whole-word match for the fallback argument parser.
 */
static BOOL ArgEquals(const char *arg, const char *keyword)
{
    char a;
    char k;

    if (arg == NULL || keyword == NULL) {
        return FALSE;
    }
    while (*keyword != '\0') {
        a = *arg;
        k = *keyword;
        if (a >= 'a' && a <= 'z') {
            a = (char)(a - 'a' + 'A');
        }
        if (k >= 'a' && k <= 'z') {
            k = (char)(k - 'a' + 'A');
        }
        if (a != k) {
            return FALSE;
        }
        arg++;
        keyword++;
    }
    return (BOOL)(*arg == '\0');
}

/*
 * True when Insight's own icon carries the switch tooltype (e.g. RESIDENT).
 * icon.library is opened here because main() checks tooltypes before
 * InitializeLibraries().
 */
static BOOL ToolTypeEnabled(struct WBStartup *wbs, const char *name)
{
    struct DiskObject *dobj;
    struct Library *iconLib;
    struct Library *oldIconBase;
    BOOL enabled;
    BPTR oldDir;

    enabled = FALSE;

    if (wbs == NULL || name == NULL || wbs->sm_NumArgs < 1 ||
        wbs->sm_ArgList[0].wa_Name == NULL) {
        return FALSE;
    }

    iconLib = OpenLibrary("icon.library", 37);
    if (iconLib == NULL) {
        return FALSE;
    }
    oldIconBase = IconBase;
    IconBase = iconLib;

    oldDir = CurrentDir(wbs->sm_ArgList[0].wa_Lock);
    dobj = GetDiskObject((STRPTR)wbs->sm_ArgList[0].wa_Name);
    CurrentDir(oldDir);

    if (dobj != NULL) {
        if (dobj->do_ToolTypes != NULL &&
            FindToolType((STRPTR *)dobj->do_ToolTypes, (STRPTR)name) != NULL) {
            enabled = TRUE;
        }
        FreeDiskObject(dobj);
    }

    IconBase = oldIconBase;
    CloseLibrary(iconLib);
    return enabled;
}

/*
 * Resident start/stop status. Console only: a Workbench launch has nowhere
 * to print and stays silent.
 */
static VOID ResidentNotify(BOOL fromWorkbench, CONST_STRPTR text)
{
    if (fromWorkbench || text == NULL || Output() == 0) {
        return;
    }
    PutStr((STRPTR)text);
    PutStr((STRPTR)"\n");
}

/*
 * Take the whole seglist away from the shell / Workbench so it is not
 * unloaded when the launcher exits (segtracker.c). ConClip only unlinks the
 * hunks after the first because its build keeps the child's code out of
 * hunk 0; slink puts all of Insight's code in the first hunk, so the whole
 * seglist must stay. The stopping instance unloads it later.
 */
static VOID InsightDetachLoadSegment(BOOL fromWorkbench, struct WBStartup *wbs)
{
    struct Process *proc;
    struct CommandLineInterface *cli;

    if (fromWorkbench) {
        if (wbs != NULL) {
            wbs->sm_Segment = 0;
        }
        return;
    }

    proc = (struct Process *)FindTask(NULL);
    if (proc == NULL || proc->pr_CLI == 0) {
        return;
    }

    cli = (struct CommandLineInterface *)BADDR(proc->pr_CLI);
    if (cli != NULL) {
        cli->cli_Module = 0;
    }
}

static BPTR InsightOwnSegList(BOOL fromWorkbench, struct WBStartup *wbs)
{
    struct Process *proc;
    struct CommandLineInterface *cli;

    if (fromWorkbench) {
        return (wbs != NULL) ? wbs->sm_Segment : 0;
    }

    proc = (struct Process *)FindTask(NULL);
    if (proc == NULL || proc->pr_CLI == 0) {
        return 0;
    }
    cli = (struct CommandLineInterface *)BADDR(proc->pr_CLI);
    return (cli != NULL) ? cli->cli_Module : 0;
}

/*
 * Wait for the resident process to leave Exec's lists: only then is none of
 * its code running and the seglist safe to unload.
 */
static BOOL InsightWaitForResidentExit(VOID)
{
    ULONG i;
    struct Task *t;

    for (i = 0; i < 250; i++) {
        Forbid();
        t = FindTask((STRPTR)INSIGHT_RESIDENT_TASK);
        Permit();
        if (t == NULL) {
            return TRUE;
        }
        Delay(2);
    }
    return FALSE;
}

/*
 * On failure paths the caller must already hold Forbid() (ConClip
 * ProcessLoop): the launcher may unload our seglist as soon as it runs, so
 * this task has to finish exiting before the launcher is scheduled.
 */
static VOID ResidentSignalParent(VOID)
{
    if (gResidentParentTask != NULL) {
        Signal(gResidentParentTask, SIGF_CHILD);
    }
}

/*
 * Resident is detected by the public port (unittest/TestAlert.c, ConClip uses
 * FindTask+tc_UserData; NP_Name is unreliable with NP_Entry on some setups).
 */
static struct MsgPort *InsightFindResidentPort(VOID)
{
    struct MsgPort *port;

    if (SysBase == NULL) {
        SysBase = *(struct ExecBase **)4;
    }

    Forbid();
    port = FindPort((STRPTR)INSIGHT_PORT_NAME);
    Permit();
    return port;
}

/*
 * SegTracker: static MySem in the resident process, AddSemaphore under Forbid.
 */
static BOOL InsightInstallResidentSemaphore(VOID)
{
    if (SysBase == NULL) {
        SysBase = *(struct ExecBase **)4;
    }

    if (gInsightSemInstalled) {
        return TRUE;
    }

    Forbid();
    if (FindSemaphore((STRPTR)INSIGHT_SEM_NAME) != NULL) {
        Permit();
        return FALSE;
    }

    InitSemaphore(&gInsightSem.is_Semaphore);
    gInsightSem.is_Magic = INSIGHT_SEM_MAGIC;
    gInsightSem.is_ControlPort = NULL;
    gInsightSem.is_Semaphore.ss_Link.ln_Name = (STRPTR)INSIGHT_SEM_NAME;
    gInsightSem.is_Semaphore.ss_Link.ln_Pri = -127;
    AddSemaphore(&gInsightSem.is_Semaphore);
    gInsightSemInstalled = TRUE;
    Permit();
    return TRUE;
}

static VOID InsightRemoveResidentSemaphore(VOID)
{
    if (!gInsightSemInstalled) {
        return;
    }

    Forbid();
    RemSemaphore(&gInsightSem.is_Semaphore);
    Permit();
    gInsightSem.is_Magic = 0;
    gInsightSem.is_ControlPort = NULL;
    gInsightSemInstalled = FALSE;
}

/*
 * Remove a stale INSIGHT port when the resident task is gone (crash / unload).
 */
static VOID InsightCleanupOrphanPort(struct MsgPort *port)
{
    struct InsightPortMsg *pm;

    if (port == NULL) {
        return;
    }

    Forbid();
    while ((pm = (struct InsightPortMsg *)GetMsg(port)) != NULL) {
        InsightReleasePortMsg(pm);
    }
    RemPort(port);
    port->mp_Node.ln_Name = NULL;
    Permit();
}

/*
 * ConClip shutdown (conclip.c): AllocMem message, PutMsg to tc_UserData,
 * WaitPort/GetMsg on launcher pr_MsgPort, all under Forbid.
 */
static BOOL InsightSendResidentQuit(struct Process *launcher, BPTR *segList)
{
    struct InsightPortMsg *m;
    struct Message *rm;
    struct MsgPort *port;
    struct Task *resident;
    BOOL ok;

    if (SysBase == NULL) {
        SysBase = *(struct ExecBase **)4;
    }

    if (segList != NULL) {
        *segList = 0;
    }
    if (launcher == NULL) {
        return FALSE;
    }

    m = (struct InsightPortMsg *)AllocMem(sizeof(struct InsightPortMsg),
        MEMF_PUBLIC | MEMF_CLEAR);
    if (m == NULL) {
        return FALSE;
    }

    m->msg.mn_Node.ln_Type = NT_MESSAGE;
    m->msg.mn_Length = (UWORD)sizeof(struct InsightPortMsg);
    m->msg.mn_ReplyPort = &(launcher->pr_MsgPort);
    m->command = INSIGHT_CMD_QUIT;
    m->alertNum = 0;
    m->taskPtr = 0;

    ok = FALSE;
    port = NULL;
    Forbid();
    resident = FindTask((STRPTR)INSIGHT_RESIDENT_TASK);
    if (resident != NULL && resident->tc_UserData != NULL) {
        port = (struct MsgPort *)resident->tc_UserData;
    }
    if (port == NULL) {
        port = FindPort((STRPTR)INSIGHT_PORT_NAME);
    }
    if (port != NULL) {
        PutMsg(port, (struct Message *)m);
        WaitPort(&(launcher->pr_MsgPort));
        rm = GetMsg(&(launcher->pr_MsgPort));
        if (rm != NULL) {
            ok = TRUE;
            if (segList != NULL) {
                *segList = m->segList;
            }
        }
    }
    Permit();

    if (m != NULL) {
        FreeMem(m, (ULONG)sizeof(struct InsightPortMsg));
    }

    if (!ok && port != NULL && resident == NULL) {
        InsightCleanupOrphanPort(port);
    }

    return ok;
}

static int HandleResidentMode(BOOL fromWorkbench, struct WBStartup *wbs, BOOL alertPatch)
{
    struct Process *launcher;
    struct Process *child;
    struct MsgPort *port;
    struct Task *resident;
    struct DosLibrary *localDos;
    BPTR oldSeg;
    BPTR resOut;
    ULONG i;

    if (SysBase == NULL) {
        SysBase = *(struct ExecBase **)4;
    }

    localDos = NULL;
    if (DOSBase == NULL) {
        localDos = (struct DosLibrary *)OpenLibrary("dos.library", 37);
        if (localDos != NULL) {
            DOSBase = localDos;
        }
    }

    launcher = (struct Process *)FindTask(NULL);
    gResidentParentTask = (struct Task *)launcher;

    /*
     * ConClip: Forbid(), FindTask/FindPort, either message existing instance or
     * CreateNewProc; resident publishes INSIGHT port before heavy init.
     */
    port = InsightFindResidentPort();
    if (port != NULL) {
        ResidentNotify(fromWorkbench,
            (CONST_STRPTR)"Insight: stopping resident (port " INSIGHT_PORT_NAME ")...");
        oldSeg = 0;
        if (!InsightSendResidentQuit(launcher, &oldSeg)) {
            resident = FindTask((STRPTR)INSIGHT_RESIDENT_TASK);
            port = InsightFindResidentPort();
            if (port != NULL && resident == NULL) {
                InsightCleanupOrphanPort(port);
                ResidentNotify(fromWorkbench, (CONST_STRPTR)
                    "Insight: resident task was gone; removed its stale port " INSIGHT_PORT_NAME);
            } else {
                ResidentNotify(fromWorkbench, (CONST_STRPTR)
                    "Insight: warning - could not signal resident on " INSIGHT_PORT_NAME);
            }
        } else if (InsightWaitForResidentExit()) {
            if (oldSeg != 0) {
                UnLoadSeg(oldSeg);
            }
            ResidentNotify(fromWorkbench, (CONST_STRPTR)"Insight: resident shut down");
        } else {
            ResidentNotify(fromWorkbench, (CONST_STRPTR)
                "Insight: warning - resident acknowledged quit but has not exited;\n"
                "its code stays in memory");
        }
        for (i = 0; i < 50; i++) {
            if (InsightFindResidentPort() == NULL) {
                break;
            }
            Delay(2);
        }
        if (InsightFindResidentPort() != NULL) {
            ResidentNotify(fromWorkbench, (CONST_STRPTR)
                "Insight: warning - port " INSIGHT_PORT_NAME " still registered");
        }
        gResidentParentTask = NULL;
        if (localDos != NULL) {
            CloseLibrary(localDos);
            DOSBase = NULL;
        }
        return RETURN_OK;
    }

    gResidentSegList = InsightOwnSegList(fromWorkbench, wbs);

    /* Same seglist, so the resident process reads this global directly */
    gResidentAlertPatch = alertPatch;

    /*
     * The resident needs an output handle of its own: CreateNewProc closes
     * NP_Output when the process exits, and closing the shell's Output()
     * there wrecks the shell's console. CONSOLE: opens a second handle on
     * the same window (refcounted); from Workbench there is none, so NIL:.
     */
    resOut = 0;
    if (!fromWorkbench) {
        resOut = Open((STRPTR)"CONSOLE:", MODE_OLDFILE);
    }
    if (resOut == 0) {
        resOut = Open((STRPTR)"NIL:", MODE_NEWFILE);
    }

    SetSignal(0L, SIGF_CHILD);

    child = (struct Process *)CreateNewProcTags(
        NP_Entry, (ULONG)ResidentEntry,
        NP_Input, (ULONG)NULL,
        NP_Output, (ULONG)resOut,
        NP_CloseOutput, (ULONG)TRUE,
        NP_CurrentDir, (ULONG)NULL,
        NP_StackSize, (ULONG)32768,
        NP_Name, (ULONG)INSIGHT_RESIDENT_TASK,
        NP_Priority, (ULONG)5,
        NP_WindowPtr, (ULONG)-1,
        NP_HomeDir, (ULONG)NULL,
        NP_CopyVars, (ULONG)FALSE,
        NP_CloseInput, (ULONG)TRUE,
        TAG_END
    );

    if (child == NULL) {
        ResidentNotify(fromWorkbench, (CONST_STRPTR)"Insight: could not start resident task");
        if (resOut != 0) {
            Close(resOut);
        }
        gResidentParentTask = NULL;
        gResidentSegList = 0;
        if (localDos != NULL) {
            CloseLibrary(localDos);
            DOSBase = NULL;
        }
        return RETURN_FAIL;
    }

    Wait(SIGF_CHILD);
    gResidentParentTask = NULL;

    /* The child signals only after AddPort(), or under Forbid() on failure */
    port = InsightFindResidentPort();
    if (port == NULL) {
        ResidentNotify(fromWorkbench, (CONST_STRPTR)
            "Insight: resident failed to start (port " INSIGHT_PORT_NAME " not registered)");
        gResidentSegList = 0;
        if (localDos != NULL) {
            CloseLibrary(localDos);
            DOSBase = NULL;
        }
        return RETURN_FAIL;
    }

    InsightDetachLoadSegment(fromWorkbench, wbs);

    if (alertPatch) {
        ResidentNotify(fromWorkbench, (CONST_STRPTR)
            "Insight: resident started with ALERTPATCH (run \"Insight RESIDENT\" again to stop)");
    } else {
        ResidentNotify(fromWorkbench, (CONST_STRPTR)
            "Insight: resident started (run \"Insight RESIDENT\" again to stop)");
    }

    if (localDos != NULL) {
        CloseLibrary(localDos);
        DOSBase = NULL;
    }

    return RETURN_OK;
}

/*
 * Non-blocking INSIGHT port service (also used during slow resident init).
 */
static BOOL ResidentProcessControlPort(BOOL *done)
{
    struct InsightPortMsg *pm;
    ULONG code;
    ULONG task;
    BOOL stop;

    stop = FALSE;
    if (done != NULL) {
        *done = FALSE;
    }
    if (gInsightPort == NULL) {
        return FALSE;
    }

    while ((pm = (struct InsightPortMsg *)GetMsg(gInsightPort)) != NULL) {
        if (pm->command == INSIGHT_CMD_QUIT) {
            ResidentHandleQuit(pm);
            stop = TRUE;
            if (done != NULL) {
                *done = TRUE;
            }
            break;
        } else if (pm->command == INSIGHT_CMD_ALERT) {
            code = pm->alertNum;
            task = pm->taskPtr;
            Printf("Insight(resident): ALERT code=0x%08lX task=0x%08lX\n", code, task);
            UpdateTaskListInPersistentMemory();
            InsightReleasePortMsg(pm);
        } else if (pm->command == INSIGHT_CMD_SHOWALERT) {
            ResidentShowAlert((struct InsightAlertMsg *)pm);
        } else {
            InsightReleasePortMsg(pm);
        }
    }

    return stop;
}

static VOID ResidentHandleQuit(struct InsightPortMsg *pm)
{
    struct InsightPortMsg *drain;

    if (pm != NULL && pm->msg.mn_ReplyPort != NULL) {
        if (pm->msg.mn_Length >= (UWORD)sizeof(struct InsightPortMsg)) {
            pm->segList = gResidentSegList;
            gResidentSegList = 0;
        }
        ReplyMsg((struct Message *)pm);
    } else if (pm != NULL) {
        InsightReleasePortMsg(pm);
    }

    /* ConClip eventloop.c: drain and reply all pending control messages */
    Forbid();
    while ((drain = (struct InsightPortMsg *)GetMsg(gInsightPort)) != NULL) {
        InsightReleasePortMsg(drain);
    }
    Permit();
}

static VOID __saveds ResidentEntry(VOID)
{
    ULONG waitMask;
    ULONG sigs;
    ULONG bootAlertNum;
    ULONG bootAlertTask;
    BOOL done;
    BOOL initDone;
    struct DosLibrary *residentDos;

    done = FALSE;
    initDone = FALSE;
    residentDos = NULL;
    gResidentShutdownDone = FALSE;

    if (SysBase == NULL) {
        SysBase = *(struct ExecBase **)4;
    }

    gResidentTask = (struct Task *)FindTask(NULL);

    /*
     * Our own reference: the launcher's startup code closes its DOSBase
     * when it exits, while this process keeps running.
     */
    residentDos = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    if (residentDos == NULL) {
        Forbid();
        ResidentSignalParent();
        return;
    }
    DOSBase = residentDos;

    /*
     * Everything that can fail happens before AddPort(): the launcher reads
     * a registered port as success and detaches the seglist.
     */
    if (!InsightInstallResidentSemaphore()) {
        CloseLibrary((struct Library *)residentDos);
        Forbid();
        ResidentSignalParent();
        return;
    }

    gInsightPort = (struct MsgPort *)CreateMsgPort();
    if (gInsightPort == NULL) {
        InsightRemoveResidentSemaphore();
        CloseLibrary((struct Library *)residentDos);
        Forbid();
        ResidentSignalParent();
        return;
    }

    Forbid();
    if (FindPort((STRPTR)INSIGHT_PORT_NAME) != NULL) {
        Permit();
        DeleteMsgPort(gInsightPort);
        gInsightPort = NULL;
        InsightRemoveResidentSemaphore();
        CloseLibrary((struct Library *)residentDos);
        Forbid();
        ResidentSignalParent();
        return;
    }
    gResidentTask->tc_UserData = (APTR)gInsightPort;
    gInsightPort->mp_Node.ln_Name = (STRPTR)INSIGHT_PORT_NAME;
    gInsightPort->mp_Node.ln_Pri = 0;
    AddPort(gInsightPort);
    gInsightPortPublic = TRUE;
    gInsightSem.is_ControlPort = gInsightPort;
    Permit();

    ResidentSignalParent();

    bootAlertNum = ParseLastAlert(&bootAlertTask);
    if (!InitializePersistentMemory(bootAlertNum, bootAlertTask)) {
        Printf("Insight(resident): KickMem journal unavailable\n");
    } else {
        UpdateTaskListInPersistentMemory();
    }
    if (!InsightBootInstall()) {
        Printf("Insight(resident): startup module not installed (no memory)\n");
    }
    if (!ResidentJournalTimerStart()) {
        Printf("Insight(resident): timer unavailable (no periodic snapshots)\n");
    }
    if (gResidentAlertPatch) {
        gResidentLibsOpen = ResidentOpenLibraries();
        if (!gResidentLibsOpen) {
            Printf("Insight(resident): requester.class unavailable; Alert() not patched\n");
        } else if (!InstallAlertPatch()) {
            Printf("Insight(resident): could not patch Alert()\n");
        } else {
            Printf("Insight(resident): Alert() replaced by Insight requester\n");
        }
    }
    initDone = TRUE;

    SetSignal(0L, SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_D | SIGBREAKF_CTRL_E);

    waitMask = SIGBREAKF_CTRL_E | SIGBREAKF_CTRL_C |
        (1UL << gInsightPort->mp_SigBit);
    if (gResSnapPort != NULL) {
        waitMask |= (1UL << gResSnapPort->mp_SigBit);
    }

    Printf("Insight(resident): running (task snapshot every %lu sec)\n",
        (ULONG)RESIDENT_SNAPSHOT_SECS);
    Printf("Insight(resident): quit with \"Insight RESIDENT\" again\n");

    /* ConClip eventloop.c: drain the port before every Wait() */
    while (!done && initDone) {
        if (ResidentProcessControlPort(&done)) {
            break;
        }

        ResidentJournalTimerHandle();

        sigs = Wait(waitMask);

        if ((sigs & (SIGBREAKF_CTRL_E | SIGBREAKF_CTRL_C)) != 0) {
            done = TRUE;
        }
    }

    ResidentShutdown();

    DOSBase = NULL;
    CloseLibrary((struct Library *)residentDos);
}

static VOID ResidentDrainControlPort(VOID)
{
    struct InsightPortMsg *pm;

    if (gInsightPort == NULL) {
        return;
    }

    while ((pm = (struct InsightPortMsg *)GetMsg(gInsightPort)) != NULL) {
        InsightReleasePortMsg(pm);
    }
}

static VOID ResidentDetachControlPort(VOID)
{
    struct MsgPort *port;
    struct MsgPort *found;

    port = gInsightPort;
    if (port != NULL) {
        Forbid();
        gInsightSem.is_ControlPort = NULL;
        if (gResidentTask != NULL) {
            gResidentTask->tc_UserData = NULL;
        }
        if (gInsightPortPublic) {
            found = FindPort((STRPTR)INSIGHT_PORT_NAME);
            if (found == port) {
                RemPort(port);
            }
            gInsightPortPublic = FALSE;
        }
        port->mp_Node.ln_Name = NULL;
        Permit();
    }
}

static VOID ResidentShutdown(VOID)
{
    if (gResidentShutdownDone) {
        return;
    }
    gResidentShutdownDone = TRUE;

    Printf("Insight(resident): shutting down\n");

    /* No new alert messages once this returns */
    RemoveAlertPatch();
    ResidentJournalTimerStop();

    if (GetPersistentMemory() != NULL) {
        UpdateTaskListInPersistentMemory();
    }

    ResidentDetachControlPort();
    ResidentDrainControlPort();

    /*
     * Drained alert messages were answered with ALERT_CHOICE_FALLBACK; those
     * tasks are now in the original Alert() and return through our patch
     * code, which must stay loaded until they have left it.
     */
    while (gAlertPatchUsers > 0) {
        Delay(10);
    }

    if (gResidentLibsOpen) {
        ResidentCloseLibraries();
        gResidentLibsOpen = FALSE;
    }

    if (gInsightPort != NULL) {
        DeleteMsgPort(gInsightPort);
        gInsightPort = NULL;
    }

    gResidentTask = NULL;

    InsightRemoveResidentSemaphore();
}

/*
 * timer.device UNIT_VBLANK: one request in flight at a time. gResSnapPending
 * tracks whether it has been sent and not yet collected with WaitIO(), so
 * shutdown only aborts/waits a request that is really outstanding.
 */
static VOID ResidentJournalTimerQueue(VOID)
{
    struct TimeRequest *tr;

    tr = gResSnapReq;
    if (tr == NULL || gResSnapPending) {
        return;
    }

    tr->tr_node.io_Command = TR_ADDREQUEST;
    tr->tr_node.io_Flags = 0;
    tr->tr_time.tv_secs = RESIDENT_SNAPSHOT_SECS;
    tr->tr_time.tv_micro = 0;
    SendIO((struct IORequest *)tr);
    gResSnapPending = TRUE;
}

static BOOL ResidentJournalTimerStart(VOID)
{
    struct MsgPort *port;
    struct TimeRequest *tr;

    port = CreateMsgPort();
    if (port == NULL) {
        return FALSE;
    }

    tr = (struct TimeRequest *)CreateIORequest(port, sizeof(struct TimeRequest));
    if (tr == NULL) {
        DeleteMsgPort(port);
        return FALSE;
    }

    if (OpenDevice((STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)tr, 0) != 0) {
        DeleteIORequest((struct IORequest *)tr);
        DeleteMsgPort(port);
        return FALSE;
    }

    gResSnapPort = port;
    gResSnapReq = tr;
    gResSnapPending = FALSE;
    ResidentJournalTimerQueue();
    return TRUE;
}

static VOID ResidentJournalTimerHandle(VOID)
{
    if (gResSnapReq == NULL || !gResSnapPending) {
        return;
    }
    if (CheckIO((struct IORequest *)gResSnapReq) == NULL) {
        return;
    }

    WaitIO((struct IORequest *)gResSnapReq);
    gResSnapPending = FALSE;
    UpdateTaskListInPersistentMemory();
    ResidentJournalTimerQueue();
}

static VOID ResidentJournalTimerStop(VOID)
{
    if (gResSnapReq != NULL) {
        if (gResSnapPending) {
            if (CheckIO((struct IORequest *)gResSnapReq) == NULL) {
                AbortIO((struct IORequest *)gResSnapReq);
            }
            WaitIO((struct IORequest *)gResSnapReq);
            gResSnapPending = FALSE;
        }
        CloseDevice((struct IORequest *)gResSnapReq);
        DeleteIORequest((struct IORequest *)gResSnapReq);
        gResSnapReq = NULL;
    }

    if (gResSnapPort != NULL) {
        DeleteMsgPort(gResSnapPort);
        gResSnapPort = NULL;
    }
}

/*
 * Dispose of a message taken off the INSIGHT port without handling it.
 * An alert message lives on the stack of a task sleeping in the patch, so
 * it is answered (the task falls back to the original Alert()), never freed.
 */
static VOID InsightReleasePortMsg(struct InsightPortMsg *pm)
{
    if (pm == NULL) {
        return;
    }
    if (pm->command == INSIGHT_CMD_SHOWALERT) {
        AlertMsgComplete((struct InsightAlertMsg *)pm, ALERT_CHOICE_FALLBACK);
    } else if (pm->msg.mn_ReplyPort != NULL) {
        ReplyMsg((struct Message *)pm);
    } else {
        FreeMem(pm, (ULONG)sizeof(struct InsightPortMsg));
    }
}

/*
 * Wake the task waiting in InsightAlertPatch. Its stack frame (and so am)
 * may vanish as soon as it runs, so am is not touched after Permit().
 */
static VOID AlertMsgComplete(struct InsightAlertMsg *am, ULONG choice)
{
    struct Task *task;

    Forbid();
    task = (struct Task *)am->taskPtr;
    am->choice = choice;
    am->done = 1;
    if (task != NULL) {
        Signal(task, SIGF_SINGLE);
    }
    Permit();
}

static BOOL InstallAlertPatch(VOID)
{
    struct AlertJmpStub *stub;

    if (gAlertStub != NULL) {
        return TRUE;
    }

    stub = (struct AlertJmpStub *)AllocMem(sizeof(struct AlertJmpStub),
        MEMF_PUBLIC | MEMF_CLEAR);
    if (stub == NULL) {
        return FALSE;
    }
    stub->as_MoveSP = 0x204F;
    stub->as_Jmp = 0x4EF9;
    stub->as_Target = (APTR)InsightAlertPatch;
    CacheClearU();

    Forbid();
    gInputTask = FindTask((STRPTR)"input.device");
    gAlertPort = gInsightPort;
    gAlertStub = stub;
    /* Disabled so no interrupt-level Alert() can reach the stub before gOldAlert is set */
    Disable();
    gOldAlert = (AlertFunc)SetFunction((struct Library *)SysBase, LVO_ALERT, (APTR)stub);
    Enable();
    Permit();

    if (!InstallTrapHandler()) {
        Printf("Insight(resident): CPU exceptions not redirected (no memory)\n");
    }

    return TRUE;
}

/*
 * Tasks get SysBase->TaskTrapCode when they are created (AddTask), so
 * existing tasks still using the old default are switched as well. Tasks
 * with a trap handler of their own (debuggers, language runtimes) keep it.
 * Called in Disable().
 */
static VOID ReplaceTaskTrapCode(APTR from, APTR to)
{
    struct Node *n;
    struct Task *t;

    t = SysBase->ThisTask;
    if (t != NULL && t->tc_TrapCode == from) {
        t->tc_TrapCode = to;
    }
    for (n = SysBase->TaskReady.lh_Head; n->ln_Succ != NULL; n = n->ln_Succ) {
        t = (struct Task *)n;
        if (t->tc_TrapCode == from) {
            t->tc_TrapCode = to;
        }
    }
    for (n = SysBase->TaskWait.lh_Head; n->ln_Succ != NULL; n = n->ln_Succ) {
        t = (struct Task *)n;
        if (t->tc_TrapCode == from) {
            t->tc_TrapCode = to;
        }
    }
}

static BOOL InstallTrapHandler(VOID)
{
    struct TrapJmpStub *stub;

    if (gTrapStub != NULL) {
        return TRUE;
    }

    stub = (struct TrapJmpStub *)AllocMem(sizeof(struct TrapJmpStub),
        MEMF_PUBLIC | MEMF_CLEAR);
    if (stub == NULL) {
        return FALSE;
    }
    stub->ts_Jmp = 0x4EF9;
    stub->ts_Target = (APTR)InsightTrapHandler;
    CacheClearU();

    gTrapExcludeA = (ULONG)gResidentTask;
    gTrapExcludeB = (ULONG)gInputTask;

    Disable();
    gTrapOldCode = SysBase->TaskTrapCode;
    SysBase->TaskTrapCode = (APTR)stub;
    ReplaceTaskTrapCode(gTrapOldCode, (APTR)stub);
    gTrapStub = stub;
    gTrapEnabled = 1;
    Enable();

    return TRUE;
}

/*
 * The stub is retargeted to the old trap code and left allocated: a task
 * that copied it somewhere we cannot see (or one created by code that
 * cached TaskTrapCode) must keep working after Insight's code is gone.
 */
static VOID RemoveTrapHandler(VOID)
{
    struct TrapJmpStub *stub;

    stub = gTrapStub;
    if (stub == NULL) {
        return;
    }

    Disable();
    gTrapEnabled = 0;
    if (SysBase->TaskTrapCode == (APTR)stub) {
        SysBase->TaskTrapCode = gTrapOldCode;
    }
    ReplaceTaskTrapCode((APTR)stub, gTrapOldCode);
    stub->ts_Target = gTrapOldCode;
    Enable();
    CacheClearU();

    gTrapStub = NULL;
}

/*
 * The trap handler's record for a CPU alert raised by its resume stub,
 * removed from the table as it is taken.
 */
static BOOL TakeTrapRecord(ULONG taskAddr, ULONG alertNum, struct InsightTrapRecord *out)
{
    ULONG i;
    BOOL found;

    found = FALSE;
    Disable();
    for (i = 0; i < INSIGHT_TRAP_RECORDS; i++) {
        if (gTrapRecords[i].tr_Task == taskAddr &&
            (gTrapRecords[i].tr_Trap | AT_DeadEnd) == alertNum) {
            out->tr_Task = gTrapRecords[i].tr_Task;
            out->tr_Trap = gTrapRecords[i].tr_Trap;
            out->tr_PC = gTrapRecords[i].tr_PC;
            out->tr_Fault = gTrapRecords[i].tr_Fault;
            gTrapRecords[i].tr_Task = 0;
            found = TRUE;
            break;
        }
    }
    Enable();
    return found;
}

static VOID RemoveAlertPatch(VOID)
{
    struct AlertJmpStub *stub;
    APTR current;
    BOOL ours;

    RemoveTrapHandler();

    stub = gAlertStub;
    if (stub == NULL) {
        return;
    }

    Forbid();
    gAlertPort = NULL;
    Disable();
    current = (APTR)SetFunction((struct Library *)SysBase, LVO_ALERT, (APTR)gOldAlert);
    ours = (BOOL)(current == (APTR)stub);
    if (!ours) {
        /*
         * Another patch sits on top of ours and calls our stub as its
         * "original". Put it back and turn the stub into a plain jump to
         * the real Alert(); the stub is then left allocated for good.
         */
        SetFunction((struct Library *)SysBase, LVO_ALERT, current);
        stub->as_Target = (APTR)gOldAlert;
        CacheClearU();
    }
    Enable();
    Permit();

    gAlertStub = NULL;

    if (ours) {
        /* A task may have been preempted on the stub's JMP; let it move on */
        Delay(10);
        FreeMem(stub, sizeof(struct AlertJmpStub));
    }
}

/*
 * Alerts the requester must not handle: a graphics/layers/intuition alert
 * may come from code holding the locks the requester needs, and an exec
 * dead-end means the memory lists are corrupt.
 */
static BOOL AlertNeedsClassic(ULONG alertNum)
{
    ULONG subsystem;

    subsystem = (alertNum >> 24) & 0x7FUL;
    if (subsystem == 0x02UL || subsystem == 0x03UL || subsystem == 0x04UL) {
        return TRUE;
    }
    if ((alertNum & AT_DeadEnd) != 0 && subsystem == 0x01UL) {
        return TRUE;
    }
    return FALSE;
}

/*
 * The faulting task must be able to sleep while the resident shows the
 * requester: user mode (not on the supervisor/interrupt stack), no
 * Forbid()/Disable(), and not a task the requester itself depends on.
 *
 * The stack is tested against exec's system stack rather than the task's
 * tc_SPLower/tc_SPUpper: a shell command runs on a stack RunCommand()
 * allocates, which those fields do not describe on Kickstart 2.x/3.x, so
 * that test sent every CLI program to the classic alert.
 */
static BOOL AlertPatchCanShow(struct ExecBase *sysBase, struct Task *me, APTR sp)
{
    if (gAlertPort == NULL || me == NULL) {
        return FALSE;
    }
    if (me->tc_Node.ln_Type != NT_TASK && me->tc_Node.ln_Type != NT_PROCESS) {
        return FALSE;
    }
    if (sysBase->IDNestCnt >= 0 || sysBase->TDNestCnt >= 0) {
        return FALSE;
    }
    if ((ULONG)sp >= (ULONG)sysBase->SysStkLower &&
        (ULONG)sp <= (ULONG)sysBase->SysStkUpper) {
        return FALSE;
    }
    if (me == gResidentTask || me == gInputTask) {
        return FALSE;
    }
    return TRUE;
}

/*
 * Replacement for exec Alert(). Kept small: it runs on the faulting task's
 * stack, posts the alert to the resident and sleeps until the resident has
 * answered. Anything it cannot hand over goes to the original Alert().
 */
VOID __saveds __asm InsightAlertPatch(register __d7 ULONG alertNum,
                                      register __a0 ULONG *callerSP,
                                      register __a6 struct ExecBase *sysBase)
{
    struct InsightAlertMsg am;
    struct Task *me;
    struct MsgPort *port;
    AlertFunc old;
    ULONG choice;

    old = gOldAlert;
    me = sysBase->ThisTask;
    port = NULL;

    if (!AlertNeedsClassic(alertNum) && AlertPatchCanShow(sysBase, me, (APTR)&am)) {
        Forbid();
        port = gAlertPort;
        if (port != NULL) {
            gAlertPatchUsers++;
            am.msg.mn_Node.ln_Type = NT_MESSAGE;
            am.msg.mn_Node.ln_Pri = 0;
            am.msg.mn_Node.ln_Name = NULL;
            am.msg.mn_ReplyPort = NULL;
            am.msg.mn_Length = (UWORD)sizeof(struct InsightAlertMsg);
            am.command = INSIGHT_CMD_SHOWALERT;
            am.alertNum = alertNum;
            am.taskPtr = (ULONG)me;
            am.choice = ALERT_CHOICE_FALLBACK;
            am.done = 0;
            am.callerSP = callerSP;
            SetSignal(0L, SIGF_SINGLE);
            PutMsg(port, (struct Message *)&am);
        }
        Permit();
    }

    if (port == NULL) {
        old(alertNum, sysBase);
        return;
    }

    while (am.done == 0) {
        Wait(SIGF_SINGLE);
    }
    choice = am.choice;

    if (choice == ALERT_CHOICE_SUSPEND) {
        /*
         * Like exec's Suspend: the task sleeps for good. It is no longer
         * counted as a user, since it never returns into this code.
         */
        Forbid();
        gAlertPatchUsers--;
        Permit();
        for (;;) {
            Wait(0L);
        }
    }

    if (choice == ALERT_CHOICE_FALLBACK && (alertNum & AT_DeadEnd) != 0) {
        /* A dead-end Alert() reboots or suspends; it never returns here */
        Forbid();
        gAlertPatchUsers--;
        Permit();
        old(alertNum, sysBase);
        return;
    }

    if (choice == ALERT_CHOICE_FALLBACK) {
        old(alertNum, sysBase);
    }

    Forbid();
    gAlertPatchUsers--;
    Permit();
}

/*
 * Open the libraries the resident's requester needs into its private
 * bases. RequesterBase/RequesterClass are Insight's own globals (not
 * auto-opened), so the launcher's exit leaves them alone.
 */
static BOOL ResidentOpenLibraries(VOID)
{
    gResIntuitionBase = OpenLibrary("intuition.library", 47);
    gResGfxBase = OpenLibrary("graphics.library", 47);
    gResUtilityBase = OpenLibrary("utility.library", 47);
    if (gResIntuitionBase == NULL || gResGfxBase == NULL || gResUtilityBase == NULL) {
        ResidentCloseLibraries();
        return FALSE;
    }

    ResidentSelectLibraries();

    RequesterBase = (struct ClassLibrary *)OpenLibrary("requester.class", 47);
    if (RequesterBase == NULL) {
        ResidentCloseLibraries();
        return FALSE;
    }
    RequesterClass = REQUESTER_GetClass();
    if (RequesterClass == NULL) {
        ResidentCloseLibraries();
        return FALSE;
    }
    return TRUE;
}

static VOID ResidentSelectLibraries(VOID)
{
    IntuitionBase = (struct IntuitionBase *)gResIntuitionBase;
    GfxBase = (struct GfxBase *)gResGfxBase;
    UtilityBase = gResUtilityBase;
}

static VOID ResidentCloseLibraries(VOID)
{
    RequesterClass = NULL;
    if (RequesterBase != NULL) {
        CloseLibrary((struct Library *)RequesterBase);
        RequesterBase = NULL;
    }
    if (gResGfxBase != NULL) {
        CloseLibrary(gResGfxBase);
        gResGfxBase = NULL;
    }
    if (gResUtilityBase != NULL) {
        CloseLibrary(gResUtilityBase);
        gResUtilityBase = NULL;
    }
    if (gResIntuitionBase != NULL) {
        CloseLibrary(gResIntuitionBase);
        gResIntuitionBase = NULL;
    }
    /*
     * The shared globals are left alone: on an early failure the launcher
     * may not have exited yet, and its exit code must still find its own
     * auto-opened bases there to close them.
     */
}

/*
 * RAM (TypeOfMem) or Kickstart ROM. Used before reading anything another
 * task owns, so a bad pointer cannot fault (or hit Enforcer) in here.
 */
static BOOL AddressReadable(ULONG address)
{
    if (TypeOfMem((APTR)address) != 0) {
        return TRUE;
    }
    if (address >= 0x00F80000UL && address <= 0x00FFFFFFUL) {
        return TRUE;
    }
    if (address >= 0x00E00000UL && address <= 0x00E7FFFFUL) {
        return TRUE;
    }
    return FALSE;
}

/*
 * The task's own name (ln_Name) and, for a process running a shell
 * command, the full command as typed (cli_CommandName). The task must not
 * be able to exit meanwhile: the caller's task is asleep in the patch.
 */
static VOID ReadTaskNames(struct Task *task, char *taskName, ULONG taskNameSize,
    char *command, ULONG commandSize)
{
    struct Process *proc;
    struct CommandLineInterface *cli;
    UBYTE *src;
    ULONG len;
    ULONG i;

    if (taskName != NULL && taskNameSize > 0) {
        taskName[0] = '\0';
    }
    if (command != NULL && commandSize > 0) {
        command[0] = '\0';
    }
    if (task == NULL || !AddressReadable((ULONG)task)) {
        return;
    }

    Forbid();

    src = (UBYTE *)task->tc_Node.ln_Name;
    if (taskName != NULL && taskNameSize > 0 && src != NULL && AddressReadable((ULONG)src)) {
        i = 0;
        while (i < taskNameSize - 1 && src[i] != '\0') {
            taskName[i] = (char)src[i];
            i++;
        }
        taskName[i] = '\0';
    }

    if (command != NULL && commandSize > 0 && task->tc_Node.ln_Type == NT_PROCESS) {
        proc = (struct Process *)task;
        cli = (struct CommandLineInterface *)BADDR(proc->pr_CLI);
        if (cli != NULL && AddressReadable((ULONG)cli) &&
            cli->cli_Module != 0 && cli->cli_CommandName != 0) {
            src = (UBYTE *)BADDR(cli->cli_CommandName);
            if (src != NULL && AddressReadable((ULONG)src)) {
                len = (ULONG)src[0];
                if (len > commandSize - 1) {
                    len = commandSize - 1;
                }
                for (i = 0; i < len; i++) {
                    command[i] = (char)src[i + 1];
                }
                command[len] = '\0';
            }
        }
    }

    Permit();
}

/*
 * Stack limits of the task at the time of the alert. A shell command runs
 * on a stack RunCommand() allocated, not the one in tc_SPLower/tc_SPUpper:
 * for those pr_ReturnAddr points at the stack size, just below the top
 * (same method as SnoopDos's GetFreeStack, after Ralph Babel). Returns
 * FALSE when sp lies in neither range: an overflowed or corrupt stack.
 */
static BOOL GetTaskStackBounds(struct Task *task, ULONG sp, ULONG *lower, ULONG *upper)
{
    struct Process *proc;
    ULONG *ret;
    ULONG lo;
    ULONG hi;

    if (task == NULL || lower == NULL || upper == NULL) {
        return FALSE;
    }

    if (task->tc_Node.ln_Type == NT_PROCESS) {
        proc = (struct Process *)task;
        ret = (ULONG *)proc->pr_ReturnAddr;
        if (proc->pr_CLI != 0 && ret != NULL && ((ULONG)ret & 1UL) == 0 &&
            AddressReadable((ULONG)ret)) {
            hi = (ULONG)ret + sizeof(ULONG);
            if (*ret < hi) {
                lo = hi - *ret;
                if (sp >= lo && sp <= hi) {
                    *lower = lo;
                    *upper = hi;
                    return TRUE;
                }
            }
        }
    }

    lo = (ULONG)task->tc_SPLower;
    hi = (ULONG)task->tc_SPUpper;
    if (lo < hi && sp >= lo && sp <= hi) {
        *lower = lo;
        *upper = hi;
        return TRUE;
    }
    return FALSE;
}

/*
 * Copy the file name part of a path SegTracker returned. The requester is
 * narrow, so the directory is dropped.
 */
static VOID CopyBaseName(char *dst, ULONG dstSize, STRPTR path)
{
    ULONG i;
    ULONG base;

    base = 0;
    for (i = 0; path[i] != '\0' && i < 256; i++) {
        if (path[i] == ':' || path[i] == '/') {
            base = i + 1;
        }
    }
    i = 0;
    while (i < dstSize - 1 && path[base + i] != '\0') {
        dst[i] = (char)path[base + i];
        i++;
    }
    dst[i] = '\0';
}

/*
 * Describe a code address SegTracker knows about. With LOADSYMBOLS the
 * source file and line are used, plus the function name when SegTracker
 * has it: "\33bRaiseTrap\33n TestAlert.c:166". Otherwise the older form,
 * "\33bTestAlert\33n hunk 0 offset $36C". lineAddr is the address looked
 * up in the line table: the faulting instruction, or the call itself for
 * a return address (two bytes earlier). ROM modules (SegTracker names
 * them "ROM - ...") are skipped: for an alert raised inside exec the
 * useful answer is the program that called into it. FALSE when SegTracker
 * is not running or does not know the address.
 */
static BOOL SegTrackerLookup(ULONG address, ULONG lineAddr, char *out, ULONG outSize)
{
    struct SegTrackSem *sem;
    STRPTR name;
    STRPTR sym;
    STRPTR src;
    ULONG hunk;
    ULONG offset;
    ULONG lineOff;
    ULONG lineNum;
    ULONG symOff;
    char file[128];
    char symbol[64];
    char source[64];
    ULONG i;
    BOOL found;
    BOOL haveLine;
    BOOL haveSym;

    found = FALSE;
    haveLine = FALSE;
    haveSym = FALSE;
    hunk = 0;
    offset = 0;
    lineOff = 0;
    lineNum = 0;
    symOff = 0;
    symbol[0] = '\0';
    source[0] = '\0';
    if (out == NULL || outSize == 0 || address == 0 || (address & 1UL) != 0) {
        return FALSE;
    }
    if (lineAddr == 0) {
        lineAddr = address;
    }

    /* Segments can be unloaded at any time, so look up and copy in Forbid() */
    Forbid();
    sem = (struct SegTrackSem *)FindSemaphore((STRPTR)SEGTRACKER_SEM_NAME);
    if (sem != NULL && sem->seg_Find != NULL) {
        name = sem->seg_Find(address, &hunk, &offset);
        if (name != NULL && AddressReadable((ULONG)name) &&
            !(name[0] == 'R' && name[1] == 'O' && name[2] == 'M' && name[3] == ' ')) {
            CopyBaseName(file, sizeof(file), name);
            found = TRUE;

            /*
             * seg_Self points back at the semaphore only from the versions
             * that added the symbol fields. An older SegTracker ends at
             * seg_List, so those fields must not be read.
             */
            if (sem->seg_Self == (APTR)sem &&
                sem->seg_Version >= SEGTRACKER_SYMBOL_VERSION &&
                sem->seg_LoadSymbols != 0 &&
                sem->seg_FindSymbol != NULL) {
                src = sem->seg_FindSymbol(lineAddr, &lineOff, &lineNum);
                if (src != NULL && AddressReadable((ULONG)src) && lineNum != 0) {
                    CopyBaseName(source, sizeof(source), src);
                    haveLine = TRUE;
                }
                sym = sem->seg_FindSymbol(lineAddr, &symOff, NULL);
                if (sym != NULL && AddressReadable((ULONG)sym) && sym[0] != '\0') {
                    /* SAS/C prefixes C names with @ or _ */
                    i = 0;
                    if (sym[0] == '@' || sym[0] == '_') {
                        i = 1;
                    }
                    CopyBaseName(symbol, sizeof(symbol), sym + i);
                    if (symbol[0] != '\0') {
                        haveSym = TRUE;
                    }
                }
            }
        }
    }
    Permit();

    if (!found) {
        return FALSE;
    }
    if (haveLine && haveSym) {
        SNPrintf(out, outSize, "\33b%s\33n %s:%lu", symbol, source, lineNum);
    } else if (haveLine) {
        SNPrintf(out, outSize, "\33b%s\33n line %lu", source, lineNum);
    } else {
        SNPrintf(out, outSize, "\33b%s\33n hunk %lu offset $%lX", file, hunk, offset);
    }
    return TRUE;
}

/*
 * "Location:" line, only when SegTracker is running. For a CPU exception
 * caught by the trap handler that is the faulting instruction. Otherwise
 * the return address of the Alert() call; when that is in ROM (exec
 * raising the alert itself, e.g. from FreeMem()) the caller's stack is
 * searched for the first return address into a loaded program. With
 * SegTracker LOADSYMBOLS the text is the source file and line.
 */
static VOID FormatAlertLocation(char *out, ULONG outSize, struct Task *task, ULONG *callerSP,
    struct InsightTrapRecord *trap, ULONG *locAddr)
{
    char where[200];
    ULONG lower;
    ULONG upper;
    ULONG *p;
    ULONG *end;
    ULONG n;
    BOOL haveSegTracker;

    out[0] = '\0';
    if (locAddr != NULL) {
        *locAddr = 0;
    }
    if (callerSP == NULL || ((ULONG)callerSP & 1UL) != 0 ||
        !AddressReadable((ULONG)callerSP)) {
        return;
    }
    Forbid();
    haveSegTracker = (BOOL)(FindSemaphore((STRPTR)SEGTRACKER_SEM_NAME) != NULL);
    Permit();
    if (!haveSegTracker) {
        return;
    }

    if (trap != NULL) {
        /* callerSP[0] is the trap resume stub in Insight itself, not the program */
        /* The fault PC is the instruction itself, not a return address */
        if (SegTrackerLookup(trap->tr_PC, trap->tr_PC, where, sizeof(where))) {
            SNPrintf(out, outSize, "Location: %s \n\n", where);
            if (locAddr != NULL) {
                *locAddr = trap->tr_PC;
            }
            return;
        }
    } else if (SegTrackerLookup(callerSP[0],
        callerSP[0] >= 2 ? callerSP[0] - 2 : callerSP[0], where, sizeof(where))) {
        SNPrintf(out, outSize, "Location: %s \n\n", where);
        if (locAddr != NULL) {
            *locAddr = callerSP[0];
        }
        return;
    }

    if (GetTaskStackBounds(task, (ULONG)callerSP, &lower, &upper)) {
        end = (ULONG *)(upper & ~3UL);
    } else {
        end = NULL;
    }

    p = callerSP + 1;
    for (n = 0; n < ALERT_STACK_SCAN_LONGS; n++, p++) {
        if (end != NULL && p >= end) {
            break;
        }
        if (end == NULL && !AddressReadable((ULONG)p)) {
            break;
        }
        /* A data pointer into code is not a caller; the trace uses the same test */
        if (!LooksLikeReturnAddress(*p)) {
            continue;
        }
        if (SegTrackerLookup(*p, *p >= 2 ? *p - 2 : *p, where, sizeof(where))) {
            SNPrintf(out, outSize, "Location: %s \n\n", where);
            if (locAddr != NULL) {
                *locAddr = *p;
            }
            return;
        }
    }
}

/*
 * TRUE when the instruction just before a possible return address is a
 * JSR or BSR. The stack also holds data pointers into code, so this keeps
 * those out of the trace. 68020 full-format extensions are not checked:
 * a missed frame is better than a false one, and the common encodings
 * (absolute, PC-relative, brief indexed) are covered.
 */
static BOOL LooksLikeReturnAddress(ULONG addr)
{
    UWORD op;
    UWORD mode;

    if (addr < 6 || (addr & 1UL) != 0) {
        return FALSE;
    }
    if (!AddressReadable(addr - 2) || !AddressReadable(addr - 1)) {
        return FALSE;
    }
    op = *(UWORD *)(addr - 2);

    /* BSR.S, and the two-byte JSR forms: (An), abs.l is longer */
    if ((op & 0xFF00) == 0x6100 && (op & 0x00FF) != 0 && (op & 0x00FF) != 0x00FF) {
        return TRUE;
    }
    if ((op & 0xFFF8) == 0x4E90) {          /* JSR (An) */
        return TRUE;
    }

    if (!AddressReadable(addr - 4) || !AddressReadable(addr - 3)) {
        return FALSE;
    }
    op = *(UWORD *)(addr - 4);
    if (op == 0x6100) {                     /* BSR.W */
        return TRUE;
    }
    if ((op & 0xFFF8) == 0x4EA8) {          /* JSR (d16,An) */
        return TRUE;
    }
    if (op == 0x4EB8 || op == 0x4EBA) {     /* JSR abs.W / (d16,PC) */
        return TRUE;
    }
    mode = op & 0x003F;
    if ((op & 0xFFC0) == 0x4E80 && (mode & 0x0038) == 0x0030) {
        return TRUE;                        /* JSR (d8,An,Xn) brief */
    }
    if (op == 0x4EBB) {                     /* JSR (d8,PC,Xn) brief */
        return TRUE;
    }

    if (!AddressReadable(addr - 6) || !AddressReadable(addr - 5)) {
        return FALSE;
    }
    op = *(UWORD *)(addr - 6);
    if (op == 0x4EB9 || op == 0x61FF) {     /* JSR abs.L / BSR.L */
        return TRUE;
    }
    return FALSE;
}

/*
 * Callers above the location, only when SegTracker is running. Each frame
 * is a return address SegTracker knows, preceded by a call instruction.
 * The address already shown as Location is left out. Stops at the top of
 * the stack, and at ALERT_TRACE_FRAMES lines; a further frame is marked
 * with "...".
 */
static VOID FormatAlertTrace(char *out, ULONG outSize, struct Task *task, ULONG *callerSP,
    struct InsightTrapRecord *trap, ULONG skipAddr)
{
    char where[200];
    char prev[200];
    ULONG lower;
    ULONG upper;
    ULONG *p;
    ULONG *end;
    ULONG n;
    ULONG frames;
    ULONG used;
    ULONG len;
    BOOL haveSegTracker;
    BOOL more;

    out[0] = '\0';
    if (callerSP == NULL || ((ULONG)callerSP & 1UL) != 0 ||
        !AddressReadable((ULONG)callerSP)) {
        return;
    }
    Forbid();
    haveSegTracker = (BOOL)(FindSemaphore((STRPTR)SEGTRACKER_SEM_NAME) != NULL);
    Permit();
    if (!haveSegTracker) {
        return;
    }

    if (GetTaskStackBounds(task, (ULONG)callerSP, &lower, &upper)) {
        end = (ULONG *)(upper & ~3UL);
    } else {
        end = NULL;
    }

    /*
     * callerSP[0] is the Alert() return address. For a trap that is the
     * resume stub in Insight, already left out by skipAddr when the fault
     * PC was found; the stub itself is never a useful frame.
     */
    p = callerSP + 1;
    frames = 0;
    used = 0;
    more = FALSE;
    prev[0] = '\0';

    for (n = 0; n < ALERT_TRACE_SCAN_LONGS; n++, p++) {
        if (end != NULL && p >= end) {
            break;
        }
        if (end == NULL && !AddressReadable((ULONG)p)) {
            break;
        }
        if (*p == skipAddr) {
            continue;
        }
        if (trap != NULL &&
            *p >= (ULONG)InsightTrapResume && *p < (ULONG)InsightTrapResumeEnd) {
            continue;
        }
        if (!LooksLikeReturnAddress(*p)) {
            continue;
        }
        /* Return address: the line table is asked about the call, two bytes back */
        if (!SegTrackerLookup(*p, *p >= 2 ? *p - 2 : *p, where, sizeof(where))) {
            continue;
        }
        /* The same return address is often saved more than once */
        if (prev[0] != '\0' && Stricmp((CONST_STRPTR)prev, (CONST_STRPTR)where) == 0) {
            continue;
        }
        if (frames >= ALERT_TRACE_FRAMES) {
            more = TRUE;
            break;
        }
        if (frames == 0) {
            if (used + 14 >= outSize) {
                return;
            }
            SNPrintf(out + used, outSize - used, "Stacktrace: \n");
            while (out[used] != '\0') {
                used++;
            }
        }
        len = 0;
        while (where[len] != '\0') {
            len++;
        }
        if (used + len + 4 >= outSize) {
            more = TRUE;
            break;
        }
        SNPrintf(out + used, outSize - used, "%s \n", where);
        while (out[used] != '\0') {
            used++;
        }
        frames++;
        {
            ULONG i;

            i = 0;
            while (i < sizeof(prev) - 1 && where[i] != '\0') {
                prev[i] = where[i];
                i++;
            }
            prev[i] = '\0';
        }
    }

    if (frames == 0) {
        out[0] = '\0';
        return;
    }
    if (more && used + 6 < outSize) {
        SNPrintf(out + used, outSize - used, "... \n");
        while (out[used] != '\0') {
            used++;
        }
    }
    if (used + 2 < outSize) {
        out[used] = '\n';
        out[used + 1] = '\0';
    }
}

/*
 * "Stack: <used>/<size>" at the time of the alert; an overflowed stack is a
 * common cause of illegal instruction and memory list alerts.
 */
static VOID FormatAlertStack(char *out, ULONG outSize, struct Task *task, ULONG *callerSP)
{
    ULONG lower;
    ULONG upper;

    out[0] = '\0';
    if (task == NULL || callerSP == NULL) {
        return;
    }

    if (!GetTaskStackBounds(task, (ULONG)callerSP, &lower, &upper)) {
        SNPrintf(out, outSize, "Stack: \33boverflow\33n \n\n");
        return;
    }
    SNPrintf(out, outSize, "Stack: %lu/%lu \n\n", upper - (ULONG)callerSP, upper - lower);
}

/*
 * Resident side of the patch: show the alert with requester.class on the
 * resident's own stack and send the choice back to the waiting task.
 */
static VOID ResidentShowAlert(struct InsightAlertMsg *am)
{
    static char body[2048];
    static char taskName[128];
    static char command[256];
    static char taskLine[512];
    static char locationLine[256];
    static char addressLine[64];
    static char traceLine[768];
    static char stackLine[128];
    UBYTE name[PERSISTENT_NAME_LEN];
    struct InsightTrapRecord trap;
    struct ErrorInfo *info;
    struct Task *task;
    STRPTR description;
    STRPTR explanation;
    CONST_STRPTR shownName;
    CONST_STRPTR shownCommand;
    ULONG alertNum;
    ULONG taskAddr;
    ULONG choice;
    ULONG locAddr;
    LONG result;
    BOOL fromTrap;

    alertNum = am->alertNum;
    taskAddr = am->taskPtr;
    task = (struct Task *)taskAddr;

    ResidentSelectLibraries();

    /* The task is asleep in the patch, so its name and stack are still valid */
    ReadTaskNames(task, taskName, sizeof(taskName), command, sizeof(command));

    shownName = (CONST_STRPTR)taskName;
    shownCommand = (CONST_STRPTR)command;
    if (taskName[0] == '\0' && command[0] == '\0') {
        GetTaskDisplayName(task, name);
        shownName = (CONST_STRPTR)name;
    }

    fromTrap = TakeTrapRecord(taskAddr, alertNum, &trap);
    locAddr = 0;
    FormatAlertLocation(locationLine, sizeof(locationLine), task, am->callerSP,
        fromTrap ? &trap : NULL, &locAddr);
    FormatAlertTrace(traceLine, sizeof(traceLine), task, am->callerSP,
        fromTrap ? &trap : NULL, locAddr);
    FormatAlertStack(stackLine, sizeof(stackLine), task, am->callerSP);
    addressLine[0] = '\0';
    if (fromTrap && trap.tr_Fault != 0 && (trap.tr_Trap == 2 || trap.tr_Trap == 3)) {
        SNPrintf(addressLine, sizeof(addressLine), "Address: $%08lX \n\n", trap.tr_Fault);
    }

    info = GainInsight(alertNum);
    if (info != NULL) {
        description = info->description;
        explanation = info->insight;
    } else {
        description = (STRPTR)"Unknown Error";
        explanation = (STRPTR)"No Insight for this error code.";
    }

    FormatTaskLineNamed(taskLine, sizeof(taskLine), taskAddr, shownName, shownCommand,
        (CONST_STRPTR)"\33b", (CONST_STRPTR)"\33n");
    SNPrintf(body, sizeof(body),
             "\n\n"
             "Error Code: 0x%08lX \n\n"
             "%s"
             "%s"
             "%s"
             "%s"
             "%s"
             "Error: %s \n\n"
             "\33i%s\33n \n\n",
             alertNum, taskLine, locationLine, addressLine, traceLine, stackLine,
             description, explanation);

    if (info != NULL) {
        FreeErrorInfo(info);
    }

    if ((alertNum & AT_DeadEnd) != 0) {
        /* Rightmost gadget is 0: closing the requester suspends, never reboots */
        result = ShowInsightRequester((CONST_STRPTR)"Software Failure", REQIMAGE_ERROR,
            (CONST_STRPTR)"Reboot|Suspend", (STRPTR)body);
        if (result == 1) {
            choice = ALERT_CHOICE_REBOOT;
        } else if (result == 0) {
            choice = ALERT_CHOICE_SUSPEND;
        } else {
            choice = ALERT_CHOICE_FALLBACK;
        }
    } else {
        result = ShowInsightRequester((CONST_STRPTR)"Recoverable Alert", REQIMAGE_WARNING,
            (CONST_STRPTR)"Ok", (STRPTR)body);
        if (result < 0) {
            choice = ALERT_CHOICE_FALLBACK;
        } else {
            choice = ALERT_CHOICE_CONTINUE;
        }
    }

    if (choice == ALERT_CHOICE_REBOOT) {
        /*
         * Journal, startup module record and $100/$104 let Insight name the
         * task after the restart.
         */
        UpdateTaskListInPersistentMemory();
        InsightBootSetPending(alertNum, taskAddr, (CONST_STRPTR)taskName,
            (CONST_STRPTR)command);
        WriteLastAlertZeroPageBlitter(alertNum, taskAddr);
        ColdReboot();
    }

    AlertMsgComplete(am, choice);
}

/**
 * @brief Converts a hexadecimal string to a ULONG.
 * @param hexString The null-terminated string containing the hex value.
 * @return The converted ULONG value.
 * 
 * This function parses hex strings the same way ParseLastAlert reads ULONG values
 * from memory - as a big-endian 32-bit value. The string is processed left-to-right,
 * with each character representing 4 bits, building the value from most significant
 * to least significant digit.
 */
ULONG HexStringToULong(STRPTR hexString) {
    ULONG result;
    char localBuffer[32];
    int startIdx;
    int digitCount;
    unsigned char charVal;
    ULONG digitVal;
    int i;

    result = 0;
    startIdx = 0;
    digitCount = 0;
    
    /* Check for NULL pointer or empty string */
    if (hexString == NULL || hexString[0] == '\0') {
        return (ULONG)-1;
    }

    /* Copy string to local buffer */
    i = 0;
    while (i < 31 && hexString[i] != '\0') {
        localBuffer[i] = hexString[i];
        i++;
    }
    localBuffer[i] = '\0';

    /* Skip "0x" prefix if present */
    if (localBuffer[0] == '0' && (localBuffer[1] == 'x' || localBuffer[1] == 'X')) {
        startIdx = 2;
    }

    /* Check if we have at least one character after prefix */
    if (localBuffer[startIdx] == '\0') {
        return (ULONG)-1;
    }

    /* Process each character from left to right using while loop */
    i = startIdx;
    
    while (i < 32 && localBuffer[i] != '\0' && digitCount < 8) {
        charVal = (unsigned char)localBuffer[i];
        
        /* Convert to uppercase */
        if (charVal >= 'a' && charVal <= 'z') {
            charVal = charVal - 'a' + 'A';
        }
        
        /* Convert hex char to digit value */
        if (charVal >= '0' && charVal <= '9') {
            digitVal = charVal - '0';
        } else if (charVal >= 'A' && charVal <= 'F') {
            digitVal = charVal - 'A' + 10;
        } else {
            return (ULONG)-1;
        }
        
        /* Shift result left by 4 bits and add new digit */
        result = (result << 4) | digitVal;
        
        digitCount = digitCount + 1;
        i = i + 1;
    }

    /* Check for too many digits */
    if (localBuffer[i] != '\0') {
        return (ULONG)-1;
    }
    
    /* Must have exactly 8 digits */
    if (digitCount != 8) {
        return (ULONG)-1;
    }
    
    return result;
}

/**
 * @brief Checks if a string looks like a hexadecimal number.
 * @param str The null-terminated string to check.
 * @return TRUE if the string looks like a hex number, FALSE otherwise.
 * 
 * A string looks like a hex number if:
 * - It starts with "0x" or "0X" followed by one or more hex digits, OR
 * - It consists entirely of hex digits (0-9, A-F, a-f)
 */
BOOL LooksLikeHexNumber(STRPTR str) {
    STRPTR current;
    unsigned char tempChar;
    
    /* Check for NULL pointer or empty string */
    if (str == NULL || *str == '\0') {
        return FALSE;
    }
    
    current = str;
    
    /* Skip "0x" or "0X" prefix if present */
    if (current[0] == '0' && (current[1] == 'x' || current[1] == 'X')) {
        current += 2;
        /* After 0x prefix, we must have at least one hex digit */
        if (*current == '\0') {
            return FALSE;
        }
    }
    
    /* Check if remaining characters are all hex digits */
    while (*current != '\0') {
        tempChar = (unsigned char)*current;
        
        /* Convert to uppercase for case-insensitive processing */
        if (tempChar >= 'a' && tempChar <= 'z') {
            tempChar = tempChar - 'a' + 'A';
        }
        
        /* Check if it's a valid hex digit */
        if (!((tempChar >= '0' && tempChar <= '9') || 
              (tempChar >= 'A' && tempChar <= 'F'))) {
            return FALSE;  /* Invalid character found */
        }
        
        current++;
    }
    
    /* All characters are valid hex digits */
    return TRUE;
}

/**
 * @brief Validates that a string is exactly 8 hexadecimal digits.
 * @param hexString The null-terminated string to validate.
 * @return TRUE if the string is exactly 8 hex digits (with or without 0x prefix), FALSE otherwise.
 * 
 * This function ensures the error code is exactly 8 hex digits, which represents a 32-bit value.
 * The string may optionally start with "0x" or "0X" prefix.
 */
BOOL ValidateHexErrorCode(STRPTR hexString) {
    STRPTR current;
    int digitCount = 0;
    unsigned char tempChar;
    
    /* Check for NULL pointer or empty string */
    if (hexString == NULL || *hexString == '\0') {
        return FALSE;
    }
    
    current = hexString;
    
    /* Skip "0x" or "0X" prefix if present */
    if (current[0] == '0' && (current[1] == 'x' || current[1] == 'X')) {
        current += 2;
    }
    
    /* Count hex digits - must be exactly 8 */
    while (*current != '\0') {
        tempChar = (unsigned char)*current;
        
        /* Convert to uppercase for case-insensitive processing */
        if (tempChar >= 'a' && tempChar <= 'z') {
            tempChar = tempChar - 'a' + 'A';
        }
        
        /* Check if it's a valid hex digit */
        if ((tempChar >= '0' && tempChar <= '9') || 
            (tempChar >= 'A' && tempChar <= 'F')) {
            digitCount++;
        } else {
            /* Invalid character found */
            return FALSE;
        }
        
        current++;
    }
    
    /* Must be exactly 8 hex digits */
    return (BOOL)(digitCount == 8);
}

/*
 * Parse the LastAlert array from SysBase to get the complete error code and task ID.
 * Returns (ULONG)-1 if no error, otherwise the error code.
 * 
 * Exec keeps the alert number in LastAlert[0] and the task in LastAlert[1]
 * (as exec's own alert.hook and NewAlertHook read them after a reset).
 */
ULONG ParseLastAlert(ULONG *taskID) {
    ULONG errorCode = (ULONG)-1;
    struct ExecBase *sysBase;
    ULONG guruFromMemory;
    ULONG zAlert, zTask;

    // Try to get SysBase from the system - this is the robust way
    // On Amiga, SysBase is at address 4
    sysBase = *(struct ExecBase **)4;
    
    // Fallback: if direct access fails, try the global SysBase variable
    if (sysBase == NULL && SysBase != NULL) {
        sysBase = SysBase;
    }
    
    // Check if running on AmigaOS 4 (version 50 or above)
    // LastAlert structure doesn't exist on OS4, so fail silently
    if (sysBase != NULL && sysBase->LibNode.lib_Version >= 50) {
        *taskID = 0;
        return (ULONG)-1;  // Return "no error" silently
    }
    
    if (sysBase != NULL) {
        zAlert = 0;
        zTask = 0;
        guruFromMemory = 0;

        /* Safe read of zero-page $100/$104 using the blitter (Enforcer friendly) */
        if (ReadLastAlertZeroPageBlitter(&zAlert, &zTask)) {
            guruFromMemory = zAlert;
        }

        if (guruFromMemory != 0) {
            errorCode = guruFromMemory;
            *taskID = zTask;
        } else {
            ULONG la0 = sysBase->LastAlert[0];
            ULONG la1 = sysBase->LastAlert[1];
            
            // Check if there's actually an error code (not -1 or 0)
            if (la0 != (ULONG)-1 && la0 != 0) {
                errorCode = la0;
                *taskID = la1;
            } else {
                *taskID = 0;
            }
        }
    } else {
        *taskID = 0;
    }
    
    return errorCode;
}

static BOOL ReadLastAlertZeroPageBlitter(ULONG *outAlert, ULONG *outTask)
{
    if (outAlert == NULL || outTask == NULL) {
        return FALSE;
    }

    *outAlert = 0;
    *outTask = 0;
    return BlitZeroPageAlert(outAlert, outTask, FALSE);
}

/*
 * Leave the alert where exec leaves it ($100 number, $104 task) so the
 * Insight run after ColdReboot() reports it as it would a real guru.
 */
static BOOL WriteLastAlertZeroPageBlitter(ULONG alertNum, ULONG taskAddr)
{
    return BlitZeroPageAlert(&alertNum, &taskAddr, TRUE);
}

/*
 * Copy the 8-byte alert record between zero-page $100 and a chip buffer
 * with the blitter: the CPU must not touch page zero under Enforcer/MMU.
 */
static BOOL BlitZeroPageAlert(ULONG *alertNum, ULONG *taskAddr, BOOL toZeroPage)
{
    struct Library *gfx;
    struct GfxBase *oldGfxBase;
    APTR buf;
    ULONG *lp;
    volatile UWORD *custom;
    volatile ULONG *customL;

    if (alertNum == NULL || taskAddr == NULL) {
        return FALSE;
    }

    /* Avoid this path on OS4+ */
    if (SysBase != NULL && SysBase->LibNode.lib_Version >= 50) {
        return FALSE;
    }

    gfx = OpenLibrary("graphics.library", 37);
    if (gfx == NULL) {
        return FALSE;
    }

    oldGfxBase = GfxBase;
    GfxBase = (struct GfxBase *)gfx;

    buf = AllocMem(8, MEMF_CHIP | MEMF_CLEAR);
    if (buf == NULL) {
        GfxBase = oldGfxBase;
        CloseLibrary(gfx);
        return FALSE;
    }

    lp = (ULONG *)buf;
    if (toZeroPage) {
        lp[0] = *alertNum;
        lp[1] = *taskAddr;
    }

    /* Own the blitter to avoid conflicts */
    OwnBlitter();
    WaitBlit();

    custom = (volatile UWORD *)0x00DFF000;
    customL = (volatile ULONG *)0x00DFF000;

    /* A = source, D = destination */
    if (toZeroPage) {
        customL[0x54/4] = (ULONG)0x00000100; /* BLTDPT */
        customL[0x50/4] = (ULONG)buf;        /* BLTAPT */
    } else {
        customL[0x54/4] = (ULONG)buf;        /* BLTDPT */
        customL[0x50/4] = (ULONG)0x00000100; /* BLTAPT */
    }
    /* modulos */
    custom[0x64/2] = 0; /* BLTAMOD */
    custom[0x66/2] = 0; /* BLTDMOD */
    /* masks */
    custom[0x44/2] = 0xFFFF; /* BLTAFWM */
    custom[0x46/2] = 0xFFFF; /* BLTALWM */
    /* control: write both CON0 and CON1 as a long like LAlert (A->D copy) */
    customL[0x40/4] = 0x09F00000UL;
    /* start blit: size word */
    custom[0x58/2] = 0x0044; /* BLTSIZE: width=4 words, height=1 */

    WaitBlit();
    DisownBlitter();

    if (!toZeroPage) {
        *alertNum = lp[0];
        *taskAddr = lp[1];
    }

    FreeMem(buf, 8);
    GfxBase = oldGfxBase;
    CloseLibrary(gfx);

    return TRUE;
}

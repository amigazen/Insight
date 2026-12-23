/*
 * TestAlert.c
 *
 * Raise a real exec Alert() with a chosen alert code, from this task, so
 * the whole path can be tested: the system guru (or Insight's ALERTPATCH
 * requester when the resident runs with it), exec recording the alert for
 * the next boot, and Insight naming the task afterwards.
 *
 * Usage:  TestAlert [CODE]       e.g.  TestAlert 80000003
 *                                      TestAlert 0x01000009
 *         TestAlert TRAP <n>     e.g.  TestAlert TRAP 4
 *
 * CODE defaults to 80000003 (dead-end address error). Codes with bit 31
 * set (8xxxxxxx) are dead-end alerts: exec offers Suspend/Reboot and
 * Alert() does not return. Other codes are recoverable and return.
 *
 * TRAP makes the CPU raise exception <n> itself instead of calling
 * Alert(), to test Insight's trap handler (fault location from the real
 * program counter) and exec's default trap path:
 *   3  address error    (jump to an odd address)
 *   4  illegal instruction
 *   5  divide by zero
 *   6  CHK out of bounds
 *   7  TRAPV with overflow set
 *   8  privilege violation (RTE in user mode)
 *   A  line-A opcode
 *   B  line-F opcode
 * Bus errors (2) depend on the board's memory decoding and are not offered.
 *
 * C89 / ANSI C.
 */

#include <exec/types.h>
#include <exec/alerts.h>
#include <exec/execbase.h>
#include <proto/exec.h>
#include <proto/dos.h>

const char verstag[] = "$VER: TestAlert 1.2 (21.12.2026)";

/*
 * Machine code for each exception, ending in RTS in case a trap handler
 * resumes after the faulting instruction. Kept in data and run through a
 * function pointer so no assembler is needed.
 */
static UWORD trapIllegal[] = { 0x4AFC, 0x4E75 };                 /* ILLEGAL             */
static UWORD trapDivZero[] = { 0x7000, 0x81C0, 0x4E75 };         /* MOVEQ #0,D0; DIVS D0,D0 */
static UWORD trapChk[]     = { 0x70FF, 0x4180, 0x4E75 };         /* MOVEQ #-1,D0; CHK D0,D0 */
static UWORD trapTrapV[]   = { 0x44FC, 0x0002, 0x4E76, 0x4E75 }; /* MOVE #2,CCR; TRAPV  */
static UWORD trapPriv[]    = { 0x4E73, 0x4E75 };                 /* RTE                 */
static UWORD trapLineA[]   = { 0xA000, 0x4E75 };                 /* line-A              */
static UWORD trapLineF[]   = { 0xFFFF, 0x4E75 };                 /* line-F, coprocessor 7 */

typedef VOID (*TrapCodeFunc)(VOID);

/*
 * Parse 1-8 hex digits with optional 0x prefix. Returns FALSE on bad input
 * so that a code of 0 is not confused with an error.
 */
static BOOL ParseHex(const char *s, ULONG *out)
{
    ULONG v;
    int i;
    char c;
    ULONG d;

    v = 0;
    i = 0;

    if (s == NULL || out == NULL) {
        return FALSE;
    }

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    } else if (s[0] == '$') {
        s += 1;
    }

    while (s[i] != '\0') {
        if (i >= 8) {
            return FALSE;
        }
        c = s[i];
        if (c >= 'a' && c <= 'f') {
            c = (char)(c - 'a' + 'A');
        }
        if (c >= '0' && c <= '9') {
            d = (ULONG)(c - '0');
        } else if (c >= 'A' && c <= 'F') {
            d = (ULONG)(c - 'A' + 10);
        } else {
            return FALSE;
        }
        v = (v << 4) | d;
        i++;
    }

    if (i == 0) {
        return FALSE;
    }

    *out = v;
    return TRUE;
}

/* Exec Alert() LVO */
#define LVO_ALERT (-108)

/*
 * Report where the Alert() vector points, so a missing ALERTPATCH (tooltype
 * not read, or install failed) can be told apart from a patch that is in
 * place but passes the alert on. The jump table entry is JMP abs.l
 * (0x4EF9) followed by the target address. Kickstart ROM lives at
 * $F80000-$FFFFFF (and $E00000-$E7FFFF on 1MB ROMs); anything else means
 * something has SetFunction()ed Alert().
 */
static VOID ReportAlertVector(VOID)
{
    UBYTE *entry;
    ULONG target;
    struct MsgPort *port;

    entry = (UBYTE *)SysBase + LVO_ALERT;
    if (*(UWORD *)entry != 0x4EF9) {
        Printf("TestAlert: Alert() vector has an unexpected format\n");
    } else {
        target = *(ULONG *)(entry + 2);
        if ((target >= 0xF80000UL && target <= 0xFFFFFFUL) ||
            (target >= 0xE00000UL && target <= 0xE7FFFFUL)) {
            Printf("TestAlert: Alert() -> 0x%08lX (ROM, not patched)\n", target);
        } else {
            Printf("TestAlert: Alert() -> 0x%08lX (patched)\n", target);
        }
    }

    Forbid();
    port = FindPort((STRPTR)"INSIGHT");
    Permit();
    Printf("TestAlert: Insight resident %s\n",
        (port != NULL) ? "running" : "not running");
}

static BOOL IsTrapKeyword(const char *s)
{
    return (BOOL)((s[0] == 'T' || s[0] == 't') && (s[1] == 'R' || s[1] == 'r') &&
                  (s[2] == 'A' || s[2] == 'a') && (s[3] == 'P' || s[3] == 'p') &&
                  s[4] == '\0');
}

/*
 * Make the CPU raise exception <trap>. Returns only if something handled
 * the exception and resumed (exec's default turns it into a dead-end
 * alert, so normally it does not).
 */
static int RaiseTrap(ULONG trap)
{
    TrapCodeFunc fn;
    struct Task *me;

    switch (trap) {
    case 3:
        /* Instruction fetch from an odd address faults on every 680x0 */
        fn = (TrapCodeFunc)((ULONG)trapIllegal + 1UL);
        break;
    case 4:  fn = (TrapCodeFunc)trapIllegal; break;
    case 5:  fn = (TrapCodeFunc)trapDivZero; break;
    case 6:  fn = (TrapCodeFunc)trapChk;     break;
    case 7:  fn = (TrapCodeFunc)trapTrapV;   break;
    case 8:  fn = (TrapCodeFunc)trapPriv;    break;
    case 10: fn = (TrapCodeFunc)trapLineA;   break;
    case 11: fn = (TrapCodeFunc)trapLineF;   break;
    default:
        Printf("TestAlert: unsupported trap %lX (use 3-8, A or B)\n", trap);
        return RETURN_ERROR;
    }

    me = FindTask(NULL);
    ReportAlertVector();
    Printf("TestAlert: task 0x%08lX \"%s\"\n", (ULONG)me,
        (me->tc_Node.ln_Name != NULL) ? me->tc_Node.ln_Name : "(no name)");
    Printf("TestAlert: raising CPU exception %lX at 0x%08lX (alert 0x%08lX)\n",
        trap, (ULONG)fn, trap | AT_DeadEnd);
    Flush(Output());
    Delay(10);

    /* The code arrays are data: make sure the instruction cache sees them */
    if (SysBase->LibNode.lib_Version >= 37) {
        CacheClearU();
    }
    fn();

    Printf("TestAlert: execution resumed after the exception\n");
    return RETURN_OK;
}

int main(int argc, char **argv)
{
    ULONG code;
    ULONG trap;
    struct Task *me;

    code = 0x80000003UL;
    if (argc >= 2 && IsTrapKeyword(argv[1])) {
        if (argc < 3 || !ParseHex(argv[2], &trap)) {
            Printf("Usage: TestAlert TRAP <n>   n = 3-8, A or B\n");
            return RETURN_ERROR;
        }
        return RaiseTrap(trap);
    }
    if (argc >= 2) {
        if (!ParseHex(argv[1], &code) || code == 0) {
            Printf("TestAlert: invalid alert code '%s'\n", argv[1]);
            Printf("Usage: TestAlert [CODE]   e.g. TestAlert 80000003\n");
            Printf("       TestAlert TRAP <n> n = 3-8, A or B\n");
            return RETURN_ERROR;
        }
    }

    me = FindTask(NULL);

    ReportAlertVector();

    Printf("TestAlert: task 0x%08lX \"%s\"\n", (ULONG)me,
        (me->tc_Node.ln_Name != NULL) ? me->tc_Node.ln_Name : "(no name)");
    if ((code & AT_DeadEnd) != 0) {
        Printf("TestAlert: raising dead-end alert 0x%08lX (does not return)\n", code);
    } else {
        Printf("TestAlert: raising recoverable alert 0x%08lX\n", code);
    }
    /* Make sure the text is out before the display changes */
    Flush(Output());
    Delay(10);

    Alert(code);

    Printf("TestAlert: Alert() returned\n");
    return RETURN_OK;
}

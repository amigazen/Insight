/*
 * Insight resident.
 *
 * Running instance: FindTask(INSIGHT_RESIDENT_TASK) and tc_UserData -> MsgPort.
 * SegTracker API: FindSemaphore(INSIGHT_SEM_NAME) -> struct InsightSem *.
 */

#ifndef INSIGHT_RESIDENT_H
#define INSIGHT_RESIDENT_H

#include <exec/types.h>
#include <exec/ports.h>
#include <exec/semaphores.h>

#define INSIGHT_RESIDENT_TASK  "Insight"
#define INSIGHT_SEM_NAME       "InsightJournal"
#define INSIGHT_SEM_MAGIC      0x494E534AUL  /* "INSJ" */

struct InsightSem {
    struct SignalSemaphore is_Semaphore;
    ULONG is_Magic;
    struct MsgPort *is_ControlPort;
};

#endif /* INSIGHT_RESIDENT_H */

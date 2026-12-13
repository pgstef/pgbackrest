/***********************************************************************************************************************************
Command Lock Handler
***********************************************************************************************************************************/
#include <build.h>

#include "command/lock.h"
#include "common/debug.h"
#include "common/log.h"
#include "common/memContext.h"
#include "common/time.h"
#include "config/config.h"
#include "protocol/helper.h"

/***********************************************************************************************************************************
Minimum time between lock data writes to remotes
***********************************************************************************************************************************/
#define CMD_LOCK_REMOTE_WRITE_TIME                                  ((TimeMSec)30000)

/***********************************************************************************************************************************
Local variables
***********************************************************************************************************************************/
static struct CmdLockLocal
{
    bool held;                                                      // Is the lock being held?
    MemContext *memContext;                                         // Mem context for lock data
    LockWriteParam data;                                            // Lock data written by the command
    unsigned int remoteState;                                       // State of the last lock data written to remotes
    TimeMSec remoteTime;                                            // Time the lock data was last written to remotes
} cmdLockLocal;

/***********************************************************************************************************************************
Lock type names
***********************************************************************************************************************************/
static const char *const lockTypeName[] =
{
    "archive",                                                      // lockTypeArchive
    "backup",                                                       // lockTypeBackup
    "check",                                                        // lockTypeCheck
    "restore",                                                      // lockTypeRestore
};

/***********************************************************************************************************************************
Generate lock file name
***********************************************************************************************************************************/
static String *
cmdLockFileName(const String *const stanza, const LockType lockType, const unsigned int repoKey)
{
    FUNCTION_TEST_BEGIN();
        FUNCTION_TEST_PARAM(STRING, stanza);
        FUNCTION_TEST_PARAM(ENUM, lockType);
        FUNCTION_TEST_PARAM(UINT, repoKey);
    FUNCTION_TEST_END();

    ASSERT(stanza != NULL);
    ASSERT(lockType < lockTypeAll);
    ASSERT(repoKey > 0);

    FUNCTION_TEST_RETURN(STRING, strNewFmt("%s-%s-%u" LOCK_FILE_EXT, strZ(stanza), lockTypeName[lockType], repoKey));
}

/**********************************************************************************************************************************/
FN_EXTERN StringList *
cmdLockList(void)
{
    FUNCTION_TEST_VOID();

    ASSERT(cfgLockType() != lockTypeNone);

    StringList *const result = strLstNew();

    MEM_CONTEXT_TEMP_BEGIN()
    {
        const LockType lockType = cfgLockType();
        const LockType lockMin = lockType == lockTypeAll ? lockTypeArchive : lockType;
        const LockType lockMax = lockType == lockTypeAll ? (lockTypeAll - 1) : lockType;

        const bool repoSet = cfgOptionTest(cfgOptRepo);
        const unsigned int repoMin = repoSet ? cfgOptionGroupIdxDefault(cfgOptGrpRepo) : 0;
        const unsigned int repoMax = repoSet ? repoMin : cfgOptionGroupIdxTotal(cfgOptGrpRepo) - 1;

        for (LockType lockIdx = lockMin; lockIdx <= lockMax; lockIdx++)
        {
            // A check lock is only acquired by the check command
            if (lockType == lockTypeAll && lockIdx == lockTypeCheck)
                continue;

            for (unsigned int repoIdx = repoMin; repoIdx <= repoMax; repoIdx++)
            {
                strLstAdd(
                    result, cmdLockFileName(cfgOptionStr(cfgOptStanza), lockIdx, cfgOptionGroupIdxToKey(cfgOptGrpRepo, repoIdx)));
            }
        }
    }
    MEM_CONTEXT_TEMP_END();

    FUNCTION_TEST_RETURN(STRING_LIST, result);
}

/**********************************************************************************************************************************/
FN_EXTERN bool
cmdLockAcquire(const LockAcquireParam param)
{
    FUNCTION_LOG_BEGIN(logLevelDebug);
        FUNCTION_LOG_PARAM(BOOL, param.returnOnNoLock);
    FUNCTION_LOG_END();

    bool result = true;

    // Don't allow return on no lock when locking more than one file. This makes cleanup difficult and there are no known use cases.
    ASSERT(!param.returnOnNoLock || cfgLockType() != lockTypeAll);

    // Don't allow another lock if one is already held
    if (cmdLockLocal.held)
        THROW(AssertError, "lock is already held by this process");

    // Lock files
    MEM_CONTEXT_TEMP_BEGIN()
    {
        const StringList *const lockList = cfgOptionTest(cfgOptLock) ? strLstNewVarLst(cfgOptionLst(cfgOptLock)) : cmdLockList();

        // A check lock is shared so that checks can run at the same time
        LockAcquireParam lockParam = param;
        lockParam.shared = cfgLockType() == lockTypeCheck;

        for (unsigned int lockListIdx = 0; lockListIdx < strLstSize(lockList); lockListIdx++)
            result = lockAcquire(strLstGet(lockList, lockListIdx), lockParam);
    }
    MEM_CONTEXT_TEMP_END();

    // Set lock held flag
    cmdLockLocal.held = result;

    FUNCTION_LOG_RETURN(BOOL, result);
}

/**********************************************************************************************************************************/
FN_EXTERN bool
cmdLockOwn(void)
{
    FUNCTION_LOG_VOID(logLevelDebug);

    ASSERT(cfgLockType() != lockTypeNone);

    bool result = false;

    MEM_CONTEXT_TEMP_BEGIN()
    {
        const StringList *const lockList = cmdLockList();

        // A valid lock held by our own exec id means our own async process is running and holding the lock
        for (unsigned int lockListIdx = 0; lockListIdx < strLstSize(lockList); lockListIdx++)
        {
            const LockReadResult lockResult = lockReadP(strLstGet(lockList, lockListIdx));

            if (lockResult.status == lockReadStatusValid && strEq(lockResult.data.execId, lockExecId()))
            {
                result = true;
                break;
            }
        }
    }
    MEM_CONTEXT_TEMP_END();

    FUNCTION_LOG_RETURN(BOOL, result);
}

/***********************************************************************************************************************************
Get the state of lock data as a bit mask. The state is the fields set and whether the copy is complete.
***********************************************************************************************************************************/
static unsigned int
cmdLockDataState(const LockWriteParam data)
{
    FUNCTION_TEST_BEGIN();
        FUNCTION_TEST_PARAM(VARIANT, data.percentComplete);
        FUNCTION_TEST_PARAM(VARIANT, data.sizeComplete);
        FUNCTION_TEST_PARAM(VARIANT, data.size);
        FUNCTION_TEST_PARAM(STRING, data.walStart);
        FUNCTION_TEST_PARAM(STRING, data.walStop);
    FUNCTION_TEST_END();

    // The sizes are set together
    ASSERT((data.sizeComplete == NULL) == (data.size == NULL));

    FUNCTION_TEST_RETURN(
        UINT,
        (unsigned int)(data.percentComplete != NULL) | (unsigned int)(data.sizeComplete != NULL) << 1 |
        (unsigned int)(data.size != NULL) << 2 | (unsigned int)(data.walStart != NULL) << 3 |
        (unsigned int)(data.walStop != NULL) << 4 |
        (unsigned int)(data.size != NULL && varUInt64(data.sizeComplete) == varUInt64(data.size)) << 5);
}

/**********************************************************************************************************************************/
FN_EXTERN void
cmdLockWrite(const LockWriteParam param)
{
    FUNCTION_LOG_BEGIN(logLevelTrace);
        FUNCTION_LOG_PARAM(VARIANT, param.percentComplete);
        FUNCTION_LOG_PARAM(VARIANT, param.sizeComplete);
        FUNCTION_LOG_PARAM(VARIANT, param.size);
        FUNCTION_LOG_PARAM(STRING, param.walStart);
        FUNCTION_LOG_PARAM(STRING, param.walStop);
    FUNCTION_LOG_END();

    MEM_CONTEXT_TEMP_BEGIN()
    {
        // Add the fields passed to the lock data. The lock data is cleared when no fields are passed.
        const LockWriteParam dataPrior = cmdLockDataState(param) == 0 ? (LockWriteParam){0} : cmdLockLocal.data;
        MemContext *const memContextPrior = cmdLockLocal.memContext;

        MEM_CONTEXT_BEGIN(memContextTop())
        {
            MEM_CONTEXT_NEW_BEGIN(CmdLock, .childQty = MEM_CONTEXT_QTY_MAX, .allocQty = MEM_CONTEXT_QTY_MAX)
            {
                cmdLockLocal.memContext = MEM_CONTEXT_NEW();
                cmdLockLocal.data = (LockWriteParam)
                {
                    .percentComplete = varDup(param.percentComplete != NULL ? param.percentComplete : dataPrior.percentComplete),
                    .sizeComplete = varDup(param.sizeComplete != NULL ? param.sizeComplete : dataPrior.sizeComplete),
                    .size = varDup(param.size != NULL ? param.size : dataPrior.size),
                    .walStart = strDup(param.walStart != NULL ? param.walStart : dataPrior.walStart),
                    .walStop = strDup(param.walStop != NULL ? param.walStop : dataPrior.walStop),
                };
            }
            MEM_CONTEXT_NEW_END();
        }
        MEM_CONTEXT_END();

        if (memContextPrior != NULL)
            memContextFree(memContextPrior);

        // Write lock data
        const String *const lockFileName = cmdLockFileName(
            cfgOptionStr(cfgOptStanza), cfgLockType(),
            cfgOptionGroupIdxToKey(cfgOptGrpRepo, cfgOptionGroupIdxDefault(cfgOptGrpRepo)));

        lockWrite(lockFileName, cmdLockLocal.data);

        // Write lock data to remotes that hold the lock
        if (cfgLockRemoteRequired())
        {
            const unsigned int state = cmdLockDataState(cmdLockLocal.data);
            const TimeMSec timeNow = timeMSec();

            // Write at once when the fields set have changed or the copy is complete. Else limit how often the write happens.
            if (state != cmdLockLocal.remoteState || timeNow - cmdLockLocal.remoteTime >= CMD_LOCK_REMOTE_WRITE_TIME)
            {
                protocolRemoteLockWrite(lockFileName, cmdLockLocal.data);

                cmdLockLocal.remoteState = state;
                cmdLockLocal.remoteTime = timeNow;
            }
        }
    }
    MEM_CONTEXT_TEMP_END();

    FUNCTION_LOG_RETURN_VOID();
}

/**********************************************************************************************************************************/
FN_EXTERN LockReadResult
cmdLockRead(const LockType lockType, const String *const stanza, const unsigned int repoIdx)
{
    FUNCTION_LOG_BEGIN(logLevelDebug);
        FUNCTION_LOG_PARAM(ENUM, lockType);
        FUNCTION_LOG_PARAM(STRING, stanza);
        FUNCTION_LOG_PARAM(UINT, repoIdx);
    FUNCTION_LOG_END();

    ASSERT(lockType == lockTypeBackup || lockType == lockTypeCheck || lockType == lockTypeRestore);
    ASSERT(stanza != NULL);

    FUNCTION_AUDIT_STRUCT();

    LockReadResult result = {0};

    MEM_CONTEXT_TEMP_BEGIN()
    {
        const String *const lockFileName = cmdLockFileName(stanza, lockType, cfgOptionGroupIdxToKey(cfgOptGrpRepo, repoIdx));

        MEM_CONTEXT_PRIOR_BEGIN()
        {
            result = lockReadP(lockFileName);
        }
        MEM_CONTEXT_PRIOR_END();
    }
    MEM_CONTEXT_TEMP_END();

    FUNCTION_LOG_RETURN_STRUCT(result);
}

/**********************************************************************************************************************************/
FN_EXTERN bool
cmdLockHeld(const LockType lockType, const String *const stanza, const unsigned int repoIdx)
{
    FUNCTION_LOG_BEGIN(logLevelDebug);
        FUNCTION_LOG_PARAM(ENUM, lockType);
        FUNCTION_LOG_PARAM(STRING, stanza);
        FUNCTION_LOG_PARAM(UINT, repoIdx);
    FUNCTION_LOG_END();

    bool result;

    MEM_CONTEXT_TEMP_BEGIN()
    {
        // A shared lock may be written by the processes that hold it at the same time. The lock is held when the file is locked
        // even if it cannot be read.
        const LockReadStatus status = cmdLockRead(lockType, stanza, repoIdx).status;

        result = status == lockReadStatusValid || status == lockReadStatusInvalid;
    }
    MEM_CONTEXT_TEMP_END();

    FUNCTION_LOG_RETURN(BOOL, result);
}

/**********************************************************************************************************************************/
FN_EXTERN bool
cmdLockRelease(const LockReleaseParam param)
{
    FUNCTION_LOG_BEGIN(logLevelTrace);
        FUNCTION_LOG_PARAM(BOOL, param.returnOnNoLock);
    FUNCTION_LOG_END();

    bool result = true;

    // Release lock(s)
    if (cmdLockLocal.held)
    {
        result = lockRelease(param);

        // Free lock data
        if (cmdLockLocal.memContext != NULL)
            memContextFree(cmdLockLocal.memContext);

        cmdLockLocal = (struct CmdLockLocal){0};
    }
    // Else error when requested
    else if (!param.returnOnNoLock)
        THROW(AssertError, "no lock is held by this process");

    FUNCTION_LOG_RETURN(BOOL, result);
}

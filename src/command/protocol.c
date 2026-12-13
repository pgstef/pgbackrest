/***********************************************************************************************************************************
Command Lock Protocol Handler
***********************************************************************************************************************************/
#include <build.h>

#include "command/protocol.h"
#include "common/debug.h"
#include "common/log.h"
#include "common/memContext.h"

/**********************************************************************************************************************************/
FN_EXTERN ProtocolServerResult *
cmdLockWriteProtocol(PackRead *const param)
{
    FUNCTION_LOG_BEGIN(logLevelDebug);
        FUNCTION_LOG_PARAM(PACK_READ, param);
    FUNCTION_LOG_END();

    ASSERT(param != NULL);

    ProtocolServerResult *const result = protocolServerResultNewP();

    MEM_CONTEXT_TEMP_BEGIN()
    {
        const String *const lockFileName = pckReadStrP(param);
        LockWriteParam data = {0};

        if (!pckReadNullP(param))
            data.percentComplete = varNewUInt(pckReadU32P(param));

        if (!pckReadNullP(param))
            data.sizeComplete = varNewUInt64(pckReadU64P(param));

        if (!pckReadNullP(param))
            data.size = varNewUInt64(pckReadU64P(param));

        // Lock data on a remote is informational so a write error is returned to the client instead of being thrown
        TRY_BEGIN()
        {
            lockWrite(lockFileName, data);
        }
        CATCH_ANY()
        {
            pckWriteStrP(protocolServerResultData(result), STR(errorMessage()));
        }
        TRY_END();
    }
    MEM_CONTEXT_TEMP_END();

    FUNCTION_LOG_RETURN(PROTOCOL_SERVER_RESULT, result);
}

/**********************************************************************************************************************************/
FN_EXTERN void
cmdLockWriteRemote(ProtocolClient *const client, const String *const lockFileName, const LockWriteParam param)
{
    FUNCTION_LOG_BEGIN(logLevelTrace);
        FUNCTION_LOG_PARAM(PROTOCOL_CLIENT, client);
        FUNCTION_LOG_PARAM(STRING, lockFileName);
        FUNCTION_LOG_PARAM(VARIANT, param.percentComplete);
        FUNCTION_LOG_PARAM(VARIANT, param.sizeComplete);
        FUNCTION_LOG_PARAM(VARIANT, param.size);
    FUNCTION_LOG_END();

    ASSERT(client != NULL);
    ASSERT(lockFileName != NULL);

    MEM_CONTEXT_TEMP_BEGIN()
    {
        PackWrite *const pack = protocolPackNew();

        pckWriteStrP(pack, lockFileName);

        if (param.percentComplete != NULL)
            pckWriteU32P(pack, varUInt(param.percentComplete), .defaultWrite = true);
        else
            pckWriteNullP(pack);

        if (param.sizeComplete != NULL)
            pckWriteU64P(pack, varUInt64(param.sizeComplete), .defaultWrite = true);
        else
            pckWriteNullP(pack);

        if (param.size != NULL)
            pckWriteU64P(pack, varUInt64(param.size), .defaultWrite = true);
        else
            pckWriteNullP(pack);

        // A response is only returned when the write failed on the remote
        PackRead *const error = protocolClientRequestP(client, PROTOCOL_COMMAND_LOCK_WRITE, .param = pack);

        if (error != NULL)
            LOG_WARN_FMT("unable to write lock data on remote: %s", strZ(pckReadStrP(error)));
    }
    MEM_CONTEXT_TEMP_END();

    FUNCTION_LOG_RETURN_VOID();
}

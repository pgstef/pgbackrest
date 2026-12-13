/***********************************************************************************************************************************
Command Lock Protocol Handler
***********************************************************************************************************************************/
#ifndef COMMAND_PROTOCOL_H
#define COMMAND_PROTOCOL_H

#include "common/lock.h"
#include "common/type/pack.h"
#include "protocol/client.h"
#include "protocol/server.h"

/***********************************************************************************************************************************
Functions
***********************************************************************************************************************************/
// Process lock write protocol requests
FN_EXTERN ProtocolServerResult *cmdLockWriteProtocol(PackRead *param);

// Write data to a lock file held by a remote process. A write error on the remote is logged as a warning.
FN_EXTERN void cmdLockWriteRemote(ProtocolClient *client, const String *lockFileName, LockWriteParam param);

/***********************************************************************************************************************************
Protocol commands for ProtocolServerHandler arrays passed to protocolServerProcess()
***********************************************************************************************************************************/
#define PROTOCOL_COMMAND_LOCK_WRITE                                 STRID5("lock-w", 0x2fb58dec0)

#define PROTOCOL_SERVER_HANDLER_LOCK_LIST                                                                                          \
    {.command = PROTOCOL_COMMAND_LOCK_WRITE, .process = cmdLockWriteProtocol},

#endif

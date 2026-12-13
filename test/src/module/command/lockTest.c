/***********************************************************************************************************************************
Test Command Lock Handler
***********************************************************************************************************************************/
#include "storage/posix/storage.h"

#include "harness/config.h"
#include "harness/fork.h"
#include "harness/lock.h"
#include "harness/storage.h"

/***********************************************************************************************************************************
Test Run
***********************************************************************************************************************************/
static void
testRun(void)
{
    FUNCTION_HARNESS_VOID();

    // Create default storage object for testing
    Storage *storageTest = storagePosixNewP(TEST_PATH_STR, .write = true);

    // *****************************************************************************************************************************
    if (testBegin("cmdLock*()"))
    {
        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("acquire backup command lock");

        StringList *argList = strLstNew();
        hrnCfgArgRawZ(argList, cfgOptStanza, "test");
        hrnCfgArgRawZ(argList, cfgOptPgPath, "/pg1");
        hrnCfgArgRawZ(argList, cfgOptLockPath, TEST_PATH);
        hrnCfgArgKeyRawZ(argList, cfgOptRepoRetentionFull, 1, "1");
        hrnCfgArgKeyRawZ(argList, cfgOptRepoRetentionFull, 2, "1");
        hrnCfgArgKeyRawZ(argList, cfgOptRepoPath, 2, "/repo2");
        hrnCfgArgRawZ(argList, cfgOptRepo, "1");
        HRN_CFG_LOAD(cfgCmdBackup, argList, .noStd = true);

        TEST_RESULT_VOID(cmdLockAcquireP(), "acquire backup lock");
        TEST_ERROR(cmdLockAcquireP(), AssertError, "lock is already held by this process");
        TEST_STORAGE_LIST(storageTest, NULL, "test-backup-1.lock\n", .comment = "check lock file");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("write backup data");

        TEST_RESULT_VOID(cmdLockWriteP(.walStart = STRDEF("000000010000000000000002")), "write wal start");
        TEST_RESULT_VOID(
            cmdLockWriteP(.percentComplete = VARUINT(5555), .sizeComplete = VARUINT64(1754824), .size = VARUINT64(3159000)),
            "write backup data");

        // The fields set did not change so the time not changing is what shows nothing was written to remotes
        const TimeMSec remoteTime = cmdLockLocal.remoteTime;

        TEST_RESULT_VOID(
            cmdLockWriteP(.percentComplete = VARUINT(5555), .sizeComplete = VARUINT64(1754824), .size = VARUINT64(3159000)),
            "write backup data");
        TEST_RESULT_UINT(cmdLockLocal.remoteTime, remoteTime, "remote time not updated");

        // Expire the remote time to show the write happens once enough time has passed
        cmdLockLocal.remoteTime = 0;

        TEST_RESULT_VOID(
            cmdLockWriteP(.percentComplete = VARUINT(5555), .sizeComplete = VARUINT64(1754824), .size = VARUINT64(3159000)),
            "write backup data");
        TEST_RESULT_INT_NE((int64_t)cmdLockLocal.remoteTime, 0, "remote time updated");

        // The state changes when the copy is complete so the write happens at once
        const unsigned int remoteState = cmdLockLocal.remoteState;

        TEST_RESULT_VOID(
            cmdLockWriteP(.percentComplete = VARUINT(10000), .sizeComplete = VARUINT64(3159000), .size = VARUINT64(3159000)),
            "write backup data");
        TEST_RESULT_BOOL(cmdLockLocal.remoteState != remoteState, true, "remote state updated");

        TEST_RESULT_VOID(cmdLockWriteP(.walStop = STRDEF("000000010000000000000003")), "write wal stop");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("read backup data");

        LockReadResult lockReadResult;
        TEST_ASSIGN(lockReadResult, cmdLockRead(lockTypeBackup, STRDEF("test"), 0), "read backup data");
        TEST_RESULT_UINT(lockReadResult.status, lockReadStatusValid, "check status");
        TEST_RESULT_UINT(varUInt(lockReadResult.data.percentComplete), 10000, "check percent complete");
        TEST_RESULT_UINT(varUInt64(lockReadResult.data.sizeComplete), 3159000, "check size complete");
        TEST_RESULT_UINT(varUInt64(lockReadResult.data.size), 3159000, "check size");
        TEST_RESULT_STR_Z(lockReadResult.data.walStart, "000000010000000000000002", "check wal start");
        TEST_RESULT_STR_Z(lockReadResult.data.walStop, "000000010000000000000003", "check wal stop");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("clear backup data");

        TEST_RESULT_VOID(cmdLockWriteP(), "clear backup data");

        TEST_ASSIGN(lockReadResult, cmdLockRead(lockTypeBackup, STRDEF("test"), 0), "read backup data");
        TEST_RESULT_UINT(lockReadResult.status, lockReadStatusValid, "check status");
        TEST_RESULT_PTR(lockReadResult.data.size, NULL, "check size is NULL");
        TEST_RESULT_STR(lockReadResult.data.walStart, NULL, "check wal start is NULL");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("lock release");

        TEST_RESULT_VOID(cmdLockReleaseP(), "release locks");
        TEST_STORAGE_LIST(storageTest, NULL, NULL, .comment = "check lock file does not exist");

        TEST_ERROR(cmdLockReleaseP(), AssertError, "no lock is held by this process");
        TEST_RESULT_VOID(cmdLockReleaseP(.returnOnNoLock = true), "ignore no lock held");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("write restore data");

        argList = strLstNew();
        hrnCfgArgRawZ(argList, cfgOptStanza, "test");
        hrnCfgArgRawZ(argList, cfgOptPgPath, "/pg1");
        hrnCfgArgRawZ(argList, cfgOptLockPath, TEST_PATH);
        hrnCfgArgRawZ(argList, cfgOptRepoPath, "/repo1");
        HRN_CFG_LOAD(cfgCmdRestore, argList, .noStd = true);

        TEST_RESULT_VOID(cmdLockAcquireP(), "acquire restore lock");
        TEST_RESULT_VOID(
            cmdLockWriteP(.percentComplete = VARUINT(5555), .sizeComplete = VARUINT64(1754824), .size = VARUINT64(3159000)),
            "write restore data");
        TEST_RESULT_UINT(cmdLockLocal.remoteTime, 0, "restore data not written to remotes");
        TEST_RESULT_UINT(varUInt64(cmdLockRead(lockTypeRestore, STRDEF("test"), 0).data.size), 3159000, "check size");
        TEST_RESULT_VOID(cmdLockReleaseP(), "release locks");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("acquire check command lock");

        argList = strLstNew();
        hrnCfgArgRawZ(argList, cfgOptStanza, "test");
        hrnCfgArgRawZ(argList, cfgOptPgPath, "/pg1");
        hrnCfgArgRawZ(argList, cfgOptLockPath, TEST_PATH);
        hrnCfgArgRawZ(argList, cfgOptRepoPath, "/repo1");
        HRN_CFG_LOAD(cfgCmdCheck, argList, .noStd = true);

        TEST_RESULT_BOOL(cmdLockHeld(lockTypeCheck, STRDEF("test"), 0), false, "check lock not held");
        TEST_RESULT_VOID(cmdLockAcquireP(), "acquire check lock");
        TEST_STORAGE_LIST(storageTest, NULL, "test-check-1.lock\n", .comment = "check lock file");
        TEST_RESULT_BOOL(cmdLockHeld(lockTypeCheck, STRDEF("test"), 0), true, "check lock held");

        // The lock is held when the lock file cannot be read
        HRN_SYSTEM("echo '' > " TEST_PATH "/test-check-1.lock");
        TEST_RESULT_BOOL(cmdLockHeld(lockTypeCheck, STRDEF("test"), 0), true, "check lock held");

        TEST_RESULT_VOID(cmdLockReleaseP(), "release locks");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("acquire stanza-create command lock");

        argList = strLstNew();
        hrnCfgArgRawZ(argList, cfgOptStanza, "test");
        hrnCfgArgRawZ(argList, cfgOptLockPath, TEST_PATH);
        hrnCfgArgRawZ(argList, cfgOptPgPath, "/pg1");
        hrnCfgArgKeyRawZ(argList, cfgOptRepoPath, 1, "/repo1");
        hrnCfgArgKeyRawZ(argList, cfgOptRepoPath, 2, "/repo2");
        HRN_CFG_LOAD(cfgCmdStanzaCreate, argList, .noStd = true);

        TEST_RESULT_VOID(cmdLockAcquireP(), "acquire stanza-create lock");
        TEST_STORAGE_LIST(
            storageTest, NULL,
            "test-archive-1.lock\ntest-archive-2.lock\ntest-backup-1.lock\ntest-backup-2.lock\ntest-restore-1.lock\n"
            "test-restore-2.lock\n",
            .comment = "check lock files");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("lock release");

        TEST_RESULT_VOID(cmdLockReleaseP(), "release locks");
        TEST_STORAGE_LIST(storageTest, NULL, NULL, .comment = "check lock file does not exist");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("own lock detection");

        argList = strLstNew();
        hrnCfgArgRawZ(argList, cfgOptStanza, "test");
        hrnCfgArgRawZ(argList, cfgOptPgPath, "/pg1");
        hrnCfgArgRawZ(argList, cfgOptLockPath, TEST_PATH);
        hrnCfgArgRawZ(argList, cfgOptRepoPath, TEST_PATH "/repo");
        HRN_CFG_LOAD(cfgCmdArchiveGet, argList, .noStd = true);

        TEST_RESULT_BOOL(cmdLockOwn(), false, "no lock is not our own");

        // A lock held by this process (same exec id) is our own
        TEST_RESULT_VOID(cmdLockAcquireP(), "acquire archive lock");
        TEST_RESULT_BOOL(cmdLockOwn(), true, "own lock is detected");
        TEST_RESULT_VOID(cmdLockReleaseP(), "release lock");

        // A lock held by a process with a different exec id is not our own
        HRN_FORK_BEGIN()
        {
            HRN_FORK_CHILD_BEGIN()
            {
                lockInit(cfgOptionStr(cfgOptLockPath), STRDEF("999-dededede"));
                TEST_RESULT_VOID(cmdLockAcquireP(.returnOnNoLock = true), "acquire lock in child");

                // Notify parent that lock has been acquired
                HRN_FORK_CHILD_NOTIFY_PUT();

                // Wait for parent to allow release lock
                HRN_FORK_CHILD_NOTIFY_GET();

                cmdLockReleaseP();
            }
            HRN_FORK_CHILD_END();

            HRN_FORK_PARENT_BEGIN()
            {
                // Wait for child to acquire lock
                HRN_FORK_PARENT_NOTIFY_GET(0);

                TEST_RESULT_BOOL(cmdLockOwn(), false, "lock from another exec id is not our own");

                // Notify child to release lock
                HRN_FORK_PARENT_NOTIFY_PUT(0);
            }
            HRN_FORK_PARENT_END();
        }
        HRN_FORK_END();

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("acquire backup:remote command lock");

        argList = strLstNew();
        hrnCfgArgRawZ(argList, cfgOptStanza, "test");
        hrnCfgArgRawZ(argList, cfgOptLockPath, TEST_PATH);
        hrnCfgArgRawZ(argList, cfgOptPgPath, "/pg1");
        hrnCfgArgRawZ(argList, cfgOptLock, "test-lock-99.lock");
        hrnCfgArgRawZ(argList, cfgOptLock, "other-lock.lock");
        HRN_CFG_LOAD(cfgCmdBackup, argList, .role = cfgCmdRoleRemote, .noStd = true);

        TEST_RESULT_VOID(cmdLockAcquireP(), "acquire backup:remote lock");
        TEST_STORAGE_LIST(storageTest, NULL, "other-lock.lock\ntest-lock-99.lock\n", .comment = "check lock files");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("lock release");

        TEST_RESULT_VOID(cmdLockReleaseP(), "release locks");
        TEST_STORAGE_LIST(storageTest, NULL, NULL, .comment = "check lock file does not exist");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("write lock data on remote");

        const String *const lockFileName = STRDEF("test-lock-99.lock");

        HRN_FORK_BEGIN()
        {
            HRN_FORK_CHILD_BEGIN()
            {
                TEST_RESULT_VOID(cmdLockAcquireP(), "acquire backup:remote lock");

                ProtocolServer *server = protocolServerNew(
                    STRDEF("test"), STRDEF("lock"), HRN_FORK_CHILD_READ(), HRN_FORK_CHILD_WRITE());

                static const ProtocolServerHandler commandHandler[] = {PROTOCOL_SERVER_HANDLER_LOCK_LIST};
                protocolServerProcess(server, NULL, LSTDEF(commandHandler));

                cmdLockReleaseP();
            }
            HRN_FORK_CHILD_END();

            HRN_FORK_PARENT_BEGIN()
            {
                ProtocolClient *client = protocolClientNew(
                    STRDEF("test"), STRDEF("lock"), HRN_FORK_PARENT_READ(0), HRN_FORK_PARENT_WRITE(0));

                TEST_RESULT_VOID(
                    cmdLockWriteRemote(
                        client, lockFileName,
                        (LockWriteParam){
                    .percentComplete = VARUINT(0), .sizeComplete = VARUINT64(0), .size = VARUINT64(3159000),
                    .walStart = STRDEF("000000010000000000000002"), .walStop = STRDEF("000000010000000000000003")
                }),
                    "write lock data");

                TEST_ASSIGN(lockReadResult, lockReadP(lockFileName), "read lock data");
                TEST_RESULT_UINT(lockReadResult.status, lockReadStatusValid, "check status");
                TEST_RESULT_UINT(varUInt(lockReadResult.data.percentComplete), 0, "check percent complete");
                TEST_RESULT_UINT(varUInt64(lockReadResult.data.sizeComplete), 0, "check size complete");
                TEST_RESULT_UINT(varUInt64(lockReadResult.data.size), 3159000, "check size");
                TEST_RESULT_STR_Z(lockReadResult.data.walStart, "000000010000000000000002", "check wal start");
                TEST_RESULT_STR_Z(lockReadResult.data.walStop, "000000010000000000000003", "check wal stop");

                TEST_RESULT_VOID(cmdLockWriteRemote(client, lockFileName, (LockWriteParam){0}), "clear lock data");

                TEST_ASSIGN(lockReadResult, lockReadP(lockFileName), "read lock data");
                TEST_RESULT_UINT(lockReadResult.status, lockReadStatusValid, "check status");
                TEST_RESULT_PTR(lockReadResult.data.percentComplete, NULL, "check percent complete is NULL");
                TEST_RESULT_PTR(lockReadResult.data.sizeComplete, NULL, "check size complete is NULL");
                TEST_RESULT_PTR(lockReadResult.data.size, NULL, "check size is NULL");
                TEST_RESULT_STR(lockReadResult.data.walStart, NULL, "check wal start is NULL");
                TEST_RESULT_STR(lockReadResult.data.walStop, NULL, "check wal stop is NULL");

                protocolClientFree(client);
            }
            HRN_FORK_PARENT_END();
        }
        HRN_FORK_END();

        TEST_STORAGE_LIST(storageTest, NULL, NULL, .comment = "check lock file does not exist");

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("write lock data on remote error");

        HRN_FORK_BEGIN()
        {
            HRN_FORK_CHILD_BEGIN()
            {
                TEST_RESULT_VOID(cmdLockAcquireP(), "acquire backup:remote lock");

                // Close the lock file so the write fails
                hrnLockFdClose(lockFileName);

                ProtocolServer *server = protocolServerNew(
                    STRDEF("test"), STRDEF("lock"), HRN_FORK_CHILD_READ(), HRN_FORK_CHILD_WRITE());

                static const ProtocolServerHandler commandHandler[] = {PROTOCOL_SERVER_HANDLER_LOCK_LIST};
                protocolServerProcess(server, NULL, LSTDEF(commandHandler));

                cmdLockReleaseP();
            }
            HRN_FORK_CHILD_END();

            HRN_FORK_PARENT_BEGIN()
            {
                ProtocolClient *client = protocolClientNew(
                    STRDEF("test"), STRDEF("lock"), HRN_FORK_PARENT_READ(0), HRN_FORK_PARENT_WRITE(0));

                TEST_RESULT_VOID(cmdLockWriteRemote(client, lockFileName, (LockWriteParam){0}), "write lock data");
                TEST_RESULT_LOG(
                    "P00   WARN: unable to write lock data on remote: unable to seek to 0 in file '" TEST_PATH "/test-lock-99.lock'"
                    ": [9] Bad file descriptor");

                protocolClientFree(client);
            }
            HRN_FORK_PARENT_END();
        }
        HRN_FORK_END();

        // -------------------------------------------------------------------------------------------------------------------------
        TEST_TITLE("write lock data on remote error with zero archive retention");

        hrnCfgArgKeyRawZ(argList, cfgOptRepoPath, 2, "/repo2");
        hrnCfgArgKeyRawZ(argList, cfgOptRepoRetentionArchive, 1, "1");
        hrnCfgArgKeyRawZ(argList, cfgOptRepoRetentionArchive, 2, "0");
        HRN_CFG_LOAD(cfgCmdBackup, argList, .role = cfgCmdRoleRemote, .noStd = true);

        HRN_FORK_BEGIN()
        {
            HRN_FORK_CHILD_BEGIN()
            {
                TEST_RESULT_VOID(cmdLockAcquireP(), "acquire backup:remote lock");

                // Close the lock file so the write fails
                hrnLockFdClose(lockFileName);

                ProtocolServer *server = protocolServerNew(
                    STRDEF("test"), STRDEF("lock"), HRN_FORK_CHILD_READ(), HRN_FORK_CHILD_WRITE());

                static const ProtocolServerHandler commandHandler[] = {PROTOCOL_SERVER_HANDLER_LOCK_LIST};
                protocolServerProcess(server, NULL, LSTDEF(commandHandler));

                cmdLockReleaseP();
            }
            HRN_FORK_CHILD_END();

            HRN_FORK_PARENT_BEGIN()
            {
                ProtocolClient *client = protocolClientNew(
                    STRDEF("test"), STRDEF("lock"), HRN_FORK_PARENT_READ(0), HRN_FORK_PARENT_WRITE(0));

                TEST_ERROR(
                    cmdLockWriteRemote(client, lockFileName, (LockWriteParam){0}), FileOpenError,
                    "raised from test: unable to seek to 0 in file '" TEST_PATH "/test-lock-99.lock': [9] Bad file descriptor");

                protocolClientFree(client);
            }
            HRN_FORK_PARENT_END();
        }
        HRN_FORK_END();
    }

    FUNCTION_HARNESS_RETURN_VOID();
}

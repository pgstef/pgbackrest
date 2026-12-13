/***********************************************************************************************************************************
Lock Test Harness
***********************************************************************************************************************************/
#ifndef TEST_HARNESS_LOCK_H
#define TEST_HARNESS_LOCK_H

#include "common/lock.h"

/***********************************************************************************************************************************
Functions
***********************************************************************************************************************************/
// Uninitialize lock module
FN_EXTERN void hrnLockUnInit(void);

// Close the file descriptor of a lock file so writes to the lock file fail
FN_EXTERN void hrnLockFdClose(const String *lockFileName);

#endif

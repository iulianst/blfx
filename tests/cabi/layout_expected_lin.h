/* The measured 64-bit layouts of the LIN object structures of the
 * binlog-compatible C header (LIN sections 3.1.4 to 3.20: the four common
 * event structures of sections 3.1.4 to 3.1.7 and the objects of sections
 * 3.2.1 to 3.20; docs/format-notes.md sections 12.4 and 17), written out by
 * hand from the reference interface's compiler measurements, the same on
 * 64-bit Windows and Linux, and on 32-bit Windows (no LIN structure holds a
 * pointer). Independent of the header and of blfx's internal
 * layout tables: a wrong number in either makes a test fail. The type column
 * is the exact type the reference interface's compilers gave each member, the
 * same on 64-bit Windows, Linux x86-64 and 32-bit Windows, as in
 * layout_expected_can_general.h: unsigned char, unsigned short, unsigned
 * int, int, double, uint64_t (unsigned long on Linux x86-64, unsigned long
 * long on Windows), unsigned char for bytes (arrays), and the named
 * structures. A member holding a common event structure has that
 * structure's typedef name as its type, and the structure has its own rows,
 * so each level of the chain (bus event, synch field event, message
 * descriptor, databyte timestamp event) is checked once, member by member.
 *
 * One BLFX_LAYOUT_STRUCT(struct, size, alignment, rows) per structure, its
 * rows one per member in declaration order:
 *   BLFX_LAYOUT_MEMBER(struct, member, offset, size, type)
 * The includer defines the macros; layout_test.c and layout_test.cpp check
 * every row, so every member of every structure here is also spelled by a C
 * and a C++ program. */

BLFX_LAYOUT_STRUCT(VBLLINBusEvent, 16, 8,
  BLFX_LAYOUT_MEMBER(VBLLINBusEvent, mSOF, 0, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLLINBusEvent, mEventBaudrate, 8, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINBusEvent, mChannel, 12, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINBusEvent, mReserved, 14, 2, unsigned char[2]))

BLFX_LAYOUT_STRUCT(VBLLINSynchFieldEvent, 32, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSynchFieldEvent, mLinBusEvent, 0, 16, VBLLINBusEvent)
  BLFX_LAYOUT_MEMBER(VBLLINSynchFieldEvent, mSynchBreakLength, 16, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLLINSynchFieldEvent, mSynchDelLength, 24, 8, uint64_t))

BLFX_LAYOUT_STRUCT(VBLLINMessageDescriptor, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINMessageDescriptor, mLinSynchFieldEvent, 0, 32, VBLLINSynchFieldEvent)
  BLFX_LAYOUT_MEMBER(VBLLINMessageDescriptor, mSupplierID, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINMessageDescriptor, mMessageID, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINMessageDescriptor, mNAD, 36, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessageDescriptor, mID, 37, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessageDescriptor, mDLC, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessageDescriptor, mChecksumModel, 39, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINDatabyteTimestampEvent, 112, 8,
  BLFX_LAYOUT_MEMBER(VBLLINDatabyteTimestampEvent, mLinMsgDescrEvent, 0, 40, VBLLINMessageDescriptor)
  BLFX_LAYOUT_MEMBER(VBLLINDatabyteTimestampEvent, mDatabyteTimestamps, 40, 72, uint64_t[9]))

BLFX_LAYOUT_STRUCT(VBLLINMessage, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mID, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mDLC, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mData, 36, 8, unsigned char[8])
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mFSMId, 44, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mFSMState, 45, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mHeaderTime, 46, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mFullTime, 47, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mCRC, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mDir, 50, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage, mReserved, 51, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINCRCError, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mID, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mDLC, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mData, 36, 8, unsigned char[8])
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mFSMId, 44, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mFSMState, 45, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mHeaderTime, 46, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mFullTime, 47, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mCRC, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mDir, 50, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError, mReserved, 51, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINReceiveError, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mID, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mDLC, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mFSMId, 36, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mFSMState, 37, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mHeaderTime, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mFullTime, 39, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mStateReason, 40, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mOffendingByte, 41, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mShortError, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError, mTimeoutDuringDlcDetection, 43, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINSendError, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSendError, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSendError, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINSendError, mID, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError, mDLC, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError, mFSMId, 36, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError, mFSMState, 37, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError, mHeaderTime, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError, mFullTime, 39, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINSyncError, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSyncError, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSyncError, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINSyncError, mDummy, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINSyncError, mTimeDiff, 36, 8, unsigned short[4]))

BLFX_LAYOUT_STRUCT(VBLLINWakeupEvent, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent, mSignal, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent, mExternal, 35, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINSpikeEvent, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSpikeEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSpikeEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINSpikeEvent, mWidth, 36, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLLINLongDomSignalEvent, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent, mLinBusEvent, 32, 16, VBLLINBusEvent)
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent, mType, 48, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent, mReserved, 49, 3, unsigned char[3]))

BLFX_LAYOUT_STRUCT(VBLLINStatisticEvent, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLLINStatisticEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINStatisticEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINStatisticEvent, mBusLoad, 40, 8, double)
  BLFX_LAYOUT_MEMBER(VBLLINStatisticEvent, mBurstsTotal, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINStatisticEvent, mBurstsOverrun, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINStatisticEvent, mFramesSent, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINStatisticEvent, mFramesReceived, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINStatisticEvent, mFramesUnanswered, 64, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLLINMessage2, 184, 8,
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mLinTimestampEvent, 32, 112, VBLLINDatabyteTimestampEvent)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mData, 144, 8, unsigned char[8])
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mCRC, 152, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mDir, 154, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mSimulated, 155, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mIsETF, 156, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mETFAssocIndex, 157, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mETFAssocETFId, 158, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mFSMId, 159, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mFSMState, 160, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mReserved, 161, 3, unsigned char[3])
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mRespBaudrate, 164, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mExactHeaderBaudrate, 168, 8, double)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mEarlyStopbitOffset, 176, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINMessage2, mEarlyStopbitOffsetResponse, 180, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLLINCRCError2, 184, 8,
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mLinTimestampEvent, 32, 112, VBLLINDatabyteTimestampEvent)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mData, 144, 8, unsigned char[8])
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mCRC, 152, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mDir, 154, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mFSMId, 155, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mFSMState, 156, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mSimulated, 157, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mReserved, 158, 2, unsigned char[2])
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mRespBaudrate, 160, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mReserved2, 164, 4, unsigned char[4])
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mExactHeaderBaudrate, 168, 8, double)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mEarlyStopbitOffset, 176, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINCRCError2, mEarlyStopbitOffsetResponse, 180, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLLINReceiveError2, 184, 8,
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mLinTimestampEvent, 32, 112, VBLLINDatabyteTimestampEvent)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mData, 144, 8, unsigned char[8])
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mFSMId, 152, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mFSMState, 153, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mStateReason, 154, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mOffendingByte, 155, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mShortError, 156, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mTimeoutDuringDlcDetection, 157, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mIsETF, 158, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mHasDatabytes, 159, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mRespBaudrate, 160, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mReserved, 164, 4, unsigned char[4])
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mExactHeaderBaudrate, 168, 8, double)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mEarlyStopbitOffset, 176, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINReceiveError2, mEarlyStopbitOffsetResponse, 180, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLLINSendError2, 104, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mLinMsgDescrEvent, 32, 40, VBLLINMessageDescriptor)
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mEOH, 72, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mIsETF, 80, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mFSMId, 81, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mFSMState, 82, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mReserved, 83, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mReserved2, 84, 4, unsigned char[4])
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mExactHeaderBaudrate, 88, 8, double)
  BLFX_LAYOUT_MEMBER(VBLLINSendError2, mEarlyStopbitOffset, 96, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLLINSyncError2, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSyncError2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSyncError2, mLinSynchFieldEvent, 32, 32, VBLLINSynchFieldEvent)
  BLFX_LAYOUT_MEMBER(VBLLINSyncError2, mTimeDiff, 64, 8, unsigned short[4]))

BLFX_LAYOUT_STRUCT(VBLLINWakeupEvent2, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent2, mLinBusEvent, 32, 16, VBLLINBusEvent)
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent2, mLengthInfo, 48, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent2, mSignal, 49, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent2, mExternal, 50, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINWakeupEvent2, mReserved, 51, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINSpikeEvent2, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSpikeEvent2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSpikeEvent2, mLinBusEvent, 32, 16, VBLLINBusEvent)
  BLFX_LAYOUT_MEMBER(VBLLINSpikeEvent2, mWidth, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINSpikeEvent2, mInternal, 52, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSpikeEvent2, mReserved, 53, 3, unsigned char[3]))

BLFX_LAYOUT_STRUCT(VBLLINLongDomSignalEvent2, 64, 8,
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent2, mLinBusEvent, 32, 16, VBLLINBusEvent)
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent2, mType, 48, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent2, mReserved, 49, 7, unsigned char[7])
  BLFX_LAYOUT_MEMBER(VBLLINLongDomSignalEvent2, mLength, 56, 8, uint64_t))

BLFX_LAYOUT_STRUCT(VBLLINDLCInfo, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINDLCInfo, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINDLCInfo, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINDLCInfo, mID, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINDLCInfo, mDLC, 35, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINChecksumInfo, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINChecksumInfo, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINChecksumInfo, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINChecksumInfo, mID, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINChecksumInfo, mChecksumModel, 35, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINSlaveTimeout, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSlaveTimeout, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSlaveTimeout, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINSlaveTimeout, mSlaveID, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSlaveTimeout, mStateID, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSlaveTimeout, mFollowStateID, 36, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLLINSchedulerModeChange, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSchedulerModeChange, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSchedulerModeChange, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINSchedulerModeChange, mOldMode, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSchedulerModeChange, mNewMode, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSchedulerModeChange, mOldSlot, 36, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSchedulerModeChange, mNewSlot, 37, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSchedulerModeChange, mFirstEventAfterWakeUp, 38, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINBaudrateEvent, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINBaudrateEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINBaudrateEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINBaudrateEvent, mDummy, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINBaudrateEvent, mBaudrate, 36, 4, int))

BLFX_LAYOUT_STRUCT(VBLLINSleepModeEvent, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLLINSleepModeEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINSleepModeEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINSleepModeEvent, mReason, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINSleepModeEvent, mFlags, 35, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLLINUnexpectedWakeup, 64, 8,
  BLFX_LAYOUT_MEMBER(VBLLINUnexpectedWakeup, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINUnexpectedWakeup, mLinBusEvent, 32, 16, VBLLINBusEvent)
  BLFX_LAYOUT_MEMBER(VBLLINUnexpectedWakeup, mWidth, 48, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLLINUnexpectedWakeup, mSignal, 56, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINUnexpectedWakeup, mReserved, 57, 7, unsigned char[7]))

BLFX_LAYOUT_STRUCT(VBLLINShortOrSlowResponse, 160, 8,
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse, mLinTimestampEvent, 32, 112, VBLLINDatabyteTimestampEvent)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse, mNumberOfRespBytes, 144, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse, mRespBytes, 148, 9, unsigned char[9])
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse, mSlowResponse, 157, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse, mInterruptedByBreak, 158, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse, mReserved, 159, 1, unsigned char[1]))

BLFX_LAYOUT_STRUCT(VBLLINDisturbanceEvent, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mID, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mDisturbingFrameID, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mDisturbanceType, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mByteIndex, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mBitIndex, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mBitOffsetInSixteenthBits, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINDisturbanceEvent, mDisturbanceLengthInSixteenthBits, 52, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLLINShortOrSlowResponse2, 176, 8,
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mLinTimestampEvent, 32, 112, VBLLINDatabyteTimestampEvent)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mNumberOfRespBytes, 144, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mRespBytes, 148, 9, unsigned char[9])
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mSlowResponse, 157, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mInterruptedByBreak, 158, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mReserved, 159, 1, unsigned char[1])
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mExactHeaderBaudrate, 160, 8, double)
  BLFX_LAYOUT_MEMBER(VBLLINShortOrSlowResponse2, mEarlyStopbitOffset, 168, 4, unsigned int))

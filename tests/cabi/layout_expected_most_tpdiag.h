/* The measured 64-bit layouts of the MOST and TPDiag object structures of
 * the binlog-compatible C header (MOST sections 3.2 to 3.28, TPDiag section
 * 3.1; the MOST packet, type 32, has no member table:
 * docs/format-notes.md sections 12.5, 12.6, 12.7 and 17), written out by
 * hand from the reference interface's compiler measurements, the same on
 * 64-bit Windows and Linux; a number the 32-bit Windows layout differs in
 * is written BLFX_LAYOUT_W32(64-bit, 32-bit Windows) (docs/format-notes.md
 * section 20). Independent of the header and of blfx's internal
 * layout tables: a wrong number in either makes a test fail. The type column
 * is the exact type the reference interface's compilers gave each member, the
 * same on 64-bit Windows, Linux x86-64 and 32-bit Windows, as in
 * layout_expected_can_general.h: unsigned char, unsigned short, unsigned
 * int, short, int, uint64_t (unsigned long on Linux x86-64, unsigned long
 * long on Windows), unsigned char for bytes (arrays and pointers), char* for
 * the 8-bit text of type 119, and the two object headers. The mDummy members
 * are the reserved members the document does not list.
 *
 * One BLFX_LAYOUT_STRUCT(struct, size, alignment, rows) per structure, its
 * rows one per member in declaration order:
 *   BLFX_LAYOUT_MEMBER(struct, member, offset, size, type)
 * The includer defines the macros; layout_test.c and layout_test.cpp check
 * every row, so every member of every structure here is also spelled by a C
 * and a C++ program. */

/* MOST */

BLFX_LAYOUT_STRUCT(VBLMOSTSpy, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mDir, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mDummy1, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mSourceAdr, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mDestAdr, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mMsg, 44, 17, unsigned char[17])
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mDummy2, 61, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mRTyp, 62, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mRTypAdr, 64, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mState, 65, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mDummy3, 66, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mAckNack, 67, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTSpy, mCRC, 68, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLMOSTCtrl, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mDir, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mDummy1, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mSourceAdr, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mDestAdr, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mMsg, 44, 17, unsigned char[17])
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mDummy2, 61, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mRTyp, 62, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mRTypAdr, 64, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mState, 65, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mDummy3H, 66, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTCtrl, mAckNack, 67, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLMOSTLightLock, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTLightLock, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLMOSTLightLock, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTLightLock, mState, 34, 2, short))

BLFX_LAYOUT_STRUCT(VBLMOSTStatistic, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatistic, mPktCnt, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatistic, mFrmCnt, 36, 4, int)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatistic, mLightCnt, 40, 4, int)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatistic, mBufferLevel, 44, 4, int))

BLFX_LAYOUT_STRUCT(VBLMOSTPkt, BLFX_LAYOUT_W32(72, 64), 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mDir, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mDummy1, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mSourceAdr, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mDestAdr, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mArbitration, 44, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mTimeRes, 45, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mQuadsToFollow, 46, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mCRC, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mPriority, 50, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mTransferType, 51, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mState, 52, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mPktDataLength, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt, mPktData, BLFX_LAYOUT_W32(64, 60), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOSTPkt2, BLFX_LAYOUT_W32(80, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mDir, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mDummy1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mSourceAdr, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mDestAdr, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mArbitration, 52, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mTimeRes, 53, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mQuadsToFollow, 54, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mCRC, 56, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mPriority, 58, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mTransferType, 59, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mState, 60, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mPktDataLength, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTPkt2, mPktData, BLFX_LAYOUT_W32(72, 68), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOSTHWMode, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTHWMode, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTHWMode, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTHWMode, mDummy1, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTHWMode, mHWMode, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTHWMode, mHWModeMask, 46, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLMOSTReg, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mSubType, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mDummy1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mHandle, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mOffset, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mChip, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mRegDataLen, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTReg, mRegData, 56, 16, unsigned char[16]))

BLFX_LAYOUT_STRUCT(VBLMOSTGenReg, 64, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mSubType, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mDummy1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mHandle, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mRegId, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mDummy2, 50, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mDummy3, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTGenReg, mRegValue, 56, 8, uint64_t))

BLFX_LAYOUT_STRUCT(VBLMOSTNetState, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTNetState, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTNetState, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTNetState, mStateNew, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTNetState, mStateOld, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTNetState, mDummy1, 46, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLMOSTDataLost, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTDataLost, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTDataLost, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTDataLost, mDummy1, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTDataLost, mInfo, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTDataLost, mLostMsgsCtrl, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTDataLost, mLostMsgsAsync, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTDataLost, mLastGoodTimeStampNS, 56, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLMOSTDataLost, mNextGoodTimeStampNS, 64, 8, uint64_t))

BLFX_LAYOUT_STRUCT(VBLMOSTTrigger, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTTrigger, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTTrigger, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTTrigger, mDummy1, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTTrigger, mMode, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTTrigger, mHW, 46, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTTrigger, mPreviousTriggerValue, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTTrigger, mCurrentTriggerValue, 52, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLMOSTStatisticEx, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTStatisticEx, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatisticEx, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatisticEx, mDummy1, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatisticEx, mCodingErrors, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTStatisticEx, mFrameCounter, 48, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLMOSTTxLight, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTTxLight, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTTxLight, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTTxLight, mState, 42, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLMOSTAllocTab, BLFX_LAYOUT_W32(56, 48), 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTAllocTab, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTAllocTab, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTAllocTab, mLength, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTAllocTab, mTableData, BLFX_LAYOUT_W32(48, 44), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOSTStress, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTStress, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTStress, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTStress, mState, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTStress, mMode, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTStress, mDummy1, 46, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLMOST150Message, BLFX_LAYOUT_W32(80, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mDir, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mDummy1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mSourceAdr, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mDestAdr, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mTransferType, 52, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mState, 53, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mAckNack, 54, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mDummy2, 55, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mCRC, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mPAck, 60, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mCAck, 61, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mPriority, 62, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mPIndex, 63, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mMsgLen, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150Message, mMsg, BLFX_LAYOUT_W32(72, 68), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOST150Pkt, BLFX_LAYOUT_W32(80, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mDir, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mDummy1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mSourceAdr, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mDestAdr, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mTransferType, 52, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mState, 53, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mAckNack, 54, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mDummy2, 55, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mCRC, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mPAck, 60, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mCAck, 61, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mPriority, 62, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mPIndex, 63, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mPktDataLength, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150Pkt, mPktData, BLFX_LAYOUT_W32(72, 68), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOSTEthernetPkt, 88, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mDir, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mDummy1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mSourceMacAdr, 48, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mDestMacAdr, 56, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mTransferType, 64, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mState, 65, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mAckNack, 66, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mDummy2, 67, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mCRC, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mPAck, 72, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mCAck, 73, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mDummy3, 74, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mPktDataLength, 76, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPkt, mPktData, 80, BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOST150MessageFragment, BLFX_LAYOUT_W32(88, 80), 8,
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mDummy1, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mAckNack, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mValidMask, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mSourceAdr, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mDestAdr, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mPAck, 56, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mCAck, 57, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mPriority, 58, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mPIndex, 59, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mCRC, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mDataLen, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mDataLenAnnounced, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mFirstDataLen, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150MessageFragment, mFirstData, BLFX_LAYOUT_W32(80, 76), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOST150PktFragment, BLFX_LAYOUT_W32(88, 80), 8,
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mDummy1, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mAckNack, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mValidMask, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mSourceAdr, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mDestAdr, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mPAck, 56, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mCAck, 57, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mPriority, 58, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mPIndex, 59, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mCRC, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mDataLen, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mDataLenAnnounced, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mFirstDataLen, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST150PktFragment, mFirstData, BLFX_LAYOUT_W32(80, 76), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOSTEthernetPktFragment, BLFX_LAYOUT_W32(96, 88), 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mDummy1, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mAckNack, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mValidMask, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mSourceMacAdr, 48, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mDestMacAdr, 56, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mPAck, 64, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mCAck, 65, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mDummy2, 66, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mCRC, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mDataLen, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mDataLenAnnounced, 76, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mFirstDataLen, 80, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTEthernetPktFragment, mFirstData, BLFX_LAYOUT_W32(88, 84), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOSTSystemEvent, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTSystemEvent, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTSystemEvent, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTSystemEvent, mId, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTSystemEvent, mValue, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOSTSystemEvent, mValueOld, 48, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLMOST150AllocTab, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLMOST150AllocTab, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOST150AllocTab, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST150AllocTab, mEventModeFlags, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST150AllocTab, mFreeBytes, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST150AllocTab, mLength, 46, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST150AllocTab, mTableData, 48, BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOST50Message, BLFX_LAYOUT_W32(80, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mDir, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mDummy1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mSourceAdr, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mDestAdr, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mTransferType, 52, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mState, 53, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mAckNack, 54, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mDummy2, 55, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mCRC, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mDummy3, 60, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mDummy4, 61, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mPriority, 62, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mDummy5, 63, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mMsgLen, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST50Message, mMsg, BLFX_LAYOUT_W32(72, 68), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOST50Pkt, BLFX_LAYOUT_W32(80, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mDir, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mDummy1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mSourceAdr, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mDestAdr, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mTransferType, 52, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mState, 53, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mAckNack, 54, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mDummy2, 55, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mCRC, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mDummy3, 60, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mDummy4, 61, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mPriority, 62, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mDummy5, 63, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mPktDataLength, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLMOST50Pkt, mPktData, BLFX_LAYOUT_W32(72, 68), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLMOSTEcl, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLMOSTEcl, mHeader, 0, 40, VBLObjectHeader2)
  BLFX_LAYOUT_MEMBER(VBLMOSTEcl, mChannel, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTEcl, mMode, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTEcl, mEclState, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMOSTEcl, mDummy2, 46, 2, unsigned short))

/* TPDiag */

BLFX_LAYOUT_STRUCT(VBLDiagRequestInterpretation, BLFX_LAYOUT_W32(80, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mDiagDescriptionHandle, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mDiagVariantHandle, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mDiagServiceHandle, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mEcuQualifierLength, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mVariantQualifierLength, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mServiceQualifierLength, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mEcuQualifier, 56, BLFX_LAYOUT_W32(8, 4), char*)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mVariantQualifier, BLFX_LAYOUT_W32(64, 60), BLFX_LAYOUT_W32(8, 4), char*)
  BLFX_LAYOUT_MEMBER(VBLDiagRequestInterpretation, mServiceQualifier, BLFX_LAYOUT_W32(72, 64), BLFX_LAYOUT_W32(8, 4), char*))

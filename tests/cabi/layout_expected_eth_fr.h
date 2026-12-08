/* The measured 64-bit layouts of the Ethernet and FlexRay object structures
 * of the binlog-compatible C header (Ethernet sections 3.1 to 3.13, FlexRay
 * sections 3.4 to 3.11; the obsolete FlexRay types 29, 30 and 45 have no
 * member table: docs/format-notes.md sections 12.2, 12.3, 12.7 and 17),
 * written out by hand from the reference interface's compiler measurements,
 * the same on 64-bit Windows and Linux; a number the 32-bit Windows layout
 * differs in is written BLFX_LAYOUT_W32(64-bit, 32-bit Windows)
 * (docs/format-notes.md section 20). Independent of the header and of
 * blfx's internal layout tables: a wrong number in either makes a test fail.
 * The type column is the exact type the reference interface's compilers gave
 * each member, the same on 64-bit Windows, Linux x86-64 and 32-bit Windows,
 * as in layout_expected_can_general.h: unsigned char, unsigned short,
 * unsigned int, short, uint64_t (unsigned long on Linux x86-64, unsigned long
 * long on Windows), unsigned char for bytes (arrays and pointers), and the
 * named structures.
 *
 * One BLFX_LAYOUT_STRUCT(struct, size, alignment, rows) per structure, its
 * rows one per member in declaration order:
 *   BLFX_LAYOUT_MEMBER(struct, member, offset, size, type)
 * and one BLFX_LAYOUT_SAME_TYPE(name, struct) per typedef name that names
 * another structure's type itself (types 121 and 123 use the structures of
 * 120 and 122). The includer defines the macros; layout_test.c and
 * layout_test.cpp check every row, so every member of every structure here
 * is also spelled by a C and a C++ program. */

/* Ethernet. The 2026 edition's objects (sections 3.10 to 3.13): sizes,
 * alignments, offsets and widths measured on the 2026 reference interface;
 * their member types are blfx's, chosen from the measured widths, not
 * probed. */

BLFX_LAYOUT_STRUCT(VBLEthernetFrame, 64, 8,
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mSourceAddress, 32, 6, unsigned char[6])
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mChannel, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mDestinationAddress, 40, 6, unsigned char[6])
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mDir, 46, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mType, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mTPID, 50, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mTCI, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mPayLoadLength, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrame, mPayLoad, 56, BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLEthernetStatus, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mLinkStatus, 36, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mEthernetPhy, 37, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mDuplex, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mMdi, 39, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mConnector, 40, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mClockMode, 41, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mPairs, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mHardwareChannel, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mBitrate, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatus, mLinkUpDuration, 48, 8, uint64_t))

BLFX_LAYOUT_STRUCT(VBLEthernetPhyState, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLEthernetPhyState, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEthernetPhyState, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetPhyState, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetPhyState, mPhyState, 36, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetPhyState, mPhyEvent, 37, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLEthernetPhyState, mHardwareChannel, 38, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLEthernetStatistic, 104, 8,
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mRcvOk_HW, 40, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mXmitOk_HW, 48, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mRcvError_HW, 56, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mXmitError_HW, 64, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mRcvBytes_HW, 72, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mXmitBytes_HW, 80, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mRcvNoBuffer_HW, 88, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mSQI, 96, 2, short)
  BLFX_LAYOUT_MEMBER(VBLEthernetStatistic, mHardwareChannel, 98, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLMacsecStatus, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLMacsecStatus, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLMacsecStatus, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMacsecStatus, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMacsecStatus, mLinkStatus, 36, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMacsecStatus, mAddr, 37, 6, unsigned char[6])
  BLFX_LAYOUT_MEMBER(VBLMacsecStatus, mPort, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLMacsecStatus, mAN, 46, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLMacsecStatus, mHardwareChannel, 47, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBL10BaseT1SStatus, 40, 8,
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatus, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatus, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatus, mStatusField, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatus, mHardwareChannel, 36, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBL10BaseT1SStatistic, 48, 8,
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatistic, mRemoteJabberCount, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatistic, mCorruptedTransmitCount, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SStatistic, mHardwareChannel, 44, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBL10BaseT1SCycleStatistic, 72, 8,
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mCycleCounter, 40, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mObservedEmptyCycles, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mObservedCycles, 50, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mCurrShortestCycleTime, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mCurrLongestCycleTime, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mFlags, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBL10BaseT1SCycleStatistic, mHardwareChannel, 64, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLEthernetRxError, BLFX_LAYOUT_W32(64, 56), 8,
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mStructLength, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mChannel, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mDir, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mHardwareChannel, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mFcs, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mFrameDataLength, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mReserved2, 46, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mError, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetRxError, mFrameData, BLFX_LAYOUT_W32(56, 52), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLEthernetFrameEx, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mStructLength, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mChannel, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mHardwareChannel, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mFrameDuration, 40, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mFrameChecksum, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mDir, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mFrameLength, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mFrameHandle, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mReserved, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetFrameEx, mFrameData, 64, BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_SAME_TYPE(VBLEthernetFrameForwarded, VBLEthernetFrameEx)

BLFX_LAYOUT_STRUCT(VBLEthernetErrorEx, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mStructLength, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mChannel, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mHardwareChannel, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mFrameDuration, 40, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mFrameChecksum, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mDir, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mFrameLength, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mFrameHandle, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mError, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEthernetErrorEx, mFrameData, 64, BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_SAME_TYPE(VBLEthernetErrorForwarded, VBLEthernetErrorEx)

/* FlexRay */

BLFX_LAYOUT_STRUCT(VBLFLEXRAYData, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mMUX, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mLen, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mMessageID, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mCRC, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mDir, 40, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mDummy1, 41, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mDummy2, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYData, mDataBytes, 44, 12, unsigned char[12]))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYSync, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mMUX, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mLen, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mMessageID, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mCRC, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mDir, 40, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mDummy1, 41, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mDummy2, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mDataBytes, 44, 11, unsigned char[11])
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYSync, mCycle, 55, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYStatusEvent, 80, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYStatusEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYStatusEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYStatusEvent, mVersion, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYStatusEvent, mStatusType, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYStatusEvent, mInfoMask1, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYStatusEvent, mInfoMask2, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYStatusEvent, mInfoMask3, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYStatusEvent, mReserved, 44, 32, unsigned short[16]))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYV6StartCycleEvent, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mDir, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mLowTime, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mFPGATick, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mFPGATickOverflow, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mClientIndex, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mClusterTime, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mDataBytes, 52, 2, unsigned char[2])
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6StartCycleEvent, mReserved, 54, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYV6Message, 128, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mDir, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mLowTime, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mFPGATick, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mFPGATickOverflow, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mClientIndex, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mClusterTime, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mFrameId, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mHeaderCRC, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mFrameState, 56, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mLength, 58, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mCycle, 59, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mHeaderBitMask, 60, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mReserved1, 61, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mReserved2, 62, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYV6Message, mDataBytes, 64, 64, unsigned char[64]))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYVFrReceiveMsg, 336, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mVersion, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mChannelMask, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mDir, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mClientIndex, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mClusterNo, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mFrameId, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mHeaderCRC1, 50, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mHeaderCRC2, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mByteCount, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mDataCount, 56, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mCycle, 58, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mTag, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mData, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mFrameFlags, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mAppParameter, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsg, mDataBytes, 76, 254, unsigned char[254]))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYVFrReceiveMsgEx, 376, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mVersion, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mChannelMask, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mDir, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mClientIndex, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mClusterNo, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mFrameId, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mHeaderCRC1, 50, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mHeaderCRC2, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mByteCount, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mDataCount, 56, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mCycle, 58, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mTag, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mData, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mFrameFlags, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mAppParameter, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mFrameCRC, 76, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mFrameLengthNS, 80, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mFrameId1, 84, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mPDUOffset, 86, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mBlfLogMask, 88, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mReservedW, 90, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mReserved, 92, 24, unsigned int[6])
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrReceiveMsgEx, mDataBytes, 116, 254, unsigned char[254]))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYVFrStartCycle, 96, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mVersion, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mChannelMask, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mDir, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mCycle, 39, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mClientIndex, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mClusterNo, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mNmSize, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mDataBytes, 50, 12, unsigned char[12])
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mTag, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mData, 68, 20, unsigned int[5])
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStartCycle, mReserved, 88, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYVFrStatus, 104, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mVersion, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mChannelMask, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mCycle, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mClientIndex, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mClusterNo, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mWus, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mCcSyncState, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mTag, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mData, 60, 8, unsigned int[2])
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrStatus, mReserved, 68, 32, unsigned short[16]))

BLFX_LAYOUT_STRUCT(VBLFLEXRAYVFrError, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mVersion, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mChannelMask, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mCycle, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mClientIndex, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mClusterNo, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mTag, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mData, 52, 16, unsigned int[4])
  BLFX_LAYOUT_MEMBER(VBLFLEXRAYVFrError, mReserved, 68, 2, unsigned short))

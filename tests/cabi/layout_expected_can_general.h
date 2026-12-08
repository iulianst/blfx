/* The measured 64-bit layouts of the CAN and general object structures of
 * the binlog-compatible C header (CAN_and_General sections 3.2 to 3.37, and
 * type 100, which no document describes; docs/format-notes.md sections 12.7
 * and 17), written out by hand from the reference interface's compiler
 * measurements, the same on 64-bit Windows and Linux; where a pointer
 * makes the 32-bit Windows layout differ, the number is written
 * BLFX_LAYOUT_W32(64-bit, 32-bit Windows) (docs/format-notes.md section
 * 20). Independent of the
 * header and of blfx's internal layout tables: a wrong number in either
 * makes a test fail. The sizes, alignments, offsets and member types are
 * measured. The type column is the exact type the reference interface's
 * compilers gave each member, the same on 64-bit Windows, Linux x86-64 and
 * 32-bit Windows: unsigned char, unsigned short and unsigned int (never
 * unsigned long, so never a Windows DWORD), short, int, double, plain char
 * for text (char arrays and char*), unsigned char for bytes (arrays and
 * pointers), wchar_t*, and the named structures. The 64-bit members are
 * uint64_t, which is unsigned long on Linux x86-64 and unsigned long long
 * on Windows.
 *
 * One BLFX_LAYOUT_STRUCT(struct, size, alignment, rows) per structure, its
 * rows one per member in declaration order:
 *   BLFX_LAYOUT_MEMBER(struct, member, offset, size, type)
 *   BLFX_LAYOUT_NESTED(struct, member, offset, size)  (a member of a
 *                                                       structure type the
 *                                                       header declares
 *                                                       without a tag)
 * Members of such a nested member are rows of their own, with the dotted
 * path and the offset from the start of the outer structure. The includer
 * defines the three macros; layout_test.c and layout_test.cpp check every
 * row, so every member of every structure here is also spelled by a C and a
 * C++ program. */

BLFX_LAYOUT_STRUCT(VBLCANFDExtFrameData, 8, 4,
  BLFX_LAYOUT_MEMBER(VBLCANFDExtFrameData, mBTRExtArb, 0, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDExtFrameData, mBTRExtData, 4, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLCANMessage, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLCANMessage, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANMessage, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANMessage, mFlags, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANMessage, mDLC, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANMessage, mID, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANMessage, mData, 40, 8, unsigned char[8]))

BLFX_LAYOUT_STRUCT(VBLCANMessage2, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mFlags, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mDLC, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mID, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mData, 40, 8, unsigned char[8])
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mFrameLength, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mBitCount, 52, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mReserved1, 53, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANMessage2, mReserved2, 54, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLCANFDMessage, 120, 8,
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mFlags, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mDLC, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mID, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mFrameLength, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mArbBitCount, 44, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mCANFDFlags, 45, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mValidDataBytes, 46, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mReserved1, 47, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mReserved2, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage, mData, 52, 64, unsigned char[64]))

BLFX_LAYOUT_STRUCT(VBLCANFDMessage64, 144, 8,
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mChannel, 32, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mDLC, 33, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mValidDataBytes, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mTxCount, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mID, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mFrameLength, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mFlags, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mBtrCfgArb, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mBtrCfgData, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mTimeOffsetBrsNs, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mTimeOffsetCrcDelNs, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mBitCount, 64, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mDir, 66, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mExtDataOffset, 67, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mCRC, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mData, 72, 64, unsigned char[64])
  BLFX_LAYOUT_MEMBER(VBLCANFDMessage64, mExtFrameData, 136, 8, VBLCANFDExtFrameData))

BLFX_LAYOUT_STRUCT(VBLCANErrorFrame, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrame, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrame, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrame, mLength, 34, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLCANErrorFrameExt, 64, 8,
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mLength, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mFlags, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mECC, 40, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mPosition, 41, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mDLC, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mReserved1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mFrameLengthInNS, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mID, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mFlagsExt, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mReserved2, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANErrorFrameExt, mData, 56, 8, unsigned char[8]))

BLFX_LAYOUT_STRUCT(VBLCANFDErrorFrame64, 152, 8,
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mChannel, 32, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mDLC, 33, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mValidDataBytes, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mECC, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mFlags, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mErrorCodeExt, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mExtFlags, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mExtDataOffset, 42, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, reserved1, 43, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mID, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mFrameLength, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mBtrCfgArb, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mBtrCfgData, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mTimeOffsetBrsNs, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mTimeOffsetCrcDelNs, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mCRC, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mErrorPosition, 72, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mReserved2, 74, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mData, 76, 64, unsigned char[64])
  BLFX_LAYOUT_MEMBER(VBLCANFDErrorFrame64, mExtFrameData, 140, 8, VBLCANFDExtFrameData))

BLFX_LAYOUT_STRUCT(VBLCANOverloadFrame, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLCANOverloadFrame, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANOverloadFrame, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANOverloadFrame, mDummy, 34, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLCANDriverStatistic, 64, 8,
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mBusLoad, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mStandardDataFrames, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mExtendedDataFrames, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mStandardRemoteFrames, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mExtendedRemoteFrames, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mErrorFrames, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANDriverStatistic, mOverloadFrames, 56, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLCANDriverError, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLCANDriverError, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANDriverError, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANDriverError, mTXErrors, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANDriverError, mRXErrors, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANDriverError, mErrorCode, 36, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLCANDriverErrorExt, 64, 8,
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mTXErrors, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mRXErrors, 35, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mErrorCode, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mFlags, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mState, 44, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mReserved1, 45, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mReserved2, 46, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANDriverErrorExt, mReserved3, 48, 16, unsigned int[4]))

BLFX_LAYOUT_STRUCT(VBLCANDriverHwSync, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLCANDriverHwSync, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANDriverHwSync, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANDriverHwSync, mFlags, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANDriverHwSync, mDummy, 35, 1, unsigned char))

BLFX_LAYOUT_STRUCT(VBLCANSettingsChanged, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLCANSettingsChanged, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLCANSettingsChanged, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANSettingsChanged, mChangedType, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANSettingsChanged, mBitTimings, 36, 8, VBLCANFDExtFrameData))

BLFX_LAYOUT_STRUCT(VBLEnvironmentVariable, BLFX_LAYOUT_W32(56, 48), 8,
  BLFX_LAYOUT_MEMBER(VBLEnvironmentVariable, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEnvironmentVariable, mNameLength, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEnvironmentVariable, mDataLength, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEnvironmentVariable, mName, 40, BLFX_LAYOUT_W32(8, 4), char*)
  BLFX_LAYOUT_MEMBER(VBLEnvironmentVariable, mData, BLFX_LAYOUT_W32(48, 44), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLSystemVariable, BLFX_LAYOUT_W32(72, 64), 8,
  BLFX_LAYOUT_MEMBER(VBLSystemVariable, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLSystemVariable, mType, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLSystemVariable, mRepresentation, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLSystemVariable, mReserved, 40, 8, unsigned int[2])
  BLFX_LAYOUT_MEMBER(VBLSystemVariable, mNameLength, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLSystemVariable, mDataLength, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLSystemVariable, mName, 56, BLFX_LAYOUT_W32(8, 4), char*)
  BLFX_LAYOUT_MEMBER(VBLSystemVariable, mData, BLFX_LAYOUT_W32(64, 60), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLGPSEvent, 80, 8,
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mFlags, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mChannel, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mReserved, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mLatitude, 40, 8, double)
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mLongitude, 48, 8, double)
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mAltitude, 56, 8, double)
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mSpeed, 64, 8, double)
  BLFX_LAYOUT_MEMBER(VBLGPSEvent, mCourse, 72, 8, double))

BLFX_LAYOUT_STRUCT(VBLWlanFrame, BLFX_LAYOUT_W32(56, 48), 8,
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mDir, 36, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mRadioChannel, 37, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mSignalStrength, 38, 2, short)
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mSignalQuality, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mFrameLength, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLWlanFrame, mFrameData, BLFX_LAYOUT_W32(48, 44), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLWlanStatistic, 64, 8,
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mRxPacketCount, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mRxByteCount, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mTxPacketCount, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mTxByteCount, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mCollisionCount, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLWlanStatistic, mErrorCount, 56, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLTriggerCondition, BLFX_LAYOUT_W32(64, 56), 8,
  BLFX_LAYOUT_MEMBER(VBLTriggerCondition, mHeader, 0, 32, VBLVarObjectHeader)
  BLFX_LAYOUT_NESTED(VBLTriggerCondition, mStatic, 32, 12)
  BLFX_LAYOUT_MEMBER(VBLTriggerCondition, mStatic.mState, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTriggerCondition, mStatic.mTriggerBlockNameLength, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTriggerCondition, mStatic.mTriggerConditionLength, 40, 4, unsigned int)
  BLFX_LAYOUT_NESTED(VBLTriggerCondition, mDynamic, BLFX_LAYOUT_W32(48, 44), BLFX_LAYOUT_W32(16, 8))
  BLFX_LAYOUT_MEMBER(VBLTriggerCondition, mDynamic.mTriggerBlockName, BLFX_LAYOUT_W32(48, 44), BLFX_LAYOUT_W32(8, 4), char*)
  BLFX_LAYOUT_MEMBER(VBLTriggerCondition, mDynamic.mTriggerCondition, BLFX_LAYOUT_W32(56, 48), BLFX_LAYOUT_W32(8, 4), char*))

BLFX_LAYOUT_STRUCT(VBLAppTrigger, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLAppTrigger, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLAppTrigger, mPreTriggerTime, 32, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLAppTrigger, mPostTriggerTime, 40, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLAppTrigger, mChannel, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAppTrigger, mFlags, 50, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAppTrigger, mAppSecific2, 52, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLAppText, BLFX_LAYOUT_W32(56, 48), 8,
  BLFX_LAYOUT_MEMBER(VBLAppText, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLAppText, mSource, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAppText, mReserved, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAppText, mTextLength, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAppText, mText, BLFX_LAYOUT_W32(48, 44), BLFX_LAYOUT_W32(8, 4), char*))

BLFX_LAYOUT_STRUCT(VBLEventComment, 48, 8,
  BLFX_LAYOUT_MEMBER(VBLEventComment, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLEventComment, mCommentedEventType, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEventComment, mTextLength, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLEventComment, mText, 40, BLFX_LAYOUT_W32(8, 4), char*))

BLFX_LAYOUT_STRUCT(VBLGlobalMarker, BLFX_LAYOUT_W32(88, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mCommentedEventType, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mForegroundColor, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mBackgroundColor, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mIsRelocatable, 44, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mGroupNameLength, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mMarkerNameLength, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mDescriptionLength, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mGroupName, BLFX_LAYOUT_W32(64, 60), BLFX_LAYOUT_W32(8, 4), char*)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mMarkerName, BLFX_LAYOUT_W32(72, 64), BLFX_LAYOUT_W32(8, 4), char*)
  BLFX_LAYOUT_MEMBER(VBLGlobalMarker, mDescription, BLFX_LAYOUT_W32(80, 68), BLFX_LAYOUT_W32(8, 4), char*))

BLFX_LAYOUT_STRUCT(VBLAfdxFrame, BLFX_LAYOUT_W32(80, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mSourceAddress, 32, 6, unsigned char[6])
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mChannel, 38, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mDestinationAddress, 40, 6, unsigned char[6])
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mDir, 46, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mType, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mTPID, 50, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mTCI, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mEthChannel, 54, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mAfdxFlags, 56, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mBAGusec, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mPayLoadLength, 64, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxFrame, mPayLoad, BLFX_LAYOUT_W32(72, 68), BLFX_LAYOUT_W32(8, 4), unsigned char*))

BLFX_LAYOUT_STRUCT(VBLAfdxStatistic, 88, 8,
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mRxPacketCount, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mRxByteCount, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mTxPacketCount, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mTxByteCount, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mCollisionCount, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mErrorCount, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mStatDroppedRedundantPacketCount, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mStatRedundantErrorPacketCount, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mStatIntegrityErrorPacketCount, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mStatAvrgPeriodMsec, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mStatAvrgJitterMysec, 76, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mVLId, 80, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatistic, mStatDuration, 84, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLAfdxBusStatistic, 96, 8,
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mFlags, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatDuration, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatRxPacketCountHW, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatTxPacketCountHW, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatRxErrorCountHW, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatTxErrorCountHW, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatRxBytesHW, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatTxBytesHW, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatRxPacketCount, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatTxPacketCount, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatDroppedPacketCount, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatInvalidPacketCount, 76, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mStatLostPacketCount, 80, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mLine, 84, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mLinkStatus, 85, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mLinkSpeed, 86, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxBusStatistic, mLinkLost, 88, 2, unsigned short))

BLFX_LAYOUT_STRUCT(VBLAfdxLineStatus, 16, 4,
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mFlags, 0, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mLinkStatus, 2, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mEthernetPhy, 3, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mDuplex, 4, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mMdi, 5, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mConnector, 6, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mClockMode, 7, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mPairs, 8, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mReserved, 9, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLAfdxLineStatus, mBitrate, 12, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLAfdxStatus, 72, 8,
  BLFX_LAYOUT_MEMBER(VBLAfdxStatus, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatus, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatus, mStatusA, 36, 16, VBLAfdxLineStatus)
  BLFX_LAYOUT_MEMBER(VBLAfdxStatus, mStatusB, 52, 16, VBLAfdxLineStatus))

BLFX_LAYOUT_STRUCT(VBLAfdxErrorEvent, 1064, 8,
  BLFX_LAYOUT_MEMBER(VBLAfdxErrorEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLAfdxErrorEvent, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxErrorEvent, mErrorLevel, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLAfdxErrorEvent, mSourceIdentifier, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLAfdxErrorEvent, mErrorText, 40, 512, char[512])
  BLFX_LAYOUT_MEMBER(VBLAfdxErrorEvent, mErrorAttributes, 552, 512, char[512]))

BLFX_LAYOUT_STRUCT(VBLA429Message, 88, 8,
  BLFX_LAYOUT_MEMBER(VBLA429Message, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mA429Data, 32, 4, unsigned char[4])
  BLFX_LAYOUT_MEMBER(VBLA429Message, mChannel, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mDir, 38, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mReserved, 39, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mBitrate, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mErrReason, 44, 4, int)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mErrPosition, 48, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mFrameGap, 56, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mFrameLength, 64, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mMsgCtrl, 68, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mCycleTime, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mError, 76, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Message, mBitLenOfLastBit, 80, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLA429Error, 1072, 8,
  BLFX_LAYOUT_MEMBER(VBLA429Error, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLA429Error, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429Error, mErrorType, 34, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429Error, mSourceIdentifier, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Error, mErrReason, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Error, mErrorText, 44, 512, char[512])
  BLFX_LAYOUT_MEMBER(VBLA429Error, mErrorAttributes, 556, 512, char[512]))

BLFX_LAYOUT_STRUCT(VBLA429Status, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLA429Status, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLA429Status, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429Status, mDir, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLA429Status, mParity, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429Status, mMinGap, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Status, mBitrate, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Status, mMinBitrate, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429Status, mMaxBitrate, 52, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLA429BusStatistic, 584, 8,
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mChannel, 32, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mDir, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mBusLoad, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mDataTotal, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mErrorTotal, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mBitrate, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mParityErrors, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mBitrateErrors, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mGapErrors, 56, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mLineErrors, 58, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mFormatErrors, 60, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mDutyFactorErrors, 62, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mWordLenErrors, 64, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mCodingErrors, 66, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mIdleErrors, 68, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mLevelErrors, 70, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLA429BusStatistic, mLabelCount, 72, 512, unsigned short[256]))

BLFX_LAYOUT_STRUCT(VBLTestStructure, BLFX_LAYOUT_W32(88, 72), 8,
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mExecutingObjectIdentity, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mType, 36, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mUniqueNo, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mAction, 44, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mResult, 46, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mExecutingObjectNameLength, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mNameLength, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mTextLength, 56, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mExecutingObjectName, BLFX_LAYOUT_W32(64, 60), BLFX_LAYOUT_W32(8, 4), wchar_t*)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mName, BLFX_LAYOUT_W32(72, 64), BLFX_LAYOUT_W32(8, 4), wchar_t*)
  BLFX_LAYOUT_MEMBER(VBLTestStructure, mText, BLFX_LAYOUT_W32(80, 68), BLFX_LAYOUT_W32(8, 4), wchar_t*))

BLFX_LAYOUT_STRUCT(VBLDataLostBegin, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLDataLostBegin, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLDataLostBegin, mQueueIdentifier, 32, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLDataLostEnd, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLDataLostEnd, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLDataLostEnd, mQueueIdentifier, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLDataLostEnd, mFirstObjectLostTimeStamp, 40, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLDataLostEnd, mNumberOfLostEvents, 48, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLWaterMarkEvent, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLWaterMarkEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLWaterMarkEvent, mQueueState, 32, 4, unsigned int))

/* The 2026 edition's objects (CAN_and_General sections 3.41 and 3.42): sizes,
 * alignments, offsets and widths measured on the 2026 reference interface;
 * the member types are blfx's, chosen from the measured widths (unsigned,
 * as the document prints them), not probed. */
BLFX_LAYOUT_STRUCT(VBLTunnelProtocolDecoderEvent, 56, 8,
  BLFX_LAYOUT_MEMBER(VBLTunnelProtocolDecoderEvent, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLTunnelProtocolDecoderEvent, mDecoderType, 32, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTunnelProtocolDecoderEvent, mEventType, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTunnelProtocolDecoderEvent, mDeviceId, 40, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTunnelProtocolDecoderEvent, mStreamId, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLTunnelProtocolDecoderEvent, mInterfaceId, 48, 4, unsigned int))

BLFX_LAYOUT_STRUCT(VBLVideoSync, 40, 8,
  BLFX_LAYOUT_MEMBER(VBLVideoSync, mHeader, 0, 32, VBLObjectHeader)
  BLFX_LAYOUT_MEMBER(VBLVideoSync, mFrameNumber, 32, 8, uint64_t))

/* The 2026 edition's CAN XL objects (CAN_and_General sections 3.39 and
 * 3.40): sizes, alignments, offsets and widths measured on the 2026
 * reference interface (64-bit targets); 32-bit Windows by natural alignment,
 * unverified (no 32-bit library of that version); the member types are
 * blfx's, chosen from the measured widths, and the data pointer's char* from
 * the document's BL_LPSTR, not probed. */
BLFX_LAYOUT_STRUCT(VBLCANXLBitTimingData, 16, 8,
  BLFX_LAYOUT_MEMBER(VBLCANXLBitTimingData, mBitTimingConfiguration, 0, 8, uint64_t)
  BLFX_LAYOUT_MEMBER(VBLCANXLBitTimingData, mHardwareChannelSettings, 8, 8, uint64_t))

BLFX_LAYOUT_STRUCT(VBLCANXLChannelFrame, 144, 8,
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mHeader, 0, 32, VBLVarObjectHeader)
  BLFX_LAYOUT_NESTED(VBLCANXLChannelFrame, mStatic, 32, 104)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mChannel, 32, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mTxCount, 33, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mDir, 34, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mFrameLength, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mBitCount, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mID, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mSDT, 48, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mDLC, 50, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mDataLength, 52, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mSBC, 54, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mPCRC, 56, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mVCID, 58, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mAF, 60, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mStuffCount, 64, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mFCRC, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mTimeOffsetBrsNs, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mTimeOffsetCrcDelNs, 76, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mFlags, 80, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mReserved, 84, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mArbitrationData, 88, 16, VBLCANXLBitTimingData)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mFDPhaseData, 104, 16, VBLCANXLBitTimingData)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mStatic.mXLPhaseData, 120, 16, VBLCANXLBitTimingData)
  BLFX_LAYOUT_NESTED(VBLCANXLChannelFrame, mDynamic, 136, BLFX_LAYOUT_W32(8, 4))
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelFrame, mDynamic.mData, 136, BLFX_LAYOUT_W32(8, 4), char*))

BLFX_LAYOUT_STRUCT(VBLCANXLChannelErrorFrame, 152, 8,
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mHeader, 0, 32, VBLVarObjectHeader)
  BLFX_LAYOUT_NESTED(VBLCANXLChannelErrorFrame, mStatic, 32, 112)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mChannel, 32, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mValidityFlags, 36, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mErrorCode, 40, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mErrorPosition, 42, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mMessageFlags, 44, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mFrameLength, 48, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mID, 52, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mADS, 56, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mSDT, 57, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mDLC, 58, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mDataLength, 60, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mSBC, 62, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mPCRC, 64, 2, unsigned short)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mVCID, 66, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mAF, 68, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mFCRC, 72, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mFCP, 76, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mDAS, 77, 1, unsigned char)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mTimeOffsetArb2DataNs, 80, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mTimeOffsetData2ArbNs, 84, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mReserved, 88, 4, unsigned int)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mArbitrationData, 96, 16, VBLCANXLBitTimingData)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mFDPhaseData, 112, 16, VBLCANXLBitTimingData)
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mStatic.mXLPhaseData, 128, 16, VBLCANXLBitTimingData)
  BLFX_LAYOUT_NESTED(VBLCANXLChannelErrorFrame, mDynamic, 144, BLFX_LAYOUT_W32(8, 4))
  BLFX_LAYOUT_MEMBER(VBLCANXLChannelErrorFrame, mDynamic.mData, 144, BLFX_LAYOUT_W32(8, 4), char*))

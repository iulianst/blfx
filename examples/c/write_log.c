/* Writes the same log as cpp/write_log.cpp through the C interface.
 * Usage: c_write_log <new.blf> */
#include <blfx/binlog_compat.h>

#include <stdio.h>
#include <string.h>

#define MS 1000000u /* nanoseconds */

/* Fills in an object's header. `ns` is the time since the start. */
static void set_header(VBLObjectHeader* header, uint32_t type, uint32_t size, uint64_t ns) {
  header->mBase.mSignature = BL_OBJ_SIGNATURE;
  header->mBase.mHeaderSize = sizeof(VBLObjectHeader);
  header->mBase.mHeaderVersion = 1;
  header->mBase.mObjectSize = size;
  header->mBase.mObjectType = type;
  header->mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  header->mObjectTimeStamp = ns;
}

static int write_objects(BLHANDLE file) {
  static const char document[] = "<session>demo</session>";
  static char text[] = "engine started";
  VBLAppText note;
  uint32_t i;
  struct {
    VBLObjectHeader header;
    uint8_t body[4];
  } unknown;

  if (!BLWriteMetadata(file, document, (uint32_t)strlen(document), 1)) return 0;

  memset(&note, 0, sizeof note);
  /* For a structure with pointers, blfx works the size out itself. binlog
   * wants the structure's size plus the text's here. */
  set_header(&note.mHeader, BL_OBJ_TYPE_APP_TEXT, (uint32_t)(sizeof note + strlen(text)), 0);
  note.mSource = BL_APPTEXT_MEASUREMENTCOMMENT;
  note.mText = text;
  note.mTextLength = (uint32_t)strlen(text);
  if (!BLWriteObject(file, &note.mHeader.mBase)) return 0;

  for (i = 0; i < 10000; ++i) {
    VBLCANMessage2 frame;
    memset(&frame, 0, sizeof frame);
    set_header(&frame.mHeader, BL_OBJ_TYPE_CAN_MESSAGE2, sizeof frame, (uint64_t)(i + 1) * MS);
    frame.mChannel = (uint16_t)(1 + i % 2);
    frame.mFlags = CAN_MSG_FLAGS(0, 0); /* received, not a remote frame */
    frame.mDLC = 4;
    frame.mID = 0x100 + i % 4;
    memcpy(frame.mData, &i, sizeof i);
    if (!BLWriteObject(file, &frame.mHeader.mBase)) return 0;

    if (i % 1000 == 0) {
      VBLCANFDMessage64 fd;
      memset(&fd, 0, sizeof fd);
      set_header(&fd.mHeader, BL_OBJ_TYPE_CAN_FD_MESSAGE_64, sizeof fd, (uint64_t)(i + 1) * MS + 500000u);
      fd.mChannel = 1;
      fd.mDLC = 9; /* the DLC code of 12 bytes */
      fd.mValidDataBytes = 12;
      fd.mID = 0x200;
      fd.mFlags = (1u << 12) | (1u << 13); /* FDF and BRS */
      fd.mData[0] = (uint8_t)(i / 1000);
      if (!BLWriteObject(file, &fd.mHeader.mBase)) return 0;
    }
  }

  /* An object of a type blfx has no structure for: its bytes are written as
   * they are. Its size is 36, not sizeof unknown, which has padding. */
  memset(&unknown, 0, sizeof unknown);
  set_header(&unknown.header, 200, 36, (uint64_t)10001 * MS);
  return BLWriteObject(file, &unknown.header.mBase);
}

int main(int argc, char** argv) {
  /* 15 December 2026 (a Tuesday), 10:00: what timestamp 0 stands for. */
  SYSTEMTIME start = {2026, 12, 2, 15, 10, 0, 0, 0};
  BLHANDLE file;
  int ok;

  if (argc != 2) {
    fprintf(stderr, "usage: c_write_log <new.blf>\n");
    return 2;
  }
  file = BLCreateFile(argv[1], GENERIC_WRITE); /* empties a file that is there */
  if (file == BLINVALID_HANDLE_VALUE) {
    fprintf(stderr, "c_write_log: cannot create %s\n", argv[1]);
    return 1;
  }
  ok = BLSetWriteOptions(file, 6, 0) &&
       BLSetMeasurementStartTime2(file, &start, 0, 1, 60, 0) && /* UTC+1, no daylight saving */
       BLSetCommentAttributeString(file, L"Location", L"Test bench 3") && write_objects(file);
  /* The last objects, the times and the attribute are written here: check it. */
  if (!BLCloseHandle(file)) ok = 0;
  if (!ok) {
    fprintf(stderr, "c_write_log: writing %s failed\n", argv[1]);
    return 1;
  }
  printf("wrote %s\n", argv[1]);
  return 0;
}

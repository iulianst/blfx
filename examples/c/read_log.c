/* Reads a log object by object through the C interface.
 * Usage: c_read_log <log.blf> */
#include <blfx/binlog_compat.h>

#include <stdio.h>
#include <string.h>

static void print_bytes(const uint8_t* bytes, size_t count) {
  size_t i;
  for (i = 0; i < count; ++i) printf("%02x", (unsigned)bytes[i]);
  printf("\n");
}

int main(int argc, char** argv) {
  VBLObjectHeaderBase base;
  VBLFileStatistics statistics;
  BLHANDLE file;
  unsigned long can = 0, can_fd = 0, texts = 0, others = 0;
  int ok = 1;

  if (argc != 2) {
    fprintf(stderr, "usage: c_read_log <log.blf>\n");
    return 2;
  }
  file = BLCreateFile(argv[1], GENERIC_READ);
  if (file == BLINVALID_HANDLE_VALUE) {
    fprintf(stderr, "c_read_log: cannot open %s\n", argv[1]);
    return 1;
  }

  while (ok && BLPeekObject(file, &base)) {
    uint64_t ns = 0;
    BLPeekTimestamp(file, &base, &ns); /* 0 for an object without a timestamp */
    switch (base.mObjectType) {
      case BL_OBJ_TYPE_CAN_MESSAGE2: {
        VBLCANMessage2 frame;
        frame.mHeader.mBase = base; /* the header tells the read which object */
        ok = BLReadObjectSecure(file, &frame.mHeader.mBase, sizeof frame);
        if (ok && can++ < 3) {
          printf("%.6f CAN    channel %u id %03x data ", (double)ns / 1e9, (unsigned)frame.mChannel,
                 (unsigned)frame.mID);
          print_bytes(frame.mData, frame.mDLC < 8 ? frame.mDLC : 8);
        }
        break;
      }
      case BL_OBJ_TYPE_CAN_FD_MESSAGE_64: {
        VBLCANFDMessage64 frame;
        frame.mHeader.mBase = base;
        ok = BLReadObjectSecure(file, &frame.mHeader.mBase, sizeof frame);
        if (ok && can_fd++ < 1) {
          printf("%.6f CAN FD channel %u id %03x data ", (double)ns / 1e9, (unsigned)frame.mChannel,
                 (unsigned)frame.mID);
          print_bytes(frame.mData, frame.mValidDataBytes < 64 ? frame.mValidDataBytes : 64);
        }
        break;
      }
      case BL_OBJ_TYPE_APP_TEXT: {
        VBLAppText text;
        text.mHeader.mBase = base;
        ok = BLReadObjectSecure(file, &text.mHeader.mBase, sizeof text);
        if (ok) {
          ++texts;
          printf("%.6f text   \"%.*s\"\n", (double)ns / 1e9, (int)text.mTextLength, text.mText);
          /* The text belongs to the handle. Give it back, once. */
          BLFreeObject(file, &text.mHeader.mBase);
        }
        break;
      }
      default:
        ++others;
        printf("%.6f type %u, %u bytes\n", (double)ns / 1e9, (unsigned)base.mObjectType,
               (unsigned)base.mObjectSize);
        ok = BLSkipObject(file, &base);
        break;
    }
  }

  /* A peek returns 0 at the end of the file and at damage alike. The count in
   * the header tells them apart in a file that was closed. */
  memset(&statistics, 0, sizeof statistics);
  statistics.mStatisticsSize = sizeof statistics;
  if (!BLGetFileStatistics(file, &statistics)) ok = 0;
  BLCloseHandle(file);
  printf("%lu CAN, %lu CAN FD, %lu texts, %lu others\n", can, can_fd, texts, others);
  if (!ok || statistics.mObjectsRead != statistics.mObjectCount) {
    fprintf(stderr, "c_read_log: read %u of %u objects\n", (unsigned)statistics.mObjectsRead,
            (unsigned)statistics.mObjectCount);
    return 1;
  }
  return 0;
}

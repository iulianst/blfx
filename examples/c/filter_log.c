/* Copies the CAN messages (type 86) of one channel into a new file, moved to
 * channel 9.
 * Usage: c_filter_log <log.blf> <new.blf> <channel> */
#include <blfx/blfx_ext.h> /* includes blfx/binlog_compat.h */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char** argv) {
  VBLFileStatisticsEx statistics;
  VBLObjectHeaderBase base;
  BLHANDLE in; /* one per line: BLHANDLE is a macro for void* */
  BLHANDLE out;
  unsigned long written = 0;
  int channel, ok;

  if (argc != 4) {
    fprintf(stderr, "usage: c_filter_log <log.blf> <new.blf> <channel>\n");
    return 2;
  }
  channel = atoi(argv[3]);
  in = BLCreateFile(argv[1], GENERIC_READ);
  if (in == BLINVALID_HANDLE_VALUE) {
    fprintf(stderr, "c_filter_log: cannot open %s\n", argv[1]);
    return 1;
  }
  out = BLCreateFile(argv[2], GENERIC_WRITE);
  if (out == BLINVALID_HANDLE_VALUE) {
    fprintf(stderr, "c_filter_log: cannot create %s\n", argv[2]);
    BLCloseHandle(in);
    return 1;
  }

  /* The new file does not take over the old one's start time by itself. */
  memset(&statistics, 0, sizeof statistics);
  statistics.mStatisticsSize = sizeof statistics;
  ok = BLGetFileStatisticsEx(in, &statistics) &&
       BLSetMeasurementStartTime2(out, &statistics.mMeasurementStartTime, statistics.mMeasurementStartTimeNs,
                                  statistics.mTimezoneInfoValid, statistics.mUTCOffset, statistics.mIsDST);

  /* blfx's own call: do not wait for the disk at close. */
  ok = ok && blfx_set_sync_on_close(out, 0);

  while (ok && BLPeekObject(in, &base)) {
    if (base.mObjectType == BL_OBJ_TYPE_CAN_MESSAGE2) {
      VBLCANMessage2 frame;
      frame.mHeader.mBase = base;
      ok = BLReadObjectSecure(in, &frame.mHeader.mBase, sizeof frame);
      if (ok && frame.mChannel == channel) {
        frame.mChannel = 9;
        ok = BLWriteObject(out, &frame.mHeader.mBase);
        ++written;
      }
    } else {
      ok = BLSkipObject(in, &base);
    }
  }

  /* 0 at the end and at damage alike: compare with the header's count. */
  if (!BLGetFileStatisticsEx(in, &statistics) || statistics.mObjectsRead != statistics.mObjectCount) ok = 0;
  BLCloseHandle(in);
  if (!BLCloseHandle(out)) ok = 0;
  if (!ok) {
    fprintf(stderr, "c_filter_log: failed\n");
    return 1;
  }
  printf("wrote %lu CAN messages\n", written);
  return 0;
}

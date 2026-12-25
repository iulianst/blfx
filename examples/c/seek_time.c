/* Counts the objects of a time window through the C interface.
 * Usage: c_seek_time <log.blf> <from seconds> <to seconds> */
#include <blfx/binlog_compat.h>

#include <stdio.h>
#include <stdlib.h>

/* Called during the seek: return 0 to go on, anything else to cancel. */
static int BLFX_CALLBACK_CALL on_progress(void* argument, float progress) {
  int* calls = (int*)argument;
  (void)progress; /* from 0 to 1 */
  ++*calls;
  return 0;
}

int main(int argc, char** argv) {
  VBLObjectHeaderBase base;
  BLHANDLE file;
  uint64_t from, to, ns, first = 0, last = 0;
  unsigned long count = 0;
  int calls = 0;

  if (argc != 4) {
    fprintf(stderr, "usage: c_seek_time <log.blf> <from seconds> <to seconds>\n");
    return 2;
  }
  from = (uint64_t)(atof(argv[2]) * 1e9);
  to = (uint64_t)(atof(argv[3]) * 1e9);
  file = BLCreateFile(argv[1], GENERIC_READ);
  if (file == BLINVALID_HANDLE_VALUE) {
    fprintf(stderr, "c_seek_time: cannot open %s\n", argv[1]);
    return 1;
  }
  if (!BLSeekTime(file, from, &calls, on_progress, 100)) {
    printf("nothing at or after %.3f s\n", (double)from / 1e9);
    BLCloseHandle(file);
    return 0;
  }
  while (BLPeekObject(file, &base)) {
    if (BLPeekTimestamp(file, &base, &ns)) {
      if (ns >= to) break; /* right for a log in ascending time order */
      if (count++ == 0) first = ns;
      last = ns;
    }
    if (!BLSkipObject(file, &base)) break;
  }
  printf("%lu objects, first %.6f s, last %.6f s\n", count, (double)first / 1e9, (double)last / 1e9);
  printf("progress was reported: %s\n", calls > 0 ? "yes" : "no");
  BLCloseHandle(file);
  return 0;
}

/* Prints a file's statistics, comment attributes and metadata documents.
 * Usage: c_file_info <log.blf> */
#include <blfx/binlog_compat.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_time(const char* what, const SYSTEMTIME* t) {
  printf("%s %04u-%02u-%02u %02u:%02u:%02u.%03u\n", what, t->wYear, t->wMonth, t->wDay, t->wHour, t->wMinute,
         t->wSecond, t->wMilliseconds);
}

static void print_attributes(BLHANDLE file) {
  uint32_t count = 0, i;
  if (!BLGetNumCommentAttributes(file, &count)) return;
  for (i = 0; i < count; ++i) {
    /* Ask for the size in bytes first (the call returns 0), then for the text. */
    uint32_t name_size = 0, value_size = 0;
    wchar_t* name = NULL;
    wchar_t* value = NULL;
    BLGetCommentAttributeName(file, i, NULL, &name_size);
    name = (wchar_t*)malloc(name_size);
    if (name != NULL && BLGetCommentAttributeName(file, i, name, &name_size)) {
      BLGetCommentAttributeString(file, name, NULL, &value_size);
      value = (wchar_t*)malloc(value_size);
      if (value != NULL && BLGetCommentAttributeString(file, name, value, &value_size)) {
        printf("attribute    %ls = %ls\n", name, value);
      }
    }
    free(value);
    free(name);
  }
}

/* `data` ends in a NUL that `length` does not count. Valid only in this call. */
static int BLFX_CALLBACK_CALL on_document(const char* data, uint32_t length, uint8_t type, void* context) {
  (void)length;
  (void)context;
  printf("metadata     type %u: %s\n", (unsigned)type, data);
  return 1; /* go on with the next document */
}

int main(int argc, char** argv) {
  VBLFileStatisticsEx statistics;
  BLHANDLE file;

  if (argc != 2) {
    fprintf(stderr, "usage: c_file_info <log.blf>\n");
    return 2;
  }
  file = BLCreateFile(argv[1], GENERIC_READ);
  if (file == BLINVALID_HANDLE_VALUE) {
    fprintf(stderr, "c_file_info: cannot open %s\n", argv[1]);
    return 1;
  }
  memset(&statistics, 0, sizeof statistics);
  statistics.mStatisticsSize = sizeof statistics; /* says how much blfx may fill in */
  if (BLGetFileStatisticsEx(file, &statistics)) {
    printf("objects      %u\n", (unsigned)statistics.mObjectCount);
    printf("size         %llu bytes, %llu uncompressed\n", (unsigned long long)statistics.mFileSize,
           (unsigned long long)statistics.mUncompressedFileSize);
    print_time("start       ", &statistics.mMeasurementStartTime);
    print_time("last object ", &statistics.mLastObjectTime);
    if (statistics.mTimezoneInfoValid) {
      printf("time zone    UTC%+d minutes%s\n", statistics.mUTCOffset, statistics.mIsDST ? ", daylight saving" : "");
    }
  }
  print_attributes(file);
  BLEnumMetadata(file, on_document, NULL);
  BLCloseHandle(file);
  return 0;
}

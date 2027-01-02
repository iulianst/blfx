/* A C program that links to blfx, static or shared, and calls it: it writes
 * one CAN message to the file named by its argument and reads it back. The
 * other C files of these tests are compiled only or call no function, so a
 * shared blfx that does not export the C functions fails to link here. */
#include <blfx/binlog_compat.h>
#include <blfx/blfx_ext.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int write_file(const char* path) {
  VBLCANMessage message;
  BLHANDLE file = BLCreateFile(path, GENERIC_WRITE);
  int ok;
  if (file == BLINVALID_HANDLE_VALUE) {
    return 0;
  }
  memset(&message, 0, sizeof(message));
  message.mHeader.mBase.mSignature = BL_OBJ_SIGNATURE;
  message.mHeader.mBase.mHeaderSize = sizeof(message.mHeader);
  message.mHeader.mBase.mHeaderVersion = 1;
  message.mHeader.mBase.mObjectSize = sizeof(message);
  message.mHeader.mBase.mObjectType = BL_OBJ_TYPE_CAN_MESSAGE;
  message.mHeader.mObjectFlags = BL_OBJ_FLAG_TIME_ONE_NANS;
  message.mHeader.mObjectTimeStamp = 1000;
  message.mChannel = 1;
  message.mDLC = 8;
  message.mID = 0x123;
  message.mData[7] = 0x5A;
  ok = blfx_set_sync_on_close(file, 0) != 0;
  ok = BLWriteObject(file, &message.mHeader.mBase) != 0 && ok;
  return BLCloseHandle(file) != 0 && ok;
}

static int read_file(const char* path) {
  VBLObjectHeaderBase base;
  VBLCANMessage message;
  BLHANDLE file = BLCreateFile(path, GENERIC_READ);
  int ok;
  if (file == BLINVALID_HANDLE_VALUE) {
    return 0;
  }
  memset(&base, 0, sizeof(base));
  memset(&message, 0, sizeof(message));
  ok = BLPeekObject(file, &base) != 0 && base.mObjectType == BL_OBJ_TYPE_CAN_MESSAGE;
  message.mHeader.mBase = base;
  ok = ok && BLReadObjectSecure(file, &message.mHeader.mBase, sizeof(message)) != 0 && message.mID == 0x123 &&
       message.mData[7] == 0x5A;
  return BLCloseHandle(file) != 0 && ok;
}

int main(int argc, char** argv) {
  if (argc != 2) {
    puts("usage: blfx_cabi_link_c <file to write>");
    return 2;
  }
  if (!write_file(argv[1])) {
    puts("writing the file failed");
    return 1;
  }
  if (!read_file(argv[1])) {
    puts("reading the file back failed");
    return 1;
  }
  puts("one CAN message written and read back from C");
  return 0;
}

//              ---- ramdisk.h ----
// this source code (making up part of the ramdisk driver)
// is copyright 2008 Scott Parlane, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#ifndef ramdisk_h
#define ramdisk_h

#include "sys/types.h"

// Make a disk of count blocks. It's all 0
bool data_init(size_t count, size_t size);

// (These are false if it doesn't have those blocks)
bool data_checkbounds(size_t block, size_t count);
bool data_read(size_t block, size_t count, void *to);
bool data_write(size_t block, size_t count, const void *from); // (or there's no memory)

#endif

#include "stdio.h"
#include "stdlib.h"
#include "os.h"
#include "io.h"
#include "diag.h"
#include "threads.h"
#include "vfs/vfs.h"
#include "string.h"
#include "ramdisk/ramdisk.h"
#include "block.h"

typedef struct
{
	u8 *ptr;	// a pointer to the disk data
	u16 blocksize;
	u32 numblocks;
	u16 flags;	// currently unused
} ramdisk_t;

static ramdisk_t disk;

static int do_write(ramdisk_t *rd, u32 offset, const void *data)
{
	u32 idx;
	u32 idx2 = rd->blocksize * offset;
	if (offset >= rd->numblocks)
	{
		return 1;
	}
	for (idx = 0; idx < rd->blocksize; idx++)
	{
		rd->ptr[idx + idx2] = ((const u8*)data)[idx];
	}
	return 0;
}

static int do_read(ramdisk_t *rd, u32 offset, void *data)
{
	u32 idx;
	u32 idx2 = rd->blocksize * offset;
	if (offset >= rd->numblocks)
	{
		return 1;
	}
	for (idx = 0; idx < rd->blocksize; idx++)
	{
		((u8*)data)[idx] = rd->ptr[idx + idx2];
	}
	return 0;
}

#define REQUEST_SIZE 4096

void entry(void)
{
	set_ipc_name("ramdisk");
	pid_t thread;

	do
	{
		thread = find_ipc_name("lconsole");
		yield();
	} while (thread == INVALID_PID);	// wait until console is up

	pid_t vfs_ipc;
	// Kept off the stack, which is small
	static u8 request[REQUEST_SIZE];
	drivereg_request reg_request;
	u32 offset;	// in blocks
	u8 *dataptr;
	
	vfs_ipc = get_vfs();

	reg_request.ownfs = 0;
	reg_request.did = (1 << 4);

	//post_ipc(vfs_ipc, VFS_dev_add_dev, &reg_request, sizeof(reg_request), NULL, 0);
	(void)vfs_ipc;
	(void)reg_request;

	disk.blocksize = 512;
	disk.numblocks = 1000;
	disk.ptr = malloc(disk.blocksize * disk.numblocks);
	if (disk.ptr == NULL)
		disk.numblocks = 0;	// (every request is out of range)

	while (1)
	{
		struct ipc_mesg ipc_in = { .to = INVALID_PID, .copy_data = request, .copy_length = sizeof(request) };
		receive_ipc(&ipc_in);
		pid_t sender = ipc_in.to;
		// probably want to authenticate the sender in some way
		// (the offset, in blocks, comes first, in the sender's byte order)
		memcpy(&offset, request, 4);
		switch (ipc_in.message)
		{
			case CODE_disk_write:
			{
				dataptr = &request[4];

				if (do_write(&disk, offset, dataptr))
					post_ipc(sender, 0x00, NULL, 0, NULL, 0);
				else
					post_ipc(sender, 0x80, NULL, 0, NULL, 0);
				
				break;
			}
			case CODE_disk_read:
			{
				// (the block goes back in the request buffer)
				dataptr = request;

				if (do_read(&disk, offset, dataptr))
					post_ipc(sender, 0x00, NULL, 0, NULL, 0);
				else
					post_ipc(sender, 0x80, dataptr, disk.blocksize, NULL, 0);
				
				break;
			}
			default:
			{
				// (so that whoever asked doesn't wait for ever)
				post_ipc(sender, 0x00, NULL, 0, NULL, 0);
				break;
			}
		}
	}
}

#define RD_WRITE_BLOCK	0x01
#define RD_READ_BLOCK	0x02
#define RD_CREATE_DISK	0x81
#define RD_DELETE_DISK	0x82

#define MAX_RAMDISKS	0x08

#include "stdio.h"
#include "stdlib.h"
#include "os.h"
#include "io.h"
#include "diag.h"
#include "threads.h"
#include "uvfs.h"
#include "string.h"

typedef struct
{
	char name[16];	// a name by which it can be referred to
	u8 *ptr;	// a pointer to the disk data
	u16 blocksize;
	u32 numblocks;
	u16 flags;	// currently unused
} ramdisk_t;

// Each disk is served by its own thread (child_loop); entry creates them
static ramdisk_t disk[MAX_RAMDISKS];
static u32 diskcount = 0;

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

// Numbers in a request are big endian
#define BYTE(i) ((u32)(u8)request[i])

static void reply(thread_num to, char *request, u32 code, const char *message)
{
	strcpy(request, message);
	send_ipc(to, code, request, strlen(request), NULL, 0);
}

static void child_loop(int dev_idx)
{
	u32 mydevice = dev_idx;
	// Kept off the stack, which is small
	char *request = malloc(REQUEST_SIZE);
	thread_num sender;
	char temp[17];
	u32 code;
	drivereg_request reg_request;
	u32 offset;	// in blocks
	char *dataptr;

	if (request == NULL)
	{
		dprintf("ramdisk: no memory for disk %u\n", (unsigned)mydevice);
		exit_thread();
	}

	reg_request.readcode = RD_READ_BLOCK;
	reg_request.writecode = RD_WRITE_BLOCK;

	send_ipc(get_vfs(), CODE_vfs_add_drive, &reg_request, sizeof(reg_request), NULL, 0);

	while (1)
	{
		receive_ipc(&sender, &code, request, REQUEST_SIZE - 1, NULL, 0);
		// probably want to authenticate the sender in some way
		request[REQUEST_SIZE - 1] = '\0';
		switch (code)
		{
			case RD_WRITE_BLOCK:
			{
				offset = (BYTE(0) << 24) + (BYTE(1) << 16) + (BYTE(2) << 8) + BYTE(3);
				memcpy(temp, &request[4], 16);
				temp[16] = '\0';
				dataptr = &request[20];	// after the offset and the name

				if (!strcmp(temp, disk[mydevice].name))
				{
					if (do_write(&disk[mydevice], offset, dataptr))
						reply(sender, request, 0x00, "badblock");
					else
						reply(sender, request, 0x80, "willdo");
				}
				else
				{
					reply(sender, request, 0x00, "baddiskid");
				}

				break;
			}
			case RD_READ_BLOCK:
			{
				offset = (BYTE(0) << 24) + (BYTE(1) << 16) + (BYTE(2) << 8) + BYTE(3);
				memcpy(temp, &request[4], 16);
				temp[16] = '\0';

				if (!strcmp(temp, disk[mydevice].name))
				{
					u8 *block = malloc(disk[mydevice].blocksize);
					if (block == NULL || do_read(&disk[mydevice], offset, block))
						reply(sender, request, 0x00, "badblock");
					else
						send_ipc(sender, 0x80, block, disk[mydevice].blocksize, NULL, 0);
					free(block);
				}
				else
				{
					reply(sender, request, 0x00, "baddiskid");
				}

				break;
			}
			default:
			{
				reply(sender, request, 0x00, "badrequest");
				break;
			}
		}
	}
}

// Kept off the stack, which is small
static char request[REQUEST_SIZE];

void entry(void)
{
	thread_num sender;
	u32 code;
	u32 idx;

	u16 blocksize;
	u32 size;	// in blocks
	char *dataptr;

	set_ipc_name("RAMDISK");
	dprintf("ramdisk driver started...\n");

	while (1)
	{
		receive_ipc(&sender, &code, request, sizeof(request) - 1, NULL, 0);
		// probably want to authenticate the sender in some way
		request[sizeof(request) - 1] = '\0';
		switch (code)
		{
			case RD_CREATE_DISK:
			{
				if (diskcount >= MAX_RAMDISKS)
				{
					dprintf("too many ramdisks...\n");
					reply(sender, request, 0x00, "toomanydisks");
				}
				else
				{
					blocksize = (BYTE(0) << 8) + BYTE(1);
					if (blocksize == 0 || blocksize % 2)	// must be divisible by two
					{
						dprintf("bad block size...\n");
						reply(sender, request, 0x00, "badblocksize");
						break;
					}
					size = (BYTE(2) << 24) + (BYTE(3) << 16) + (BYTE(4) << 8) + BYTE(5);
					dataptr = &request[6];
					dprintf("creating ramdisk with name of %s\n", dataptr);

					strncpy(disk[diskcount].name, dataptr, 16);
					disk[diskcount].name[15] = '\0';
					disk[diskcount].blocksize = blocksize;
					disk[diskcount].numblocks = size;
					disk[diskcount].flags = 0;
					// XXX TODO XXX make it check for exorbidant sizes
					if (size == 0 || size > 0xFFFFFFFFUL / blocksize)
						disk[diskcount].ptr = NULL;
					else
						disk[diskcount].ptr = malloc(blocksize * size);
					if (disk[diskcount].ptr == NULL)
					{
						dprintf("no room for the ramdisk...\n");
						reply(sender, request, 0x00, "nomemory");
						break;
					}
					reply(sender, request, 0x80, "willdo");
					create_thread(child_loop, 4096, "i", diskcount);
					diskcount++;
				}
				break;
			}
			case RD_DELETE_DISK:
			{
				bool found = false;
				dataptr = request;
				for (idx = 0; idx < diskcount; idx++)
				{
					if (!strcmp(dataptr, disk[idx].name))
					{
						free(disk[idx].ptr);
						memcpy(&disk[idx], &disk[diskcount - 1], sizeof(ramdisk_t));
						// FIXME: the threads still serve disks by their old
						// index; the last one's now answers "baddiskid"
						disk[diskcount - 1].name[0] = '\0';
						diskcount--;
						reply(sender, request, 0x80, "willdo");
						found = true;
						break;
					}
				}
				if (!found)
				{
					reply(sender, request, 0x00, "baddiskid");
				}
				break;
			}
			default:
			{
				dprintf("bad ramdisk request...\n");
				reply(sender, request, 0x00, "badrequest");
				break;
			}
		}
		i_give_up();
	}
}

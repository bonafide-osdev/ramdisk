#include "stdio.h"
#include "stdlib.h"
#include "os.h"
#include "io.h"
#include "diag.h"
#include "threads.h"
#include "uvfs.h"
#include "string.h"
#include "ramdisk/ramdisk.h"
#include "block.h"

typedef struct
{
	char name[16];	// a name by which it can be referred to
	u8 *ptr;	// a pointer to the disk data
	u16 blocksize;
	u32 numblocks;
	u16 flags;	// currently unused
} ramdisk_t;

// Each disk is served by its own thread (child_loop); entry creates them
static ramdisk_t disk[MAX_ramdisk_disks];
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

// (unused while creating disks is disabled)
static void __attribute__((unused)) child_loop(int dev_idx)
{
	thread_num vfs_ipc;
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

	vfs_ipc = get_vfs();

	reg_request.device_handler = who_am_i();
	reg_request.did = (dev_idx << 4);

	send_ipc(vfs_ipc, CODE_vfs_add_drive, &reg_request, sizeof(reg_request), NULL, 0);

	while (1)
	{
		receive_ipc(&sender, &code, request, REQUEST_SIZE - 1, NULL, 0);
		// probably want to authenticate the sender in some way
		request[REQUEST_SIZE - 1] = '\0';
		switch (code)
		{
			case CODE_disk_write:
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
			case CODE_disk_read:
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
			case CODE_ramdisk_delete:
			{
				dataptr = request;
				if (!strcmp(dataptr, disk[mydevice].name))
				{
					free(disk[mydevice].ptr);
					memcpy(&disk[mydevice], &disk[diskcount - 1], sizeof(ramdisk_t));
					// FIXME: the other threads still serve disks by their
					// old index; the last one's now answers "baddiskid"
					disk[diskcount - 1].name[0] = '\0';
					diskcount--;
					reply(sender, request, 0x80, "willdo");
					free(request);
					exit_thread();	// we've been deleted
					return;
				}
				else
				{
					reply(sender, request, 0x00, "baddiskid");
				}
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
	thread_num console_thread = { INVALID_PID, INVALID_TID };
	u32 code;
	// requests start with a header (unused while creating disks is disabled)
	//ramdisk_request_header *header = (ramdisk_request_header*)request;

	set_ipc_name("ramdisk");
	thread_num vfs_ipc = get_vfs();	// (waits for the VFS)

	do
	{
		console_thread = find_ipc_name("lconsole");
		i_give_up();
	} while (console_thread.pid == INVALID_PID);	// wait until console is up

	printf("ramdisk driver build 120 started...\n");

	while (1)
	{
		receive_ipc(&sender, &code, request, sizeof(request) - 1, NULL, 0);
		// probably want to authenticate the sender in some way
		request[sizeof(request) - 1] = '\0';
		switch (code)
		{
			case CODE_ramdisk_create:
			{
				// (debugging: who asked, and who it might have been)
				char line[64];
				thread_num thread;
				snprintf(line, sizeof(line), "Sender: %X %X\n", (unsigned)sender.pid, (unsigned)sender.tid);
				e9_print(line);
				snprintf(line, sizeof(line), "VFS: %X %X\n", (unsigned)vfs_ipc.pid, (unsigned)vfs_ipc.tid);
				e9_print(line);
				thread = find_ipc_name("lconsole");
				snprintf(line, sizeof(line), "lConsole: %X %X\n", (unsigned)thread.pid, (unsigned)thread.tid);
				e9_print(line);
				thread = find_ipc_name("console");
				snprintf(line, sizeof(line), "Console: %X %X\n", (unsigned)thread.pid, (unsigned)thread.tid);
				e9_print(line);
				/*if (diskcount >= MAX_ramdisk_disks)
				{
					printf("too many ramdisks...\n");
					reply(sender, request, 0x00, "toomanydisks");
				}
				else
				{
					//printf("creating ramdisk...\n");
					u16 blocksize = header->blocksize;
					if (blocksize == 0 || blocksize % 2)	// must be divisible by two
					{
						printf("bad block size...\n");
						reply(sender, request, 0x00, "badblocksize");
						break;
					}
					u32 size = header->size;	// in blocks
					char *dataptr = &request[sizeof(ramdisk_request_header)];
					printf("creating ramdisk with name of %s\n", dataptr);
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
						printf("no room for the ramdisk...\n");
						reply(sender, request, 0x00, "nomemory");
						break;
					}
					reply(sender, request, 0x80, "willdo");
					create_thread(child_loop, 4096, "i", diskcount);
					diskcount++;
				}
				break;*/
				break;	// (svn r434: creating is commented out)
			}
			case CODE_vfs_detect_fs:
			{
				// not a file system (answers whoever asked: svn looked up the VFS)
				send_ipc(sender, 0x00, NULL, 0, NULL, 0);
				break;
			}
			default:
			{
				//printf("bad ramdisk request...\n");
				send_ipc(sender, 0x00, NULL, 0, NULL, 0);
				break;
			}
		}
		i_give_up();
	}
}

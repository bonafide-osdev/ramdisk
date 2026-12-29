//              ---- main.c ----
// this source code (making up part of the ramdisk driver)
// is copyright 2008 Scott Parlane, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#include "sys/os.h"
#include "stdio.h"
#include "devmgr/devmgr.h"
#include "vfs/disk.h"

#include "ramdisk.h"

#define SECTOR_COUNT 1024
#define SECTOR_SIZE 4096
#define DISK_ID 1 // (there's only one)

// Any of the packets that devmgr or VFS sends
union packet {
	devmgr_packet header; // (VFS's is the same)
	devmgr_driver_engine_connect engine;
	vfs_disk_read read;
	vfs_disk_fs_driver fs;
	char data[4096];
};

static cap_id vfs = { 0 }; // (once it has us)

static void engine_connected(cap_id engine){
	vfs = engine;
	const vfs_disk_register vdr = {
		.header = { VFS_DISK_REGISTER, sizeof(vdr) - sizeof(vfs_packet) },
		.localid = DISK_ID,
		.block_size = SECTOR_SIZE,
		.blocks = SECTOR_COUNT,
		.readable = true,
		.writable = true,
	};
	if(!ipc_reply(vfs, (void *)&vdr, sizeof(vdr), NULL, 0)){
		printf("Ramdisk: couldn't talk to VFS\n");
	}
}

// (An FS driver only has a cap for us if VFS gave it one)
static void read_blocks(cap_id from, const vfs_disk_read *vdr){
	static union {
		vfs_disk_read_reply reply;
		char data[sizeof(vfs_disk_read_reply) + VFS_DISK_READ_MAX];
	} r;
	u32 count = vdr->count;
	if(vdr->localid != DISK_ID || vdr->block >= SECTOR_COUNT || count > VFS_DISK_READ_MAX / SECTOR_SIZE
	   || !data_read(vdr->block, count, r.reply.data)){
		count = 0;
	}
	size_t size = sizeof(r.reply) + count * SECTOR_SIZE;
	r.reply.header = (vfs_packet){ VFS_DISK_READ, size - sizeof(vfs_packet) };
	r.reply.localid = vdr->localid;
	r.reply.uid = vdr->uid;
	r.reply.count = count;
	if(!ipc_reply(from, &r, size, NULL, 0)){
		printf("Ramdisk: couldn't answer a read\n");
	}
}

int main(void){
	if(!devmgr_driv_init("RamDisk", "DISK", "STORAGE")){
		printf("Ramdisk: FAILED TO INIT DevMgr\n");
		return 1;
	}
	if(!data_init(SECTOR_COUNT, SECTOR_SIZE)){
		printf("Ramdisk: there's no memory\n");
		return 1;
	}
	if(devmgr_dev_add_nonPnP(DISK_ID) == 0){
		printf("Ramdisk: devmgr doesn't want the disk\n");
		return 1;
	}
	while(1){
		static union packet p;
		cap_id from = { CAP_ALL };
		size_t size = ipc_recv(&from, &p, sizeof(p), NULL, 0, true);
		if(size == 0){
			yield(); // (NPM's doesn't wait)
		}else if(from.id == devmgr_get_cap().id && size == sizeof(p.engine) && p.header.type == DEVMGR_DRIVER_ENGINE_CONNECT){
			engine_connected(p.engine.cap);
		}else if(size == sizeof(p.read) && p.header.type == VFS_DISK_READ){
			read_blocks(from, &p.read);
		}else if(size == sizeof(p.fs) && p.header.type == VFS_DISK_FS_DRIVER){
			printf("Ramdisk: an FS driver has the disk\n");
		}else{
			printf("Ramdisk: not sure what to do with 0x%x (%u bytes)\n", (unsigned)p.header.type, (unsigned)size);
		}
	}
}

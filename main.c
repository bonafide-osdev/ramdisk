//              ---- main.c ----
// this source code (making up part of the ramdisk driver)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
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
		}else{
			printf("Ramdisk: not sure what to do with 0x%x (%u bytes)\n", (unsigned)p.header.type, (unsigned)size);
		}
	}
}

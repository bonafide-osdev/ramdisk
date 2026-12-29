//              ---- data.c ----
// this source code (making up part of the ramdisk driver)
// is copyright 2008 Scott Parlane, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#include "stdlib.h"
#include "string.h"

#include "ramdisk.h"

static void **data; // each block (NULL: it's all 0, as nothing has been written to it)
static size_t data_count = 0;
static size_t data_size = 0;

bool data_init(size_t count, size_t size){
	data = calloc(count, sizeof(void *));
	if(data == NULL){
		return false;
	}
	data_count = count;
	data_size = size;
	return true;
}

bool data_checkbounds(size_t block, size_t count){
	return count <= data_count && block <= data_count - count;
}

bool data_read(size_t block, size_t count, void *to){
	if(!data_checkbounds(block, count)){
		return false;
	}
	char *p = to;
	for(size_t i = block; i < block + count; i++, p += data_size){
		if(data[i] == NULL){
			memset(p, 0, data_size);
		}else{
			memcpy(p, data[i], data_size);
		}
	}
	return true;
}

bool data_write(size_t block, size_t count, const void *from){
	if(!data_checkbounds(block, count)){
		return false;
	}
	const char *p = from;
	for(size_t i = block; i < block + count; i++, p += data_size){
		if(data[i] == NULL){
			data[i] = malloc(data_size);
			if(data[i] == NULL){
				return false;
			}
		}
		memcpy(data[i], p, data_size);
	}
	return true;
}

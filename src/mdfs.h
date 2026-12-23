#ifndef MDFS_H
#define MDFS_H
//
// FUSE driver for SJ Research MDFS disk images
//
// Core functions for getting information from an MDFS image.
// Based on the read_sjfs code from github.com/arg08/read_sjfs
//
// Copyright (c) 2026, Dylan Smith
// Copyright (c) 2026, Andrew Gordon (portions derived from read_sjfs)
// SPDX-License-Identifier: BSD-3-Clause
// See the LICENSE file for the full licence text.
//
#include <sys/types.h>
#include <stdbool.h>
#include <stdint.h>

// Defines for permissions that are used by Raspberry Pi econet software
#define FS_PERM_H       0x80    // Hidden - I think this is different to MDFS private
#define FS_PERM_OTH_W   0x20    // Write by tohers
#define FS_PERM_OTH_R   0x10    // Read by others
#define FS_PERM_EXEC    0x08    // Execute only
#define FS_PERM_L       0x04    // Locked
#define FS_PERM_OWN_W   0x02    // Write by owner
#define FS_PERM_OWN_R   0x01    // Read by owner

// Structs

typedef struct
{
	uint8_t hrs;
	uint8_t mins;
} EcoTime;

typedef struct
{
	uint8_t day;		// 3 high bits of year plus 5 bits day
	uint8_t mth_yr;		// lo 4 bits are mth-1, hi 4 bits are year-1981
} EcoDate;

typedef struct
{
	uint8_t acc_no;
	uint8_t name[10];
	uint8_t next_ent;
	union
	{
		struct
		{
			uint8_t load_addr[4];
			uint8_t exec_addr[4];
		} file;
		struct
		{
			uint8_t defaccess;
			uint8_t cycle_no;
			uint8_t parent_block[2];
			uint8_t parent_offset;
			uint8_t noof_ents;
			uint8_t unused1;
			uint8_t unused2;
		} dir;
	} u;
	uint8_t len[3];
	uint8_t access;
#define	ACCESS_MULT		0x80
#define	ACCESS_PRIV		0x40
#define	ACCESS_DIR		0x20
#define	ACCESS_LOCKED	0x10
#define	ACCESS_OWNER_W	0x08
#define	ACCESS_OWNER_R	0x04
#define	ACCESS_PUB_W	0x02
#define	ACCESS_PUB_R	0x01
	EcoDate	creation;
	EcoDate	modified;
	EcoTime mod_time;
	uint8_t aux_acc;
	uint8_t flags;				// bit0 set if indirect blocks
								// bits 1-3 account bits 8-10
								// bits 4-6 aux acc bits 8-10
								// bit 7 ??
	uint8_t blocks[16][2];		// 16-bit block numbers of blocks holding
								// object data, or indirect blocks if flags(0)
} DirEnt;

// Function protos.
// Directories and stat
bool            is_dir(const DirEnt *ent);
const DirEnt *  mdfs_stat(const char *path);
const DirEnt *  mdfs_readdir(const DirEnt *dir, unsigned ent_no);
const DirEnt *  mdfs_get_special(const char *name);
unsigned        mdfs_count_blocks(const DirEnt *ent);
unsigned        mdfs_recursive_count_blocks(const DirEnt *ent);
unsigned        mdfs_filesystem_size(void);

// Utility functions
void            set_drive_base(const uint8_t *ptr);
uint32_t        get32(const uint8_t *ptr);
uint32_t        get24(const uint8_t *ptr);
uint32_t        get16(const uint8_t *ptr);
void            convert_acorn_filename(const uint8_t *acorn_name, char *buf);
time_t          unix_date(const EcoDate *dp, const EcoTime *tp);
uint8_t         get_permissions(const DirEnt *ent);

// Get the data for the nth block of an object.
const uint8_t *get_data(const DirEnt *obj, unsigned blk_offset);

#endif


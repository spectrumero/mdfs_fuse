//
// FUSE driver for SJ Research MDFS disk images
//
// Core functions for getting information from an MDFS image.
// This file is derived from read_sjfs.c from github.com/arg08/read_sjfs
// by Andrew Gordon.
//
// Copyright (c) 2026, Dylan Smith
// Copyright (c) 2026, Andrew Gordon (portions derived from read_sjfs)
// SPDX-License-Identifier: BSD-3-Clause
// See the LICENSE file for the full licence text.
//

#include <errno.h>
#include <fcntl.h>
#include <limits.h> // For PATH_MAX
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "mdfs.h"

typedef struct {
    uint8_t bitmap[32]; // Bitmap of used entries
    struct {
        uint8_t ents_in_chain; // Number of entries in this chain
        uint8_t ent_no;        // of first entry in chain
    } chain[15];               // Chain 0 is < 'A', chain 14 is >'Z'
                               // Chains 1..13 are for pairs of letters AB,CD etc.
    uint8_t unused[2];
} DirEnt0;

static uint8_t zeros[1024]; // Dummy for sparse files

static const uint8_t *drive_base; // Base of current (max 64M) logical drive
                                  // within the mmaped disc image

// static char base_name[PATH_MAX];	// Base of all outputs - '' if not copying
// static char dir_path[PATH_MAX];		// Path of directory being scanned
//  (Acorn style, so dot separators etc).

// Functions for unpacking little-endian integers
uint32_t
get32(const uint8_t *ptr)
{
    return ptr[0] | (ptr[1] << 8) | (ptr[2] << 16) | (ptr[3] << 24);
}
uint32_t
get24(const uint8_t *ptr)
{
    return ptr[0] | (ptr[1] << 8) | (ptr[2] << 16);
}
uint32_t
get16(const uint8_t *ptr)
{
    return ptr[0] | (ptr[1] << 8);
}

// Copy a string, 10chars terminated \r if less than 10
// into a buffer at least 11 long and terminate it \0
static const char *
get_str10(const uint8_t *src, char *dest)
{
    unsigned    count  = 0;
    const char *retval = dest;
    while ((count < 10) && (*src != 13) && (*src != 0)) {
        *dest++ = (char)*src++;
        count++;
    }
    *dest = 0;
    return retval;
}

// Get the data for the n-th block of an object.
// Returns pointer to the data, or to dummy zeros if sparse.
const uint8_t *
get_data(const DirEnt *obj, unsigned blk_offset)
{
    unsigned blockno;
    if (obj->flags & 1) {
        // Indirect block list (512 numbers per indirect block)
        if (blk_offset >= 8191) blockno = 0; // Shouldn't happen?
        else
            blockno = get16(obj->blocks[blk_offset / 512]);
        // Can legitimately be zero here if indirect block not allocated
        if (blockno) {
            const uint8_t *ptr = drive_base + blockno * 1024;
            // Now get the actual block number out of the indirect block
            blockno            = get16(ptr + (blk_offset % 512) * 2);
        }
    } else if (blk_offset < 16) {
        blockno = get16(obj->blocks[blk_offset]);
    } else
        blockno = 0; // beyond 16K but not indirect

    if (blockno == 0) return zeros;
    else
        return drive_base + blockno * 1024;
}

//=====================================================================

//-----------------------------------------------------------------
// set_drive_base for a floppy image should just be a pointer to the
// mmap'd file. For hard disc images this should be the start of the
// partition.
void
set_drive_base(const uint8_t *ptr)
{
    drive_base = ptr;
}

//------------------------------------------------------------------
// Directory and file lookups (stat)

// Find a single name in a directory. NULL if not there.
static const DirEnt *
dir_lookup(const DirEnt *dir, const char *name)
{
    const DirEnt0 *de0 = (const DirEnt0 *)get_data(dir, 0);
    char           strbuf[11];
    unsigned       ent_no;

    for (ent_no = 1; ent_no < 256; ent_no++) {
        const DirEnt *obj;
        if ((de0->bitmap[ent_no / 8] & (1 << (ent_no % 8))) == 0) continue;
        obj = ((const DirEnt *)get_data(dir, ent_no / 16)) + (ent_no % 16);
        if (!strcasecmp(get_str10(obj->name, strbuf), name)) return obj;
    }
    return NULL;
}

bool
is_dir(const DirEnt *ent)
{
    // Same test as scan_dir()
    return (ent->access & (ACCESS_DIR | ACCESS_PUB_R | ACCESS_PUB_W)) == ACCESS_DIR;
}

// Convert filenames between Unix and Acorn valid chars.
void
convert_acorn_filename(const uint8_t *acorn_name, char *buf)
{
    // assumption: acorn_name always 11 bytes long
    for (int i = 0; i < 11; i++) {
        if (acorn_name[i] < 32) buf[i] = 0;
        else {
            switch(acorn_name[i]) {
                case '/':
                    buf[i] = '.';
                    break;
                default:
                    buf[i] = acorn_name[i];
            }
        }
    }
}

void
convert_unix_filename(const char *unix_name, char *buf)
{
    // assumption: acorn_name always 11 bytes long
    for (int i = 0; i < 11; i++) {
        if (unix_name[i] < 32) buf[i] = 0;
        else {
            switch(unix_name[i]) {
                case '.':
                    buf[i] = '/';
                    break;
                default:
                    buf[i] = unix_name[i];
            }
        }
    }
}

// Look up a path, $.FOO.BAR should be Unix format /FOO/BAR
// drive_base must already point at the right partition.
// Absolute paths only.
const DirEnt *
mdfs_stat(const char *path)
{
    const DirEnt *ent = (const DirEnt *)drive_base; // '$'
    char conv_name[11];

    // absolute paths only, Unix style
    if (!strcmp(path, "/")) {
        return ent;
    } else if (*path == '/') {
        path++;
    } else {
        return NULL;
    }

    while (*path) {
        char   name[11];
        size_t len = strcspn(path, "/");

        if (len == 0 || len > 10) return NULL;
        if (ent != (const DirEnt *)drive_base && !is_dir(ent)) return NULL; // Path goes through a file

        memcpy(name, path, len);
        name[len] = '\0';
    
        // at this point we have a Unix name (e.g. with . instead of / etc), convert
        // it at this stage.
        convert_unix_filename(name, conv_name);

        if ((ent = dir_lookup(ent, conv_name)) == NULL) return NULL;

        path += len;
        if (*path == '/') path++;
    }
    return ent;
}

// Read a directory. This is based on read_sjfs's scan_dir function
// but reads one entry at a time so the loop may be external to this
// function (and doesn't recurse). ent_no must be between 1 and 255.
const DirEnt *
mdfs_readdir(const DirEnt *dir, unsigned ent_no)
{
    const DirEnt  *obj;
    const DirEnt0 *de0;
    de0 = (const DirEnt0 *)get_data(dir, 0);

    if ((de0->bitmap[ent_no / 8] & (1 << (ent_no % 8))) == 0) {
        return NULL;
    }

    // Directory entries 64 bytes each so 16 of them per block
    obj = ((const DirEnt *)get_data(dir, ent_no / 16)) + (ent_no % 16);
    return obj;
}

// Number of 1K blocks allocated to an object, including indirect blocks.
// For a directory this is the directory's own blocks, not its contents.
unsigned
mdfs_count_blocks(const DirEnt *ent)
{
    unsigned       total = mdfs_filesystem_size();
    unsigned       count = 0;

    for (unsigned i = 0; i < 16; i++) {
        unsigned blockno = get16(ent->blocks[i]);
        if (blockno == 0 || blockno >= total) continue; // sparse, or corrupt

        count++; // a data block, or the indirect block itself

        if (ent->flags & 1) {
            const uint8_t *ptr = drive_base + blockno * 1024;
            for (unsigned j = 0; j < 512; j++) {
                unsigned data_blk = get16(ptr + j * 2);
                if (data_blk != 0 && data_blk < total) count++;
            }
        }
    }
    return count;
}

// note, level isn't really needed
static unsigned
mdfs_recursive_count_blocks_impl(const DirEnt *dir, int level)
{
    unsigned count = 0;

    for(unsigned i = 0; i < 256; i++) {
        const DirEnt *ent = mdfs_readdir(dir, i);
        if(!ent) continue;

        if(is_dir(ent)) count += mdfs_recursive_count_blocks_impl(ent, level + 1);
        else            count += mdfs_count_blocks(ent);
    }

    return count;
}

// Number of blocks used by a directory tree
unsigned
mdfs_recursive_count_blocks(const DirEnt *ent)
{
    // if we're passed NULL, start from the root
    if(ent == NULL) ent = (const DirEnt *)drive_base;

    if(is_dir(ent)) return mdfs_recursive_count_blocks_impl(ent, 0);

    // a file, so just count its blocks
    return mdfs_count_blocks(ent);
}

// Size of the filesystem
unsigned
mdfs_filesystem_size(void)
{
    return get16(drive_base + 0x62); // blocks on this disc
}

// Get special files/directories %PASSWORDS and %PRINTQ.
#define PASSWD_OFFSET   0x80
#define PRINTQ_OFFSET   0x1C0
const DirEnt *
mdfs_get_special(const char *name)
{
    int offset;
    if(!strcasecmp(name, "%passwords"))
        offset = PASSWD_OFFSET;
    else if(!strcasecmp(name, "%printq"))
        offset = PRINTQ_OFFSET;
    else
        return NULL;

    DirEnt *ent = (DirEnt *)(drive_base + offset);
    return ent;
}

// Convert Econet date/time format to unix seconds-since-1970 format.
// Time part is optional - if tp NULL, zero assumed
time_t
unix_date(const EcoDate *dp, const EcoTime *tp)
{
    struct tm tm;
    memset(&tm, 0, sizeof(tm));
    // Note tm_year is 1900-based, eco year is 1981-based
    tm.tm_year = (((dp->day & 0xe0) >> 1) | (dp->mth_yr >> 4)) + 81;
    tm.tm_mon  = (dp->mth_yr & 0x0f) - 1; // tm_mon is 0 for january
    tm.tm_mday = dp->day & 0x1f;
    if (tp) {
        tm.tm_hour = tp->hrs;
        tm.tm_min  = tp->mins;
    } else {
        tm.tm_hour = 0;
        tm.tm_min  = 0;
    }
    tm.tm_sec = 0;
    // printf("tm yr %u mon %u day %u ecoday %02x mthyr %02x time  %s", tm.tm_year, tm.tm_mon, tm.tm_mday, dp->day, dp->mth_yr,
    // asctime(&tm));
    return mktime(&tm);
}

// Convert MDFS access bits to RPi access bits
uint8_t
get_permissions(const DirEnt *ent)
{
    uint8_t pi_perm = 0;

    if (ent->access & ACCESS_LOCKED) pi_perm |= FS_PERM_L;
    if (ent->access & ACCESS_OWNER_W) pi_perm |= FS_PERM_OWN_W;
    if (ent->access & ACCESS_OWNER_R) pi_perm |= FS_PERM_OWN_R;
    if (ent->access & ACCESS_PUB_W) pi_perm |= FS_PERM_OTH_W;
    if (ent->access & ACCESS_PUB_R) pi_perm |= FS_PERM_OTH_R;

    return pi_perm;
}

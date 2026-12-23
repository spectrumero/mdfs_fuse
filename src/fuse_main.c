/*
;The MIT License
;
;Copyright (c) 2026 Dylan Smith
;
;Permission is hereby granted, free of charge, to any person obtaining a copy
;of this software and associated documentation files (the "Software"), to deal
;in the Software without restriction, including without limitation the rights
;to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
;copies of the Software, and to permit persons to whom the Software is
;furnished to do so, subject to the following conditions:
;
;The above copyright notice and this permission notice shall be included in
;all copies or substantial portions of the Software.
;
;THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
;IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
;FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
;AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
;LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
;OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
;THE SOFTWARE.
*/

//
// FUSE driver for SJ Research MDFS disk images
//

#define FUSE_USE_VERSION 31

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <fuse.h>

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <sys/mman.h>

#include "mdfs.h"

static int mmap_image(const char *path);

// standard filesystem operations
static int fuse_getattr(const char *path, struct stat *st, struct fuse_file_info *fi);
static int fuse_readdir(const char *path, void *buf, fuse_fill_dir_t filler, off_t offset, struct fuse_file_info *fi,
                        enum fuse_readdir_flags flags);
static int fuse_open(const char *path, struct fuse_file_info *fi);
static int fuse_read(const char *path, char *buf, size_t size, off_t offset, struct fuse_file_info *fi);
static int fuse_write(const char *path, const char *buf, size_t size, off_t offset, struct fuse_file_info *fi);
static int fuse_statfs(const char *path, struct statvfs *stbuf);

// Extended attributes
static int fuse_listxattr(const char *path, char *list, size_t size);
static int fuse_getxattr(const char *path, const char *name, char *value, size_t size);

// Supported extended attributes:
// These are as used by the econet pibridge server:
//  user.econet_birth
//  user.econet_exec
//  user.econet_homeof
//  user.econet_load
//  user.econet_owner
//  user.econet_perm
static char xattr_list[] =
    "user.econet_birth\0user.econet_exec\0user.econet_homeof\0user.econet_load\0user.econet_owner\0user.econet_perm\0"
    "user.mdfs_perm\0user.mdfs_accno";

static const struct fuse_operations fuse_ops = {.getattr   = fuse_getattr,
                                                .readdir   = fuse_readdir,
                                                .open      = fuse_open,
                                                .read      = fuse_read,
                                                .write     = fuse_write,
                                                .statfs    = fuse_statfs,
                                                .listxattr = fuse_listxattr,
                                                .getxattr  = fuse_getxattr};

static const uint8_t *mdfs_image = NULL;

// ----------------------------------------------------------
//
int
main(int argc, char **argv)
{
    int   i;
    char *devfile = NULL;

    // get the device or image filename and remove it from the arg list
    for (i = 1; i < argc && argv[i][0] == '-'; i++)
        ;
    if (i < argc) {
        devfile = argv[i];
        memcpy(&argv[i], &argv[i + 1], (argc - i) * sizeof(argv[0]));
        argc--;
    }

    if (devfile == NULL) {
        fprintf(stderr, "usage: %s <mdfs_image_file> <mountpoint> opts...\n", argv[0]);
        return -1;
    }

    int rc = mmap_image(devfile);
    if (rc >= 0) {
        // TODO: this works for a floppy image, but a hard drive in partitions
        // will need the pointer set to the right bit of the partition.
        set_drive_base(mdfs_image);
        rc = fuse_main(argc, argv, &fuse_ops, NULL);
    }

    return rc;
}

static int
mmap_image(const char *path)
{
    struct stat st;
    int         rc = stat(path, &st);

    if (rc < 0) {
        perror(path);
        return rc;
    }

    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        perror(path);
        return fd;
    }

    mdfs_image = mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (mdfs_image == MAP_FAILED) {
        perror("mmap");
        return -1;
    }

    return 0;
}

// =========================================================
// MDFS FUSE top level functions

/*
 * All callbacks follow the same convention: return 0 (or a byte count) on
 * success, or a NEGATIVE errno value on failure. Paths are relative to the
 * mount point and always start with '/'.
 */

/* stat(): describe a file or directory. Called constantly by the kernel. */
static int
fuse_getattr(const char *path, struct stat *st, struct fuse_file_info *fi)
{
    (void)fi;

    memset(st, 0, sizeof(*st));
    st->st_uid = getuid();
    st->st_gid = getgid();

    if (strcmp(path, "/") == 0) {
        st->st_mode  = S_IFDIR | 0555;
        st->st_nlink = 2;
        return 0;
    }

    const DirEnt *ent = mdfs_stat(path);
    if (ent) {
        if (is_dir(ent)) {
            st->st_mode = S_IFDIR | 0555;
            st->st_nlink = 2 + ent->u.dir.noof_ents;
            st->st_size = mdfs_count_blocks(ent) * 1024;
        } else {
            st->st_mode  = S_IFREG | 0444;
            st->st_nlink = 1;
            st->st_size = get24(ent->len);
        }

        // Set create/modify times
        // make last access and last modification the same (MDFS has only
        // modify time and create date)
        st->st_atim.tv_sec = unix_date(&ent->modified, &ent->mod_time);
        st->st_mtim.tv_sec = st->st_atim.tv_sec;
        st->st_ctim.tv_sec = unix_date(&ent->creation, NULL);

        return 0;
    }

    return -ENOENT;
}

/* Extended attributes: list extended attributes
   Fuse will ask for size=0 to get the length required */
static int
fuse_listxattr(const char *path, char *list, size_t size)
{
    const DirEnt *ent = mdfs_stat(path);
    if (!ent) return -ENOENT;

    size_t attrsz = sizeof(xattr_list);
    if (size == 0) return attrsz;
    else if (size < attrsz)
        return -ERANGE;

    memcpy(list, xattr_list, attrsz);
    return attrsz;
}

/* This could be more elegant */
static int
fuse_getxattr(const char *path, const char *name, char *value, size_t size)
{
    char          attrbuf[20];
    const DirEnt *ent = mdfs_stat(path);
    if (!ent) return -ENOENT;

    if (!strcmp(name, "user.econet_birth")) {
        sprintf(attrbuf, "%02X%02X000000", ent->creation.day, ent->creation.mth_yr);
    } else if (!strcmp(name, "user.econet_exec")) {
        if (is_dir(ent)) {
            strcpy(attrbuf, "00000000");
        } else {
            sprintf(attrbuf, "%08X", get32(ent->u.file.exec_addr));
        }
    } else if (!strcmp(name, "user.econet_homeof")) {
        // TODO: allow owner to be mapped
        strcpy(attrbuf, "0000");
    } else if (!strcmp(name, "user.econet_load")) {
        if (is_dir(ent)) {
            strcpy(attrbuf, "00000000");
        } else {
            sprintf(attrbuf, "%08X", get32(ent->u.file.load_addr));
        }
    } else if (!strcmp(name, "user.econet_owner")) {
        // TODO: allow owner to be mapped
        strcpy(attrbuf, "0000");

    } else if (!strcmp(name, "user.econet_perm")) {
        sprintf(attrbuf, "%02X", get_permissions(ent));
    } else if (!strcmp(name, "user.mdfs_perm")) {
        sprintf(attrbuf, "%02X", ent->access);
    } else if (!strcmp(name, "user.mdfs_accno")) {
        sprintf(attrbuf, "%02X", ent->acc_no);
    } else {
        return -ENODATA;
    }

    int attrsz = strlen(attrbuf);
    if (size == 0) return attrsz;
    else if (size < attrsz)
        return -ERANGE;

    memcpy(value, attrbuf, attrsz);

    return attrsz;
}

/* List a directory: call filler() once per entry, using bare names. */
static int
fuse_readdir(const char *path, void *buf, fuse_fill_dir_t filler, off_t offset, struct fuse_file_info *fi,
             enum fuse_readdir_flags flags)
{
    (void)offset;
    (void)fi;
    (void)flags;

    // Unixified filename buffer
    char namebuf[12];
    namebuf[11] = 0;

    const DirEnt *dir = mdfs_stat(path);
    if (!(dir->access & ACCESS_DIR)) return -ENOTDIR;

    // add "." and ".." entries
    filler(buf, ".", NULL, 0, 0);
    filler(buf, "..", NULL, 0, 0);

    for (unsigned i = 1; i < 256; i++) {
        const DirEnt *ent = mdfs_readdir(dir, i);
        if (!ent) continue;

        convert_acorn_filename(ent->name, namebuf);
        filler(buf, namebuf, NULL, 0, 0);
    }

    return 0;
}

/* open(): check the file exists and the requested access is allowed. */
static int
fuse_open(const char *path, struct fuse_file_info *fi)
{
    // TODO: currently, we only do read only so return EROFS (read only
    // filesystem) when a write is attempted
    if ((fi->flags & O_ACCMODE) != O_RDONLY) return -EROFS;

    const DirEnt *ent = mdfs_stat(path);
    if (ent == NULL) return -ENOENT;

    return 0;
}

/* read(): copy up to `size` bytes, starting at `offset`, into `buf`.
 * Returns the number of bytes copied; 0 means end of file. */
static int
fuse_read(const char *path, char *buf, size_t size, off_t offset, struct fuse_file_info *fi)
{
    (void)fi;

    const DirEnt *ent = mdfs_stat(path);
    if (ent == NULL) return -ENOENT;
    if (offset < 0) return -EINVAL;

    size_t len = (size_t)get24(ent->len);

    if ((size_t)offset >= len) return 0;

    if (size > len - (size_t)offset) size = len - (size_t)offset;

    // Get the 1024-byte block for this offset.
    unsigned blk_offset = offset >> 10;
    unsigned within_blk = offset & 0x3FF;
    int      remaining  = size;

    while (remaining > 0) {
        unsigned blk_remain = 1024 - within_blk;
        unsigned copy_size  = remaining > blk_remain ? blk_remain : remaining;

        const uint8_t *block = get_data(ent, blk_offset);
        memcpy(buf, block + within_blk, copy_size);

        within_blk  = 0;
        remaining  -= copy_size;
        blk_offset++;
        buf += 1024;
    }
    return (int)size;
}

static int
fuse_write(const char *path, const char *buf, size_t size, off_t offset, struct fuse_file_info *fi)
{
    return -EROFS;
}

/* Find the filesystem size */
static int
fuse_statfs(const char *path, struct statvfs *stbuf) 
{
    unsigned total = mdfs_filesystem_size();
    unsigned used = mdfs_recursive_count_blocks(NULL);

    const DirEnt *pwfile = mdfs_get_special("%passwords");
    const DirEnt *printq = mdfs_get_special("%printq");

    used += mdfs_count_blocks(pwfile);
    used += mdfs_recursive_count_blocks(printq);

    // account for block 0
    used++;

    stbuf->f_blocks = total;
    stbuf->f_bfree = total - used;
    stbuf->f_bavail = total - used;
    stbuf->f_bsize = 1024;
    stbuf->f_frsize = 1024;
    stbuf->f_namemax = 11;

    return 0;
}

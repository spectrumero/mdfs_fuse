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

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include <fuse.h>

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <sys/mman.h>

static int mmap_image(const char *path);

static int mdfs_getattr(const char *path, struct stat *st, struct fuse_file_info *fi);
static int mdfs_readdir(const char *path, void *buf, fuse_fill_dir_t filler,
                        off_t offset, struct fuse_file_info *fi,
                        enum fuse_readdir_flags flags);
static int mdfs_open(const char *path, struct fuse_file_info *fi);
static int mdfs_read(const char *path, char *buf, size_t size, off_t offset,
                     struct fuse_file_info *fi);


static const struct fuse_operations mdfs_ops = {
    .getattr = mdfs_getattr,
    .readdir = mdfs_readdir,
    .open    = mdfs_open,
    .read    = mdfs_read
};

static const uint8_t *mdfs_image = NULL;

// ----------------------------------------------------------
//
int 
main(int argc, char **argv) 
{
    int i;
    char *devfile = NULL;

    // get the device or image filename and remove it from the arg list
    for (i = 1; i < argc && argv[i][0] == '-'; i++);
    if (i < argc) {
        devfile = argv[i];
        memcpy(&argv[i], &argv[i+1], (argc-i) * sizeof(argv[0]));
        argc--;
    }

    if(devfile == NULL) {
        fprintf(stderr, "usage: %s <mdfs_image_file> <mountpoint> opts...\n", argv[0]);
        return -1;
    }

    int rc = mmap_image(devfile);
    if(rc >= 0) {
        rc = fuse_main(argc, argv, &mdfs_ops, NULL);
    }

    return rc;
}

static int
mmap_image(const char *path)
{
    struct stat st;
    int rc = stat(path, &st);

    if(rc < 0) {
        perror(path);
        return rc;
    }

    int fd = open(path, O_RDONLY);
    if(fd < 0) {
        perror(path);
        return fd;
    }

    mdfs_image = mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if(mdfs_image == MAP_FAILED) {
        perror("mmap");
        return -1;
    }

    return 0;
}

// =========================================================
// MDFS FUSE top level functions

static const char *const hello_path = "/hello.txt";
static const char *const hello_data = "Hello from FUSE!\n";

/*
 * All callbacks follow the same convention: return 0 (or a byte count) on
 * success, or a NEGATIVE errno value on failure. Paths are relative to the
 * mount point and always start with '/'.
 */

/* stat(): describe a file or directory. Called constantly by the kernel. */
static int mdfs_getattr(const char *path, struct stat *st,
                         struct fuse_file_info *fi)
{
    (void)fi;

    memset(st, 0, sizeof(*st));
    st->st_uid = getuid();
    st->st_gid = getgid();

    if (strcmp(path, "/") == 0) {
        st->st_mode = S_IFDIR | 0755;
        st->st_nlink = 2;
        return 0;
    }
    if (strcmp(path, hello_path) == 0) {
        st->st_mode = S_IFREG | 0444;
        st->st_nlink = 1;
        st->st_size = (off_t)strlen(hello_data);
        return 0;
    }
    return -ENOENT;
}

/* List a directory: call filler() once per entry, using bare names. */
static int mdfs_readdir(const char *path, void *buf, fuse_fill_dir_t filler,
                         off_t offset, struct fuse_file_info *fi,
                         enum fuse_readdir_flags flags)
{
    (void)offset;
    (void)fi;
    (void)flags;

    if (strcmp(path, "/") != 0)
        return -ENOENT;

    filler(buf, ".", NULL, 0, 0);
    filler(buf, "..", NULL, 0, 0);
    filler(buf, hello_path + 1, NULL, 0, 0); /* +1 skips the leading '/' */
    return 0;
}

/* open(): check the file exists and the requested access is allowed. */
static int mdfs_open(const char *path, struct fuse_file_info *fi)
{
    if (strcmp(path, hello_path) != 0)
        return -ENOENT;
    if ((fi->flags & O_ACCMODE) != O_RDONLY)
        return -EACCES;
    return 0;
}

/* read(): copy up to `size` bytes, starting at `offset`, into `buf`.
 * Returns the number of bytes copied; 0 means end of file. */
static int mdfs_read(const char *path, char *buf, size_t size, off_t offset,
                      struct fuse_file_info *fi)
{
    (void)fi;

    if (strcmp(path, hello_path) != 0)
        return -ENOENT;

    size_t len = strlen(hello_data);
    if (offset < 0)
        return -EINVAL;
    if ((size_t)offset >= len)
        return 0;
    if (size > len - (size_t)offset)
        size = len - (size_t)offset;

    memcpy(buf, hello_data + offset, size);
    return (int)size;
}

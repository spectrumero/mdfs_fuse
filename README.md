# MDFS FUSE: A Fuse driver for SJ Research disk images

FUSE (Filesystem in User Space) is a convenient way of making new filesystems.
It's supported by Linux, the BSDs, Windows and some of the legacy Unixes.

In the 80s, SJ Research made fileservers for Acorn Econet networks. They had
their own filesystem which had a number of advances over the Acorn ones such
as ADFS. As well as being able to store more files in a directory, the filesystem
also supports a number of extra attributes such as file permissions and ownership
that you may need on a multi user network. The MDFS was probably the most
popular version of the file server. It supports hard discs and floppy discs.

This FUSE driver supports filesystem images from these fileservers.

The code to read filesystem images was derived from Andrew Gordon's `read_sjfs`
project ( see <https://github.com/arg08/read_sjfs> ), without which this would
not have been possible without a lot of extra reverse engineering effort.

## Features

* Mounts an MDFS disc image as just another filesystem on your computer.
* Presents Acorn metadata and MDFS metadata as extended attributes, compatible
with the Raspberry PiBridge econet server (so you should just be able to
mount an MDFS image, then serve it on your econet network with the RPi)

## Limitations

* Currently, read-only.
* I don't have any hard disc images, so at the moment there's no partition support.
The image must be the bare filesystem (floppy images work out the box).
* There's probably some bugs I've not found. (Note none should damage a filesystem
image as they are opened read-only and mmap'd).
* Probably won't work on operating systems that don't support extended attributes
or an mmap that works like the one on Linux.
* Will need better command line options once more features get added.
* Case sensitive. (Acorn systems preserve case but aren't case sensitive).
* Doesn't yet map MDFS account numbers to Raspberry PiBridge user ids.
* statfs should probably cache the results rather than doing a recursive block count
every time it gets called (e.g. by `df`, which might make it a bit slow with a real
SCSI disc from back in the day).

## Building

Requires: libfuse3. On Debian based systems you can `apt install libfuse3-dev`.
For the packages needed for general builds (cmake, make, the compiler, etc), 
you can `apt install build-essential`.

Build with `cmake -B build` followed by `cmake --build build` (or go into the build
directory and run make).

### Building (and installing) a Debian package

This is also done using `cmake`:

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target package
sudo apt install ./build/mdfs-fuse_1.0.0_amd64.deb
```

(Replace amd64 with your architecture, of course, for example if you did the build on
a Raspberry Pi).

## Running

Run `build/mdfs_fuse <image_file> <mount_point> <opts>`, for example:

```
build/mdfs_fuse somedisc.img /mnt -f
```

(the `-f` flag makes it run in the foreground, you can omit this).

To unmount the filesystem run `fusermount -u <mount_point>`.

## Acorn metadata

To list Acorn file attributes, use the `getfattr` tool. You may need to install
this (on Debian systems, `apt install attr`). For example, if you want to list
all the attributes of the file named `TELETEXT` you can run
`getfattr -d -m '' TELETEXT`. The output will look like this:

```
$ getfattr -d -m '' TELETEXT
# file: TELETEXT
user.econet_birth="1176000000"
user.econet_exec="000032E4"
user.econet_homeof="0000"
user.econet_load="00002400"
user.econet_owner="0000"
user.econet_perm="15"
user.mdfs_accno="00"
user.mdfs_perm="15"
```

The `user.econet` attributes are used by the Raspberry PiBridge to provide
file permissions, load and exec addresses etc. The `user.mdfs` attributes aren't
yet used by anything, but show the original filesystem values.

MDFS file permissions are a 2 digit (8 bit) value. The attrs show it as a hex
value. The bits are:

```
ACCESS_MULT     0x80
ACCESS_PRIV     0x40
ACCESS_DIR      0x20
ACCESS_LOCKED   0x10
ACCESS_OWNER_W  0x08
ACCESS_OWNER_R  0x04
ACCESS_PUB_W    0x02
ACCESS_PUB_R    0x01
```

For the `user.econet_perm` the MDFS perms are mapped onto the following values
(values not supported by the PiBridge are ignored):

```
FS_PERM_OTH_W   0x20 (ACCESS_PUB_W)
FS_PERM_OTH_R   0x10 (ACCESS_PUB_R)
FS_PERM_L       0x04 (ACCESS_LOCKED)
FS_PERM_OWN_W   0x02 (ACCESS_OWNER_W)
FS_PERM_OWN_R   0x01 (ACCESS_OWNER_R)
```


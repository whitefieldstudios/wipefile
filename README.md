# wipefile

A command-line tool that overwrites a file's contents with zero bytes, renames it to a random string to hide the original name, and then deletes it. You can also wipe just parts of a file (the beginning, the end, or ranges in the middle) and keep the file afterward.

> **Warning:** This tool permanently destroys data. Use `-n` (dry run) first to check what will happen. Use it at your own risk. White Field Studios is not responsible for any data loss.

## Building

You need a C++17 compiler (for `std::filesystem`).

```sh
# macOS / Linux
c++ -std=c++17 -O2 -o wipefile wipefile.cpp

# Windows (MSVC) - linking setargv.obj turns on wildcard expansion
cl /std:c++17 /O2 /EHsc wipefile.cpp setargv.obj

# Windows (MinGW)
g++ -std=c++17 -O2 -o wipefile.exe wipefile.cpp
```

## Usage

```
wipefile <filename1> [filename2 ...]
wipefile -k <filename1> [filename2 ...]
wipefile -w <options> <filename1> [filename2 ...]
wipefile -n <filename1> [filename2 ...]
wipefile --help | -h | /?
```

With no flags, the entire file is zeroed, renamed to a random name, and deleted. You can combine flags, for example `wipefile -n -w B,E -k file.bin`.

### Global flags

| Flag | Meaning |
|------|---------|
| `-k` | Keep the file. The file is neither renamed nor deleted, even if the `-w` options say otherwise. |
| `-n`, `--dry-run` | Show what would be done without changing anything. Each file is still opened for read/write, so missing files and permission problems are reported, but no bytes are written and nothing is renamed or deleted. |
| `-w <options>` | Wipe only certain parts of the file (see below). |
| `-h`, `--help`, `/?` | Show help. |

### `-w` standard syntax: `beg,end,del`

Three comma-separated integers, with no spaces:

- `beg`: the number of zero bytes to write at the beginning. `-1` means the entire file.
- `end`: the number of zero bytes to write at the end. This is ignored if `beg` is `-1`.
- `del`: `1` deletes the file after wiping, `0` keeps it.

### `-w` letter syntax

Letters are case-insensitive and separated by commas:

| Option | Meaning |
|--------|---------|
| `B#` | Zero `#` bytes at the beginning (default 1024). |
| `E#` | Zero `#` bytes at the end (default 1024). |
| `M#,#` | Zero a range in the middle. The first number is the 1-based start position. The second is the length (default 1024). `M` with no numbers centers a 1024-byte wipe in the file. You can repeat it, for example `M10,20,M100,50`. |
| `K` | Keep the file. Without `K`, the file is deleted. |

## Examples

```sh
wipefile data.bin                    # zero the whole file, scramble its name, delete it
wipefile -k data.bin                 # zero the whole file but keep it
wipefile -w B,E file1.txt file2.txt  # zero the first and last 1024 bytes of each file, then delete them
wipefile -w M40,20 -k text.txt       # zero 20 bytes starting at position 40, keep the file
wipefile -n *.log                    # preview what would happen to each matching file
```

## Wildcards

`wipefile` does not expand wildcards itself:

- **macOS / Linux:** the shell expands `*.log` before the program runs, so wildcards work.
- **Windows MSVC builds:** wildcards only work if the program is linked with `setargv.obj` (see Building).
- **Windows MinGW builds:** usually expand wildcards by default.

A wildcard can match more files than you expect, so run `wipefile -n <pattern>` first.

## Exit code

The exit code is `0` if every file succeeded and `1` if any error occurred. If one file fails, the remaining files are still processed.

## wipefolder

`wipefolder` is a companion tool that does the same thing to a whole folder. Every file in the folder and its subfolders is zeroed, renamed to a random string, and deleted. The emptied folders are then renamed and deleted too.

Every parameter must be a folder. To wipe a single file, use `wipefile`.

### Building wipefolder

```sh
# macOS / Linux
c++ -std=c++17 -O2 -o wipefolder wipefolder.cpp

# Windows (MSVC)
cl /std:c++17 /O2 /EHsc wipefolder.cpp setargv.obj

# Windows (MinGW)
g++ -std=c++17 -O2 -o wipefolder.exe wipefolder.cpp
```

### Using wipefolder

```sh
wipefolder -n OldStuff            # preview what would happen, change nothing
wipefolder OldStuff               # wipe and delete the folder and everything in it
wipefolder -k OldStuff            # zero every file, but keep the files and folders
wipefolder -w B,E Folder1 Folder2 # zero the first and last 1024 bytes of every file, then delete it all
```

The `-k`, `-n`, `-w`, and help flags work as they do in `wipefile`. The `-w` options apply to each file separately, and the keep/delete setting covers the folders as well as the files. There is one additional flag:

| Flag | Meaning |
|------|---------|
| `-y`, `--yes` | Do not ask for confirmation (for use in scripts). |

### Safety

- **Confirmation:** before changing anything, `wipefolder` shows each folder's full path, file count, and size. You must type `yes` to continue.
- **Protected folders:** it refuses to wipe the root folder, your home folder, the current folder, or any folder that contains your home folder or the current folder.
- **Symbolic links:** links inside the folder are never followed. The link is deleted, but what it points to is not touched.
- **Errors:** a file that cannot be wiped is not deleted, and neither are the folders that contain it. The remaining files are still processed.

The exit code is `0` on success and `1` if any error occurred or you did not confirm.

The limitations below also apply to `wipefolder`. In addition, a drive mounted inside the folder is wiped along with it, and a file that has a hard link elsewhere is zeroed there too.

## Limitations

- The tool makes one pass of zeros. On SSDs, copy-on-write filesystems (APFS, Btrfs, ZFS), journaling filesystems, and files covered by snapshots or backups, earlier copies of the data may still exist somewhere on the device.
- Renaming hides the original filename in the directory entry, but it does not erase every copy of the filename the filesystem may keep (for example in its journal).

## License

MIT. See the header of `wipefile.cpp`.

# MD4C source

Fixed version: mity/md4c `release-0.5.2`, MIT License (see LICENSE.md).

- https://github.com/mity/md4c/tree/release-0.5.2
- https://raw.githubusercontent.com/mity/md4c/release-0.5.2/src/md4c.c
- https://raw.githubusercontent.com/mity/md4c/release-0.5.2/src/md4c.h

Local changes: Initialize `label_contents_line_index` to 0, handle ESP-IDF 5.5.4 / GCC 14
There is a maybe-uninitialized build error. The memory allocation redirection is located at the parent level `md4c_psram.c`.
The ESP-IDF API is not coupled with the original parser.

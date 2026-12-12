/*
 * te/file.h - documents to and from files, for the editors that share te
 * (ttrcode, ttre). Saving writes a new file next to the old one and
 * renames it over it, so a full disk never leaves half a file; the old
 * file's permissions are kept, and a symbolic link is written through.
 */
#ifndef TE_FILE_H
#define TE_FILE_H

#include "document.h"

#include <time.h>

namespace te {

/* The file into the document (empty when it does not exist: ENOENT is
 * returned and the document is empty). 0 or an errno value; *mtime, if
 * given, gets the file's modification time. The file is read in one
 * buffer that the document keeps (no copy per line). A UTF-8 byte order
 * mark is taken off, and UTF-16 with its mark becomes UTF-8; the
 * document's encoding() says which, and save_file() writes it back so. */
int load_file(Document& doc, const char* path, time_t* mtime);
/* 0 or an errno value; on success the document is marked saved. */
int save_file(Document& doc, const char* path, time_t* mtime);

/* The whole file, malloc'd (with a 0 after its *n bytes). 0 or an errno
 * value. */
int read_file(const char* path, char** data, size_t* n, time_t* mtime);
/* Not text: a 0 byte in the first 8,000, unless it starts with a UTF-16
 * byte order mark (as git and GNU diff decide). */
bool looks_binary(const char* data, size_t n);

} /* namespace te */

#endif

// =====================================================================
//  src/libhobbycad/hobbycad/working_dir.h — the process's working directory
// =====================================================================
//
//  std::filesystem::current_path() without the macOS 11 failure: Big
//  Sur's system libc++ sizes its getcwd() buffer from
//  pathconf(".", _PC_PATH_MAX), and on a network share (NFS) that call
//  fails, leaving a 1-byte buffer that getcwd() then writes the whole
//  path into. A front end reading the directory for a prompt crashed the
//  moment it was started from such a share. This asks getcwd() itself,
//  into a buffer it grows, and falls back to std::filesystem elsewhere.
//
//  Part of libhobbycad.
//  SPDX-License-Identifier: GPL-3.0-only
//
// =====================================================================

#ifndef HOBBYCAD_WORKING_DIR_H
#define HOBBYCAD_WORKING_DIR_H

#include "core.h"

#include <string>

namespace hobbycad {

/// The current working directory, or empty when it cannot be read (it was
/// removed, or a parent is unreadable).
HOBBYCAD_EXPORT std::string currentDirectory();

}  // namespace hobbycad

#endif  // HOBBYCAD_WORKING_DIR_H

#pragma once

#include <glib.h>

#include <string>

struct SyncResult {
    int bookmarks_added = 0;
    int pins_added = 0;
    int history_added = 0;
    int history_merged = 0;
    bool settings_applied = false;
};

// Exports bookmarks, pins, history, tombstones and (optionally) settings to a
// JSON file. With include_settings false the existing settings block is kept
// verbatim so an opting-out machine never publishes its own settings.
bool sync_write_file(const gchar *path, bool include_settings, std::string *error);

// Called synchronously after a committed batch. Counts are array entries
// processed, including skipped entries. Callbacks must not reenter sync.
using SyncProgressCallback = void (*)(const gchar *phase, int done, int total, gpointer user_data);

// Merges a JSON file into the current profile. Existing local entries win for
// conflicting titles; history keeps the newest visit time and highest count.
bool sync_merge_file(const gchar *path, bool include_settings, SyncResult *result, std::string *error,
                     SyncProgressCallback progress = nullptr, gpointer progress_data = nullptr);

// Merges <folder>/kite-sync.json (when present) and writes the merged result
// back to the same file. The folder is created if needed.
bool sync_run(const gchar *folder, bool include_settings, SyncResult *result, std::string *error,
                     SyncProgressCallback progress = nullptr, gpointer progress_data = nullptr);

const gchar *sync_file_name();

#pragma once

enum class MigrationStatus { Unavailable, Offered, Deferred, DeferredInterrupted, Interrupted, Complete, Error };
MigrationStatus storageMigrationStatus();
bool deferStorageMigration();

struct MigrationProgress {
  unsigned copied = 0;
  unsigned kept = 0;
};
using MigrationCheckpoint = bool (*)(void*, const MigrationProgress&, const char* folder);
// Exclusive access required. A false checkpoint pauses between files.
bool migrateLegacyStorage(MigrationProgress& progress, MigrationCheckpoint checkpoint, void* context);

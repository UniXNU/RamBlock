// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>

// The pages of a disk in memory, from 1 MiB runs of the kernel's data heaps: as one zone element a page, a full disk of 2 GiB exhausts
// the part of the zone map that the kernel gives them, and the next allocation there panics. Where the kernel has a shared data heap
// (xnu-12377), the runs alternate between the two heaps until one refuses a run, and then come from the other until it refuses too:
// with a large boot window one heap alone has too few addresses for the disk. The caller serializes.
struct RamPagePool {
  static constexpr uint64_t kRunBytes = 1 << 20;
  struct Run { Run *next; uint8_t *bytes; bool shared; } *runs = nullptr;
  uint64_t used = kRunBytes;   // of the first run
  bool refused = false;        // a heap refused a run: stay with the heap of the last run
  static uint8_t *take(bool shared) {
#ifdef IONewZeroDataShareable
    if (shared) return static_cast<uint8_t *>(IOMallocZeroDataShareable(kRunBytes));
#else
    if (shared) return nullptr;
#endif
    return static_cast<uint8_t *>(IOMallocZeroData(kRunBytes));
  }
  static void give(uint8_t *bytes, bool shared) {
#ifdef IONewZeroDataShareable
    if (shared) { IOFreeDataShareable(bytes, kRunBytes); return; }
#else
    (void)shared;
#endif
    IOFreeData(bytes, kRunBytes);
  }
  uint8_t *allocate() {
    if (used == kRunBytes) {
      Run *run = static_cast<Run *>(IOMalloc(sizeof(Run)));
      if (!run) return nullptr;
      bool shared = runs && (refused ? runs->shared : !runs->shared);
      uint8_t *bytes = take(shared);
      if (!bytes) { refused = true; bytes = take(shared = !shared); }
      if (!bytes) { IOFree(run, sizeof(Run)); return nullptr; }
      *run = { runs, bytes, shared };
      runs = run; used = 0;
    }
    uint8_t *page = runs->bytes + used;
    used += 4096;
    return page;
  }
  void release() {
    while (Run *run = runs) {
      runs = run->next;
      give(run->bytes, run->shared);
      IOFree(run, sizeof(Run));
    }
    used = kRunBytes;
    refused = false;
  }
};

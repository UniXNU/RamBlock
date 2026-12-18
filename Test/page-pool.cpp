// SPDX-License-Identifier: BSD-2-Clause-Patent
// Build twice: plain (xnu-10063, one data heap) and with -DSHARED_HEAP (xnu-12377, the shared data heap as well).
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <utility>
#include <vector>
static std::map<void *, std::pair<char, uint64_t>> live;
static int failAfter = -1, refusals = 0;
static char refuse = 0;
static void *hostTake(uint64_t n, char heap) {
  if (heap == refuse) { ++refusals; return nullptr; }
  if (failAfter == 0) return nullptr;
  if (failAfter > 0) --failAfter;
  void *p = calloc(1, n); live[p] = {heap, n}; return p;
}
static void hostGive(void *p, char heap, uint64_t n) {
  assert(live.count(p) && live[p] == std::make_pair(heap, n));
  live.erase(p); free(p);
}
#define IOMalloc(n) hostTake(n, 'm')
#define IOFree(p, n) hostGive(p, 'm', n)
#define IOMallocZeroData(n) hostTake(n, 'p')
#define IOFreeData(p, n) hostGive(p, 'p', n)
#ifdef SHARED_HEAP
#define IONewZeroDataShareable(type, count) static_cast<type *>(IOMallocZeroDataShareable(sizeof(type) * (count)))
#define IOMallocZeroDataShareable(n) hostTake(n, 's')
#define IOFreeDataShareable(p, n) hostGive(p, 's', n)
#endif
#include "../PagePool.h"
static int count(char heap) { int n = 0; for (auto &e : live) n += e.second.first == heap; return n; }
#ifdef SHARED_HEAP
static void nextRun(RamPagePool &pool) {
  for (uint64_t i = 0; i < RamPagePool::kRunBytes / 4096; ++i) assert(pool.allocate());
}
// The next run would come from `failed`: it refuses once, `other` serves every run until it refuses too, then `failed` again.
static void refusal(char failed, char other) {
  RamPagePool pool;
  nextRun(pool);
  if (failed == 'p') nextRun(pool);
  refuse = failed; refusals = 0;
  const int served = count(other);
  nextRun(pool); nextRun(pool); nextRun(pool);
  assert(refusals == 1 && count(other) == served + 3);
  refuse = other;
  const int back = count(failed);
  nextRun(pool); nextRun(pool);
  assert(refusals == 2 && count(failed) == back + 2);
  refuse = 0;
  pool.release();
  assert(live.empty());
}
#endif
int main() {
  RamPagePool pool;
  std::vector<uint64_t *> pages;
  for (uint64_t i = 0; i < 64 * 256; ++i) {
    uint64_t *page = reinterpret_cast<uint64_t *>(pool.allocate());
    assert(page);
    for (int word = 0; word < 512; ++word) { assert(!page[word]); page[word] = i + 1; }
    pages.push_back(page);
  }
  for (uint64_t i = 0; i < pages.size(); ++i) assert(pages[i][0] == i + 1 && pages[i][511] == i + 1);
#ifdef SHARED_HEAP
  assert(count('p') == 32 && count('s') == 32);
#else
  assert(count('p') == 64 && count('s') == 0);
#endif
  for (int i : {0, 1}) {   // a run fails without its record, then without its pages: nothing is kept
    failAfter = i;
    assert(!pool.allocate() && count('m') == 64);
  }
  failAfter = -1;
  assert(pool.allocate());
  pool.release();
  assert(live.empty());
#ifdef SHARED_HEAP
  refusal('p', 's');
  refusal('s', 'p');
#endif
  puts("page-pool: ok");
}

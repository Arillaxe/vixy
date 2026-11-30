#include <core/arena_allocator.hpp>
#include <algorithm>
#include <assert.h>

ArenaAllocator::ArenaAllocator(uint32_t size)
    : capacity(size), freeBytes(size)
{
  if (size > 0)
    freeRanges.push_back({0, size});
}

bool ArenaAllocator::allocate(uint32_t size, uint32_t &offset)
{
  assert(size != 0);

  size_t best = freeRanges.size();

  for (size_t i = 0; i < freeRanges.size(); ++i)
  {
    const uint32_t rangeSize = freeRanges[i].size;

    if (rangeSize < size || (best != freeRanges.size() && rangeSize >= freeRanges[best].size))
      continue;

    best = i;

    if (rangeSize == size)
      break;
  }

  if (best == freeRanges.size())
    return false;

  FreeRange &range = freeRanges[best];
  offset = range.offset;

  range.offset += size;
  range.size -= size;

  if (range.size == 0)
    freeRanges.erase(freeRanges.begin() + best);

  freeBytes -= size;

  return true;
}

uint32_t ArenaAllocator::getLargestFreeRange() const
{
  uint32_t largest = 0;

  for (const FreeRange &range : freeRanges)
    largest = std::max(largest, range.size);

  return largest;
}

void ArenaAllocator::free(uint32_t offset, uint32_t size)
{
  assert(size != 0);
  assert(size <= capacity - freeBytes);

  freeBytes += size;

  auto next = std::lower_bound(
      freeRanges.begin(),
      freeRanges.end(),
      offset,
      [](const FreeRange &range, uint32_t value)
      {
        return range.offset < value;
      });

  bool mergePrev = false;
  bool mergeNext = false;

  if (next != freeRanges.begin())
  {
    const FreeRange &prev = *(next - 1);
    assert(prev.offset + prev.size <= offset);
    mergePrev = prev.offset + prev.size == offset;
  }

  if (next != freeRanges.end())
  {
    assert(offset + size <= next->offset);
    mergeNext = offset + size == next->offset;
  }

  if (mergePrev && mergeNext)
  {
    (next - 1)->size += size + next->size;
    freeRanges.erase(next);
  }
  else if (mergePrev)
  {
    (next - 1)->size += size;
  }
  else if (mergeNext)
  {
    next->offset = offset;
    next->size += size;
  }
  else
  {
    freeRanges.insert(next, {offset, size});
  }
}

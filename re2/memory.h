// Copyright 2026 The RE2 Authors.  All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

#ifndef RE2_MEMORY_H_
#define RE2_MEMORY_H_

#include <stddef.h>

#include <new>

namespace re2 {

struct MemoryAllocator {
  void* (*allocate)(void* opaque, size_t size) = nullptr;
  void (*deallocate)(void* opaque, void* ptr, size_t size) = nullptr;
  void* opaque = nullptr;

  void* Allocate(size_t size) const {
    if (allocate == nullptr)
      return ::operator new(size);
    void* p = allocate(opaque, size);
    if (p == nullptr)
      throw std::bad_alloc();
    return p;
  }

  void Deallocate(void* ptr, size_t size) const {
    if (deallocate == nullptr) {
      ::operator delete(ptr, size);
      return;
    }
    deallocate(opaque, ptr, size);
  }
};

}  // namespace re2

#endif  // RE2_MEMORY_H_

#pragma once

#include "thread.h"

namespace dxvk {

  // Win32 Vulkan WSI may SendMessage to the window thread from a worker.
  // A plain condition-variable wait on that window thread deadlocks the worker.
  template<typename Condition, typename Lock, typename Predicate>
  void waitWithWindowMessages(Condition& condition, Lock& lock, Predicate pred) {
#ifdef _WIN32
    while (!pred()) {
      condition.wait_for(lock, std::chrono::milliseconds(8));
      // Never run a window procedure with the synchronization mutex held.
      lock.unlock();
      MSG message;
      // Only service synchronous sends. Leave posted input, resize, close and
      // WM_QUIT for the editor loop to avoid re-entering rendering or teardown.
      PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
      lock.lock();
    }
#else
    condition.wait(lock, pred);
#endif
  }

}

//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The one mutex Argus uses, annotated so that clang's -Wthread-safety checks every guarded
// member. Nothing else in the tree names std::mutex or a std lock (the IoC check enforces it).

#include <condition_variable>
#include <mutex>

#if defined(__clang__)
#define ARGUS_TSA(x) __attribute__((x))
#else
#define ARGUS_TSA(x)
#endif

#define ARGUS_CAPABILITY(x) ARGUS_TSA(capability(x))
#define ARGUS_SCOPED_CAPABILITY ARGUS_TSA(scoped_lockable)
#define ARGUS_GUARDED_BY(x) ARGUS_TSA(guarded_by(x))
#define ARGUS_REQUIRES(...) ARGUS_TSA(requires_capability(__VA_ARGS__))
#define ARGUS_ACQUIRE(...) ARGUS_TSA(acquire_capability(__VA_ARGS__))
#define ARGUS_RELEASE(...) ARGUS_TSA(release_capability(__VA_ARGS__))
#define ARGUS_EXCLUDES(...) ARGUS_TSA(locks_excluded(__VA_ARGS__))

namespace argus::core {

class ARGUS_CAPABILITY("mutex") Mutex {
 public:
  void lock() ARGUS_ACQUIRE() { _mutex.lock(); }
  void unlock() ARGUS_RELEASE() { _mutex.unlock(); }
  std::mutex& native() { return _mutex; }

 private:
  std::mutex _mutex;
};

class ARGUS_SCOPED_CAPABILITY Lock {
 public:
  explicit Lock(Mutex& mutex) ARGUS_ACQUIRE(mutex) : _mutex(mutex) { _mutex.lock(); }
  ~Lock() ARGUS_RELEASE() { _mutex.unlock(); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;

 private:
  Mutex& _mutex;
};

// A condition variable over Mutex. wait() is called with the mutex held, through a Lock.
class Condition {
 public:
  template <typename Predicate>
  void wait(Mutex& mutex, Predicate ready) ARGUS_REQUIRES(mutex) {
    std::unique_lock<std::mutex> native(mutex.native(), std::adopt_lock);
    _condition.wait(native, ready);
    native.release();
  }
  void notify_all() { _condition.notify_all(); }

 private:
  std::condition_variable _condition;
};

}  // namespace argus::core

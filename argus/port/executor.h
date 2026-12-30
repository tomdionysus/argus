//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The work executor port: runs tasks off the caller's thread. The real one is a fixed pool of
// threads with a bounded queue; the fake runs each task inline when it is posted.
//
// Waits: post() waits while the queue is full. run_each() waits for its own tasks, which is as
// long as they take: what it is given must do bounded work, and it is never called from a task.
// A query uses neither; the indexer does.

#include <cstddef>
#include <functional>

namespace argus::port {

class Executor {
 public:
  virtual ~Executor() = default;
  virtual void post(std::function<void()> task) = 0;
  // Runs task(worker) once for each worker, 0 to width() - 1, side by side, and returns when every
  // one has returned. No two calls with the same worker overlap.
  virtual void run_each(const std::function<void(std::size_t)>& task) = 0;
  // How many tasks can run at once; the indexer splits its work by this.
  virtual std::size_t width() const = 0;
};

}  // namespace argus::port

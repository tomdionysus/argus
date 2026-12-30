//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// The clock port. steady() measures deadlines and durations; wall() dates what is shown to a
// person, such as a commit's age; utc_offset() says where that person's day begins.

#include <chrono>
#include <cstdint>

namespace argus::port {

class Clock {
 public:
  virtual ~Clock() = default;
  virtual std::chrono::nanoseconds steady() const = 0;
  virtual std::int64_t wall_seconds() const = 0;
  // Seconds east of UTC of the local zone at that wall time.
  virtual std::int64_t utc_offset(std::int64_t wall_seconds) const = 0;
};

}  // namespace argus::port

#pragma once

#include "frames/frame.hpp"

namespace gateway {

// Where thermal frames come from. Service code uses only this interface and
// gets an instance from make_frame_source().
class FrameSource {
 public:
  FrameSource() = default;
  FrameSource(const FrameSource&) = delete;
  FrameSource& operator=(const FrameSource&) = delete;
  virtual ~FrameSource() = default;

  // Fills `frame` with the next image. Returns false if there is none, e.g.
  // after a sensor error; the content of `frame` is then unspecified.
  //
  // A sensor may block until its data is ready. A simulated source returns
  // immediately, so a real-time caller waits until `frame.timestamp` has passed.
  [[nodiscard]] virtual bool read(Frame& frame) = 0;

  [[nodiscard]] virtual double rate_hz() const = 0;
};

}  // namespace gateway

#pragma once

#include <functional>

namespace Host::Render {

// Runs `body` as the window's frame runs its update and its render: inside an autorelease pool
// (Platform/MacOS/App.mm, frame()). What Metal's calls make and drop (a load's texture descriptors) goes at the
// end of the body. The loop of ZOMBI's offscreen runs (--front-end-play, the benchmark, the regression renders)
// has no window around it, so it asks for the pool here.
void inFramePool(const std::function<void()>& body);

}  // namespace Host::Render

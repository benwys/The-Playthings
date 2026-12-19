#pragma once

#include "capture.h"

namespace fpp::df53 {

void observeMap(Session& session);
VisibleScene captureMap(Session& session, Coord player);

} // namespace fpp::df53

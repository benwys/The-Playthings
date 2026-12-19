#pragma once

#include "scene.h"

#include <iosfwd>

namespace fpp {

// Local replay data only. Session identifiers, region and map origin are stripped.
void writeScene(std::ostream& out, const VisibleScene& scene);
VisibleScene readScene(std::istream& in);

} // namespace fpp

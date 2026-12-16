#pragma once

#include "Gear/Math/Math.h"

namespace coop { class Session; }
namespace LyN::FIRe { class Player; }
namespace Host::Tools { class CoopLobby; }

namespace Host::Overlay {
void updateCoopHud(LyN::FIRe::Player& hud, const coop::Session* session, const Gear::Mat4& view,
                   const Tools::CoopLobby& lobby);
}

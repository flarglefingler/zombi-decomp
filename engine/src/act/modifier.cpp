#include "act/modifier.h"

#include "obj/game_object.h"
#include "skl/modifier.h"

namespace act {

void Modifier::apply(f32) {
    obj::GameObject& o = *owner();
    if (auto* s = static_cast<skl::Modifier*>(o.modifier(skl::kComponent, 0))) s->poseReset();
}

}  // namespace act

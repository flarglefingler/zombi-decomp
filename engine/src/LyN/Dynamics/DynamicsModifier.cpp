#include "Dynamics/DynamicsModifier.h"

#include <algorithm>

#include "CollisionObject/COB.h"
#include "Gear/Logging/Log.h"
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

namespace LyN::Dynamics {

namespace {

// The owner's hierarchy as BasicApply sees it (zd_OBJ_CreateHierarchy 0x62ED80, 0x62F1D0)
class OwnerHierarchy final : public ObjectLayer {
public:
    explicit OwnerHierarchy(LyN::Objects::GameObject& owner) : owner_(owner) {}

    bool hasFather() const override { return owner_.father != nullptr; }

    bool inRange(const LyN::CollisionObject::Instance& cob) const override {
        // A COB the world runs is its object's, with the sectors it is in now; the others' are the
        // scene's
        if (LyN::Objects::GameObject* o = objectOf(cob)) return o->world().sectorsActive(o->sectors, o->control);

        // (the scene keeps the file's control flags; 0x602FE0 reads the object's run-time ones, whose
        // 0x40000, "active whatever the sectors", 0x632250 sets from the file's 0x20000)
        return owner_.world().sectorsActive(cob.sectors, (cob.controlFlags & 0x20000u) ? 0x40000u : 0u);
    }

    bool isFather(const LyN::CollisionObject::Instance& cob) const override {
        return owner_.father && objectOf(cob) == owner_.father;
    }

    void groundOn(const LyN::CollisionObject::Instance& cob, bool parents) override {
        if (!parents) {
            // 0x62F1D0(0): out of its father's children, where it is
            if (owner_.father) owner_.fatherSet(nullptr);
            return;
        }

        LyN::Objects::GameObject* father = objectOf(cob);
        if (!father || father == &owner_ || father == owner_.father) return;

        // 0x62ED80 / 0x62F1D0: the COB's object becomes the father and the owner keeps its place:
        // its local is its matrix in the father's space (0x62EC80)
        owner_.fatherSet(father);
        owner_.hierarchyLocal = LyN::Math::mul(owner_.matrix, LyN::Math::invertAffine(father->matrix));
    }

private:
    // The COB modifier's object: a COB the engine's world runs (a lift, a door) has its instance
    // linked to its modifier; a level COB that no object runs has none to parent to [I]
    static LyN::Objects::GameObject* objectOf(const LyN::CollisionObject::Instance& cob) {
        LyN::Objects::Modifier* m = LyN::Objects::Modifier::from(reinterpret_cast<MDF*>(cob.modifier));
        return m ? m->owner() : nullptr;
    }

    LyN::Objects::GameObject& owner_;
};

}  // namespace

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 dynKey, u32 objectKey) {
    auto bytes = library.read(dynKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", dynKey));
    return std::make_unique<Modifier>(Dyn::load(LyN::Resource::Resource(std::move(*bytes))), dynKey, objectKey);
}

void Modifier::apply(f32 dt) {
    // 0x74DA20 -> DYN::BasicApply (0x7BEC80), on the owner's matrix
    LyN::Objects::GameObject& o = *owner();
    Gear::Mat4 next = o.matrix;
    OwnerHierarchy hierarchy(o);

    dyn.apply(dt, next, o.world().collision(), &hierarchy);

    // 0x7BEC80 commits the contact transform through 0x62F880 or 0x62FA40.
    // [I, T288] Publish the final transform once. The flush places the skin with it.
    if (!std::equal(std::begin(next.m), std::end(next.m), std::begin(o.matrix.m))) o.matrixSetM44(&next);
}

void Modifier::frameEnd() { dyn.frameEnd(owner()->matrix); }

}  // namespace LyN::Dynamics

#pragma once

#include "obj/group.h"
#include "obj/modifier.h"

namespace obj {

struct ObjectRef;

// GRP, component 4. Object +0x60 points to the containing modifier;
// this membership controls activity, independently of the transform father.
class GroupModifier final : public Modifier {
public:
    GroupModifier(u32 fileKey, u32 objectKey, Group group);
    ~GroupModifier() override;
    void enterWorld() override;
    void init() override;
    void zd_ApplyChanged(bool applies, bool flag) override;
    void zd_RenderChanged(bool render) override;
    void stateChange(u32 changes) override;
    void viewportVisibilitySet(u32 value, u32 mask) override;

private:
    Group group_;
    std::vector<ObjectRef*> members_;
};

}  // namespace obj

#include "rabbids/player_manager.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_map>

#include "ai/instance.h"
#include "ai/reflection_files.h"
#include "core/log.h"
#include "obj/object.h"
#include "rabbids/tuning.h"
#include "wor/world.h"

namespace rabbids {

namespace {

// The keyboard table's slots as Windows virtual keys (DLL 0x10355000, read by 0x10001710);
// negative entries are mouse button masks, 0 unused (slot 102, bound to Look, is the mouse's
// movement). Code, not data: the bindings per slot are Mng_Player's.
constexpr i32 kSlotKeys[128] = {
    27,  112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 38,  40,  37,  //
    39,  42,  145, 19,  64,  15,  61,  8,   45,  36,  34,  33,  46,  35,  9,   20,  //
    160, 161, 162, 163, 164, 165, 49,  50,  51,  52,  53,  54,  55,  56,  57,  48,  //
    65,  66,  67,  68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  //
    81,  82,  83,  84,  85,  86,  87,  88,  89,  90,  28,  29,  58,  26,  60,  62,  //
    63,  16,  32,  97,  98,  99,  100, 101, 102, 103, 104, 105, 96,  109, 107, 110, //
    111, 144, 106, 14,  116, 13,  0,   -1,  -4,  -2,  -8,  -16, 0,   0,   0,   0,   //
    0,   0,   0,   0,   0,   0,   146, 151, 148, 0,   0,   0,   0,   0,   0,   0,   //
};

std::vector<u8> readFile(const big::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", key));
    return std::move(*bytes);
}

u32 requireKey(const big::Library& library, const char* name) {
    const u32 key = library.keyByName(name);
    if (!key) throw core::LoadError(core::format("no %s in the archives", name));
    return key;
}

// The object's gamecode instance of this class: its .ai component's values over the class
// defaults, as the engine loads them.
std::unique_ptr<reflx::Reflected> loadInstance(const big::Library& library, u32 objectKey, std::string_view className) {
    const std::optional<ai::Component> c = ai::findComponent(library, objectKey, className);
    if (!c)
        throw core::LoadError(core::format("%s: no %s gamecode instance", library.nameOf(objectKey).c_str(),
                                           std::string(className).c_str()));
    const ai::ReflectionFiles files(library, c->reflxKey, c->className);
    return std::make_unique<reflx::Reflected>(files.instance(), files.defaults());
}

}  // namespace

PlayerManager::PlayerManager(const big::Library& library) : curves_(library) {
    // The PlayerManager's values: Mng_Player.obj's AI (the object is in the kit world _kit_fixe)
    const std::unique_ptr<reflx::Reflected> mngInstance =
        loadInstance(library, requireKey(library, "Mng_Player.obj"), "rabbids::PlayerManager");
    const reflx::Reflected& mng = *mngInstance;
    Tuning m(mng.view(), "rabbids::PlayerManager");
    const u32 actorObject = m.u("m_KeyPlayableModelObject");  // PC_Actor.obj
    const u32 cameraObject = m.u("m_KeyCameraModelObject");   // CineCAM_mesh.obj
    // The keyboard and mouse table: per key slot, the actions it drives (0x102DDC30)
    const size_t slots = mng.view().arraySize("m_PadMapping_KeyboardMouse");
    bindings_.resize(slots);
    for (size_t s = 0; s < slots; s++) {
        const reflx::View b = mng.view().element("m_PadMapping_KeyboardMouse", s);
        for (size_t i = 0, n = b.arraySize("m_BindedActions"); i < n; i++)
            if (auto a = b.keyElement("m_BindedActions", i)) bindings_[s].push_back(*a);
    }
    if (slots != 128) LOG_WARN("rabbids::PlayerManager: %zu keyboard slots, expected 128", slots);

    // The actor and the camera, through their objects' AI components
    const std::unique_ptr<reflx::Reflected> actor = loadInstance(library, actorObject, "rabbids::PlayableActor");
    const std::unique_ptr<reflx::Reflected> camera =
        loadInstance(library, cameraObject, "rabbids::CAM_PlayableActorCamera");

    // The first-person puppet: the characters manager's fixed part carries the live puppet's AI
    // and DYN, copied onto the survivor template (0x102BC930; docs/player.md, Objects)
    const std::unique_ptr<reflx::Reflected> cycling = loadInstance(
        library, requireKey(library, "MNG_CharactersCycling.obj"), "rabbids::CharactersCyclingManager");
    const u32 fixedPart = Tuning(cycling->view(), "rabbids::CharactersCyclingManager").key("m_PlayerPuppetFixedPartFirst");
    const std::unique_ptr<reflx::Reflected> puppet = loadInstance(library, fixedPart, "rabbids::HumanPuppetFPS");
    const obj::Object fixed = obj::parse(res::Resource(readFile(library, fixedPart)));
    const res::Ref* dynRef = fixed.component(21);  // the DYN component
    if (!dynRef) throw core::LoadError(core::format("%s: no DYN", library.nameOf(fixedPart).c_str()));
    dyn::Dyn dyn = dyn::Dyn::load(res::Resource(readFile(library, dynRef->key)));

    // The survivor's skeleton. Which survivor the save holds isn't traced; the Casual template
    // stands in (docs/player.md, Spawn): its .skl component (6) names the .skn.
    const u32 survivor = requireKey(library, "Casual_First_H_M_Reg_Test.obj");
    const obj::Object survivorObject = obj::parse(res::Resource(readFile(library, survivor)));
    const res::Ref* sklRef = survivorObject.component(6);
    if (!sklRef) throw core::LoadError("the survivor template has no skeleton");
    u32 sknKey = 0;
    const res::Resource skl(readFile(library, sklRef->key));
    for (const res::Ref& r : skl.refs())
        if (library.nameOf(r.key).ends_with(".skn")) sknKey = r.key;
    skl::Skeleton skeleton = skl::Skeleton::load(res::Resource(readFile(library, sknKey)));

    LOG_INFO("player: %s, %s, %s (DYN %s), skeleton %s", library.nameOf(actorObject).c_str(),
             library.nameOf(cameraObject).c_str(), library.nameOf(fixedPart).c_str(), library.nameOf(dynRef->key).c_str(),
             library.nameOf(sknKey).c_str());
    actor_ = std::make_unique<PlayableActor>(actor->view(), curves_);
    puppet_ = std::make_unique<HumanPuppetFPS>(puppet->view(), curves_, std::move(dyn), std::move(skeleton));
    camera_ = std::make_unique<CAM_PlayableActorCamera>(camera->view());
}

std::optional<core::Mat4> PlayerManager::findStart(const big::Library& library, const std::vector<u32>& worldKeys,
                                                   std::string_view name) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };
    const std::string want = lower(std::string(name)) + ".obj";
    for (u32 w : worldKeys) {
        try {
            const wor::World world = wor::parse(w, res::Resource(readFile(library, w)));
            for (u32 key : world.objectKeys) {
                if (lower(library.nameOf(key)) != want) continue;
                const obj::Object o = obj::parse(res::Resource(readFile(library, key)));
                core::Mat4 m = o.transform.matrix();
                if (o.fatherKey) {
                    // (a child's transform is relative to its father's: the scene's rule)
                    const obj::Object f = obj::parse(res::Resource(readFile(library, o.fatherKey)));
                    m = f.transform.matrix() * m;
                }
                LOG_INFO("player start: %s in %s", library.nameOf(key).c_str(), library.nameOf(w).c_str());
                return m;
            }
        } catch (const std::exception& e) {
            LOG_WARN("player start: world %08X: %s", w, e.what());
        }
    }
    return std::nullopt;
}

void PlayerManager::spawn(const core::Mat4& start) {
    // The transform (0x1025C850): the feet at the start's position, facing its sight, upright
    const core::Vec3 up = core::normalize({start.at(0, 2), start.at(1, 2), start.at(2, 2)});
    core::Vec3 sight{start.at(0, 1), start.at(1, 1), start.at(2, 1)};
    sight = core::normalize(sight - up * core::dot(sight, up));
    const core::Vec3 right = core::cross(sight, up);
    core::Mat4 m = core::Mat4::identity();
    const core::Vec3 axes[3] = {right, sight, up};
    for (int c = 0; c < 3; c++) {
        m.at(0, c) = axes[c].x;
        m.at(1, c) = axes[c].y;
        m.at(2, c) = axes[c].z;
        m.at(c, 3) = start.at(c, 3);
    }
    puppet_->setMatrix(m);
    camera_->update(*puppet_);
    spawned_ = true;
}

void PlayerManager::teleport(const core::Mat4& to) {
    spawn(to);
    puppet_->stopDyn();
}

void PlayerManager::readActions(const RawInput& in) {
    wasHeld_ = held_;
    held_.fill(false);
    for (size_t s = 0; s < bindings_.size() && s < 128; s++) {
        const i32 key = kSlotKeys[s];
        const bool down = key > 0 ? in.vk[size_t(key) & 255] : key < 0 ? (in.mouseButtons & u32(-key)) != 0 : false;
        if (!down) continue;
        for (u32 a : bindings_[s])
            if (a < action::kCount) held_[a] = true;
    }
}

void PlayerManager::update(f32 dt, const RawInput& in, const cob::World* world) {
    if (!spawned_) return;
    readActions(in);
    ControlInput c;
    // Keys to stick (0x10004860): W beats S, D beats A
    if (held(action::Forward))
        c.stick.y = 1;
    else if (held(action::Back))
        c.stick.y = -1;
    if (held(action::Right))
        c.stick.x = 1;
    else if (held(action::Left))
        c.stick.x = -1;
    c.run = held(action::Run);
    c.uturn = pressed(action::UTurn);
    // FUN_10196E70: IO_MouseMove, y flipped unless inverted, × mouseMul
    c.mouse = {in.mouseX, in.mouseY};
    if (!options.invertY) c.mouse.y = c.mouse.y * -1.0f;
    const f32 mul = options.mouseMul();
    c.mouse = {c.mouse.x * mul, c.mouse.y * mul};
    c.padSensitivity = options.padSensitivityCoef();
    actor_->easy = options.easy;

    // The object pass (0x601010) runs the objects by apply rank: the actor (PC_Actor.obj, 10), its
    // puppet (the actor's + 1, 0x10274B00), the camera (50, 0x10190E80). docs/player.md, Objects
    // and frame order.
    actor_->update(dt, c, *puppet_, *camera_);
    puppet_->update(dt, world);
    camera_->update(*puppet_);  // then the viewport
    // After the passes, the world's old := current (0x610BE0). The actor's AfterPhysics_CB
    // (0x1025B140) would move the actor's own matrix onto the puppet's here; they share one.
    puppet_->frameEnd();
}

}  // namespace rabbids

#include "Sound/Snl/Link.h"

#include "Gear/Logging/Log.h"

namespace LyN::Sound {

SnlLink SnlLink::parse(const LyN::Resource::Resource& resource) {
    // 0x81A1B0 (the serializer's labels are the fields' names)
    resource.expectTag(".sld");
    LyN::Resource::Reader r(resource.data());
    SnlLink l;
    l.version = r.readU32();  // u_Version
    if (l.version >= 7) throw Gear::LoadError(Gear::format(".sld version %u not supported", l.version));
    auto key = [&]() {  // big::RefSerializer
        const size_t at = r.pos();
        return resource.keyAt(at, r.readU32());
    };

    const u32 count = r.readU32();  // po_New->mu_EntriesCount
    l.entries.resize(count);
    for (u32 i = 0; i < count; i++) {
        Entry& e = l.entries[i];
        e.name = i;
        e.soundType = r.readU32();  // u_Type
        e.sound = key();
        if (l.version >= 5) e.mix = key();  // loaded as a scene mix (type 5)
        if (l.version != 0) e.name = r.readU32();  // po_New->mapt_Entries[i]->u_Name
        e.transitionIdx.resize(count);         // ...->au_TransitionIdx (0x4EA410: count words)
        for (u32 j = 0; j < count; j++) e.transitionIdx[j] = r.readU32();
    }

    const u32 transitions = r.readU32();  // po_New->mu_TransitionCount
    l.transitions.resize(transitions);
    for (u32 i = 0; i < transitions; i++) {
        Transition& t = l.transitions[i];
        t.userCount = r.readU16();  // u_UserCount
        if (l.version >= 6) t.transitionMode = r.readU16();  // u_TransitionMode
        t.modeStop = r.readU16();         // u_ModeStop
        t.trigModulo = r.readU16();       // u_TrigModulo
        t.trigMarkerName = r.readU32();   // u_TrigMarkerName
        t.fadeOutCurve = key();           // loaded by 0xB619F0 (a curve)
        if (l.version >= 4) t.fadeOutScale = r.readF32();  // f_FadeOutScale
        t.fadeOutDelay = r.readF32();     // f_FadeOutDelay
        t.syncPositionDelay = r.readF32();  // f_SyncPositionDelay
        if (l.version >= 5) {
            t.backInDelay = r.readF32();  // f_BackInDelay
            t.backOutDelay = r.readF32(); // f_BackOutDelay
        }

        t.fadeInCurve = key();
        if (l.version >= 4) t.fadeInScale = r.readF32();  // f_FadeInScale
        t.fadeInDelay = r.readF32();      // f_FadeInDelay
        t.auxPunchCurve = key();
        if (l.version >= 4) t.auxPunchScale = r.readF32();  // f_AuxPunchScale
        t.auxPunchDelay = r.readF32();    // f_AuxPunchDelay
        t.xtraType = r.readU32();         // u_Type
        t.xtraSound = key();              // loaded as that type (0x5C4880)
        t.xtraSoundDelay = r.readF32();   // f_XtraSoundDelay
    }

    // (Versions 1 and 3 to 5 have more after this, which 0x81A1B0 drops; the shipped file is version 6.)
    if (l.version < 6) LOG_WARN(".sld version %u: its tail isn't read", l.version);

    // 0x819E00 (BuildEntriesLookup): u_Name -> index. [I] Of two entries of one name the first is
    // kept (the registry's insert 0xB7E6E0 isn't traced; the shipped names are all different)
    for (u32 i = 0; i < count; i++) l.lookup_.emplace(l.entries[i].name, i);
    return l;
}

i32 SnlLink::entryIdx(u32 name) const {
    const auto it = lookup_.find(name);
    return it == lookup_.end() ? -1 : i32(it->second);
}

const SnlLink::Transition* SnlLink::transition(u32 from, u32 to) const {
    // 0x81AE20
    if (from >= entries.size() || to >= entries.size() || from == to) return nullptr;
    const u32 index = entries[from].transitionIdx[to];
    return index < transitions.size() ? &transitions[index] : nullptr;
}

}  // namespace LyN::Sound

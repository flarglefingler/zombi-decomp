#include "rabbids/save/records.h"
#include "rabbids/interfaces.h"
#include "rabbids/reflx/reflection.h"

namespace rabbids_save {

void zd_WorldRecordsRegister() {
    {
        // 0x101CAD00
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::World";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"mapId", reflx::hashName("mapId"), 0x00200420, 0x6E64E0F4, 0},
            {"lootInventories", reflx::hashName("lootInventories"), 0x00201420, 0xE1DB1987, 0},
            {"sequencerLDComplete", reflx::hashName("sequencerLDComplete"), 0x00201420, 0xD0DEC7B3, 0},
            {"doors", reflx::hashName("doors"), 0x00201420, 0xBBE42966, 0},
            {"spawnerTemplates", reflx::hashName("spawnerTemplates"), 0x00201420, 0xAA3C45D0, 0},
            {"activatorEvents", reflx::hashName("activatorEvents"), 0x00201420, 0xA1ECF7AC, 0},
            {"pickableObjects", reflx::hashName("pickableObjects"), 0x00201420, 0xE1BF04FB, 0},
            {"ladders", reflx::hashName("ladders"), 0x00201420, 0x11B8A3CB, 0},
            {"C4Walls", reflx::hashName("C4Walls"), 0x00201420, 0xA510DE7F, 0},
            {"mountedWeapons", reflx::hashName("mountedWeapons"), 0x00201420, 0xDC124D2B, 0},
            {"hub", reflx::hashName("hub"), 0x00201420, 0x3A81B340, 0},
            {"hordes", reflx::hashName("hordes"), 0x00201420, 0xBA327518, 0},
            {"scannerPickables", reflx::hashName("scannerPickables"), 0x00201420, 0x4F2A9ACF, 0},
            {"dialogsByMission", reflx::hashName("dialogsByMission"), 0x00201420, 0x5EE16FA9, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA8B0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::LootInventory";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"inventory", reflx::hashName("inventory"), 0x00200420, 0xFA18F00B, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA300
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::AIModelRef";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"ownerKey", reflx::hashName("ownerKey"), 0x00200427, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CAB70
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::SequencerLD";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"complete", reflx::hashName("complete"), 0x00200400, 0x00000000, 0},
            {"details", reflx::hashName("details"), 0x00201402, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA590
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Door";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"state", reflx::hashName("state"), 0x00200402, 0x00000000, 0},
            {"unlockedBlockers", reflx::hashName("unlockedBlockers"), 0x00200406, 0x00000000, 0},
            {"code", reflx::hashName("code"), 0x00200405, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CAC50
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::SpawnerTemplate";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"dontRespawn", reflx::hashName("dontRespawn"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA380
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::ActivatorEvent";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"done", reflx::hashName("done"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA960
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::PickableObject";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"taken", reflx::hashName("taken"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA800
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Ladder";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"unfold", reflx::hashName("unfold"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA6A0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::HUB_CCTV";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"scanned", reflx::hashName("scanned"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CAA10
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::SaveMountedWeapon";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"ammoRemaining", reflx::hashName("ammoRemaining"), 0x00200405, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA430
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::C4Wall";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"explosed", reflx::hashName("explosed"), 0x00200400, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA750
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::Horde";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"state", reflx::hashName("state"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CAAC0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::ScannerPickable";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"state", reflx::hashName("state"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }

    {
        // 0x101CA4E0
        reflx::zd_RecordDescriptor record;
        record.name = "rabbids_save::DialogByMission";
        record.hash = reflx::hashName(record.name);
        record.construct = &zd_RecordConstruct;
        record.fields = {
            {"aiRef", reflx::hashName("aiRef"), 0x00200420, 0x7AFB6CB5, 0},
            {"index", reflx::hashName("index"), 0x00200406, 0x00000000, 0},
        };
        rabbids::g_reflx_ClassRegistratorInterface->zd_RecordRegister(record);
    }
}

}  // namespace rabbids_save

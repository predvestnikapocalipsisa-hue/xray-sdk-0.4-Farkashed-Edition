#include "../../../Editors/XrECore/stdafx.h"
#include "../../../Editors/XrSE_Factory/xrSE_Factory_import_export.h"
#include "../../../xrServerEntities/legacy_game_types.h"
#include "../../../xrServerEntities/xrServer_Objects_Abstract.h"
#include "../../../xrServerEntities/clsid_game.h"
#include "../../../xrServerEntities/xrMessages.h"
#include "../../../xrServerEntities/spawn_packet_format.h"
#include <iostream>
#include <stdexcept>
#include <vector>

static void Require(bool value, const char* message)
{
    if (!value) throw std::runtime_error(message);
}

// Read the legacy header as the SoC server does, independently of FE's reader.
static u8 SpawnHeader(NET_Packet& packet, u16 expectedVersion)
{
    u16 command;
    xr_string section, name;
    packet.r_begin(command);
    packet.r_stringZ(section);
    packet.r_stringZ(name);
    Require(command == 1 && section == "test", "invalid spawn prefix");
    const u8 game = packet.r_u8();
    packet.r_advance(1 + 24 + 8); // respawn point, position/angle, respawn time/IDs
    Require(packet.r_u16() & M_SPAWN_VERSION, "missing spawn version flag");
    Require(packet.r_u16() == expectedVersion, "wrong spawn packet version");
    return game;
}

int main()
{
    Memory._initialize();
    try
    {
        const char config[] = "[test]\nclass = SPECT\n[script]\ncurrent_server_object_version = 0\n";
        IReader configReader((void*)config, sizeof(config)-1);
        CInifile settings(&configReader);
        pSettings = &settings;
        Core.SocSdk = true;
        // Native spectator needs no game data, Lua VM, renderer or running SDK.
        ISE_Abstract* entity = XrSE_Factory::create_compiled_entity("test", CLSID_SPECTATOR);
        Require(entity != nullptr, "cannot create native test entity");
        auto& type = XrSE_Factory::game_type(entity);
        const u16 masks[] = {u16(-1), eGameIDSingle, eGameIDDeathmatch, eGameIDTeamDeathmatch, eGameIDArtefactHunt};
        const u8 ids[] = {0, 1, 2, 6, 7};
        for (unsigned i = 0; i < 5; ++i)
        {
            type.m_GameType.assign(masks[i]);
            NET_Packet packet;
            entity->Spawn_Write(packet, TRUE);
            Require(SpawnHeader(packet, 118) == ids[i], "SoC spawn lost its selected game mode");
            type.SetDefaults();
            Require(entity->Spawn_Read(packet), "cannot read SoC packet");
            Require(type.m_GameType.get() == masks[i], "SoC packet round trip lost its game mode");
        }
        // A base restricted to AH must fail the native DM server's filter.
        type.m_GameType.assign(eGameIDArtefactHunt);
        NET_Packet base;
        entity->Spawn_Write(base, TRUE);
        const auto baseGame = SpawnHeader(base, 118);
        Require(baseGame != 0 && baseGame != 2 && baseGame == 7, "AH base is visible in DM");

        const u16 selection = eGameIDDeathmatch | eGameIDArtefactHunt;
        for (bool soc : {false, true})
        {
            Core.SocSdk = soc;
            type.m_GameType.assign(selection);
            NET_Packet cop;
            // Compiled CoP objects must retain v128 even inside the SoC SDK.
            XrSE_Factory::write_compiled_entity(entity, cop);
            Require(SpawnHeader(cop, 128) == 0, "modern spawn header changed");
            Require(XrSE_Factory::read_compiled_entity(entity, cop), "modern packet read failed");
            Require(type.m_GameType.get() == selection, "modern game mask changed");
        }
        Core.SocSdk = true;
        std::vector<u8> spawnIds, respawnIds;
        Require(LegacyGameTypes::ForEachSocGame(selection, false, [&](u16, u8 id) { spawnIds.push_back(id); }), "multi-mode spawn rejected");
        Require(LegacyGameTypes::ForEachSocGame(selection, true, [&](u16, u8 id) { respawnIds.push_back(id); }), "multi-mode respawn rejected");
        Require(spawnIds == std::vector<u8>({2,7}) && respawnIds == std::vector<u8>({1,3}), "spawn/respawn encodings confused");
        // Emulate SoC's respawn filter: unknown ordinals fall through to every
        // mode, so writing the bitmask 8 here would reproduce the reported bug.
        const auto acceptedInDM = [](u8 id) { return id != 2 && id != 3; };
        Require(!acceptedInDM(respawnIds.back()), "AH respawn leaks into DM");
        Require(LegacyGameTypes::RespawnMask(3) == eGameIDArtefactHunt &&
            LegacyGameTypes::RespawnMask(2) == eGameIDTeamDeathmatch, "legacy source modes decoded incorrectly");
        unsigned records = 0;
        Require(!LegacyGameTypes::ForEachSocGame(eGameIDCaptureTheArtefact | eGameIDDeathmatch, false,
            [&](u16, u8) { ++records; }) && records == 0, "unsupported selection partially exported");
        Require(LegacyGameTypes::ForEachSocGame(0, false, [&](u16, u8) { ++records; }) && records == 0,
            "empty selection became Any");
        Require(LegacyGameTypes::ForEachSocGame(u16(-1), true, [&](u16, u8 id)
            { Require(id == 0, "Any game is not legacy zero"); ++records; }) && records == 1, "Any game expanded to duplicate records");
        XrSE_Factory::destroy_entity(entity);
        pSettings = nullptr;
        std::cout << "PASS: native SoC packets, AH/DM isolation, mode round trips, CoP compatibility, multi-mode export, legacy respawn IDs, empty/unsupported selections\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

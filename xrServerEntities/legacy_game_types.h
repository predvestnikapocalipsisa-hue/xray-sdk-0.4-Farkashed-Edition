#pragma once
#include "gametype_chooser.h"

// Editor masks, SoC spawn s_gameid and SoC respawn ordinals are three
// different representations. Keep conversions at the serialization boundary.
namespace LegacyGameTypes
{
inline u16 SpawnMask(u8 id)
{
    switch (id)
    {
    case 0: return u16(-1);
    case 1: return eGameIDSingle;
    case 2: return eGameIDDeathmatch;
    case 6: return eGameIDTeamDeathmatch;
    case 7: return eGameIDArtefactHunt;
    case 8: return eGameIDCaptureTheArtefact;
    default: return 0;
    }
}
inline u8 SpawnId(u16 mask)
{
    switch (mask)
    {
    case u16(-1): return 0;
    case eGameIDSingle: return 1;
    case eGameIDDeathmatch: return 2;
    case eGameIDTeamDeathmatch: return 6;
    case eGameIDArtefactHunt: return 7;
    case eGameIDCaptureTheArtefact: return 8;
    default: return 255; // Never broaden an unrepresentable selection to Any.
    }
}
inline u16 RespawnMask(u8 id)
{
    switch (id)
    {
    case rpgtGameAny: return u16(-1);
    case rpgtGameDeathmatch: return eGameIDDeathmatch;
    case rpgtGameTeamDeathmatch: return eGameIDTeamDeathmatch;
    case rpgtGameArtefactHunt: return eGameIDArtefactHunt;
    case rpgtGameCaptureTheArtefact: return eGameIDCaptureTheArtefact;
    default: return 0;
    }
}

// SoC stores one mode per record. A multi-mode mask requires separate
// records; no mode can turn into Any just because it needs conversion.
template<class Emit>
bool ForEachSocGame(u16 mask, bool respawn, Emit emit)
{
    if (mask == u16(-1)) { emit(u16(-1), u8(0)); return true; }
    const u16 supported = eGameIDDeathmatch | eGameIDTeamDeathmatch |
        eGameIDArtefactHunt | (respawn ? 0 : eGameIDSingle);
    if (mask & ~supported) return false;
    const u16 modes[] = {eGameIDSingle, eGameIDDeathmatch, eGameIDTeamDeathmatch, eGameIDArtefactHunt};
    const u8 spawnIds[] = {1, 2, 6, 7};
    const u8 respawnIds[] = {255, rpgtGameDeathmatch, rpgtGameTeamDeathmatch, rpgtGameArtefactHunt};
    for (unsigned i = 0; i < 4; ++i)
        if (mask & modes[i]) emit(modes[i], respawn ? respawnIds[i] : spawnIds[i]);
    return true;
}
}

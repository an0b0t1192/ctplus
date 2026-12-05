#include "pch-il2cpp.h"
#include "_rpc.h"
#include "_hooks.h"
#include "game.h"
#include "utility.h"
#include "state.hpp"

extern void dChatController_AddChat(ChatController* __this, PlayerControl* sourcePlayer, String* chatText, bool censor, MethodInfo* method);

RpcMurderPlayer::RpcMurderPlayer(PlayerControl* Player, PlayerControl* target, bool success)
{
    this->Player = Player;
    this->target = target;
    this->success = success;
}

void RpcMurderPlayer::Process()
{
    if (!PlayerSelection(Player).has_value() || !PlayerSelection(target).has_value()) return;
    if (IsInGame() && !IsInMultiplayerGame()) {
        PlayerControl_RpcMurderPlayer(Player, target, success, NULL);
        return;
    }

    if (target->fields.protectedByGuardianId >= 0 && success) {
        // use a batched message for guaranteed killing

        uint8_t gameDataTag = 5, rpcFlag = 2;

        auto writer = MessageWriter_Get(SendOption__Enum::Reliable, NULL);
        MessageWriter_StartMessage(writer, gameDataTag, NULL);
        MessageWriter_WriteInt32(writer, (*Game::pAmongUsClient)->fields._.GameId, NULL);

        MessageWriter_StartMessage(writer, rpcFlag, NULL);
        MessageWriter_WritePacked(writer, Player->fields._.NetId, NULL);
        MessageWriter_WriteByte(writer, (uint8_t)RpcCalls__Enum::MurderPlayer, NULL);
        MessageExtensions_WriteNetObject(writer, (InnerNetObject*)target, NULL);
        MessageWriter_WriteInt32(writer, (int32_t)MurderResultFlags__Enum::Succeeded, NULL);
        MessageWriter_EndMessage(writer, NULL);

        MessageWriter_EndMessage(writer, NULL);
        InnerNetClient_SendOrDisconnect((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
        MessageWriter_Recycle(writer, NULL);

        PlayerControl_MurderPlayer(*Game::pLocalPlayer, target, MurderResultFlags__Enum::Succeeded, NULL);
    }
    else if (IsInGame()) {
        PlayerControl_RpcMurderPlayer(Player, target, success, NULL);
    }
    else {
        auto writer = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), Player->fields._.NetId,
            uint8_t(RpcCalls__Enum::MurderPlayer), SendOption__Enum::Reliable, -1, NULL);
        MessageExtensions_WriteNetObject(writer, (InnerNetObject*)target, NULL);
        MessageWriter_WriteInt32(writer, int32_t(success ? MurderResultFlags__Enum::Succeeded : MurderResultFlags__Enum::FailedProtected), NULL);
        InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
        if (success) GetPlayerData(target)->fields.IsDead = true;
    }
}

FakeMurderPlayer::FakeMurderPlayer(PlayerControl* Player, PlayerControl* target, bool success)
{
    this->Player = Player;
    this->target = target;
    this->success = success;
}

void FakeMurderPlayer::Process()
{
    if (!PlayerSelection(Player).has_value() || !PlayerSelection(target).has_value()) return;
    if (target == *Game::pLocalPlayer) GetPlayerData(target)->fields.IsDead = true; // Prevent sending RpcSetScanner in lobby
    else PlayerControl_MurderPlayer(Player, target, MurderResultFlags__Enum::Succeeded, NULL);
}

RpcMurderLoop::RpcMurderLoop(PlayerControl* Player, PlayerControl* target, int count, bool onlyOnTarget)
{
    this->Player = Player;
    this->target = target;
    this->count = count;
    this->onlyOnTarget = onlyOnTarget;
}

void RpcMurderLoop::Process()
{
    if (onlyOnTarget && (IsInMultiplayerGame() || IsInLobby())) {
        for (size_t i = 1; i <= (size_t)count; ++i) {
            if (Player == NULL || target == NULL) break;
            auto writer = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), Player->fields._.NetId,
                uint8_t(RpcCalls__Enum::MurderPlayer), SendOption__Enum::Reliable, target->fields._.OwnerId, NULL);
            MessageExtensions_WriteNetObject(writer, (InnerNetObject*)target, NULL);
            MessageWriter_WriteInt32(writer, int32_t(MurderResultFlags__Enum::Succeeded), NULL);
            InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
        }
    }
    else if ((IsInLobby() && State.KillInLobbies) && target == *Game::pLocalPlayer) {
        for (size_t i = 1; i <= (size_t)count; ++i) {
            if (Player == NULL || target == NULL) break;
            for (auto p : GetAllPlayerControl()) {
                if (p != *Game::pLocalPlayer) {
                    auto writer = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), Player->fields._.NetId,
                        uint8_t(RpcCalls__Enum::MurderPlayer), SendOption__Enum::Reliable, p->fields._.OwnerId, NULL);
                    MessageWriter_WriteInt32(writer, int32_t(MurderResultFlags__Enum::Succeeded), NULL);
                    MessageExtensions_WriteNetObject(writer, (InnerNetObject*)target, NULL);
                    InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
                }
            }
        }
    }
    else {
        if (IsInLobby() && !State.KillInLobbies) return;
        for (size_t i = 1; i <= (size_t)count; ++i) {
            if (!PlayerSelection(Player).has_value() || !PlayerSelection(target).has_value()) break;
            PlayerControl_RpcMurderPlayer(Player, target, true, NULL);
        }
    }
}

RpcExiled::RpcExiled(PlayerControl* target, bool onlyOnTarget)
{
    this->target = target;
    this->onlyOnTarget = onlyOnTarget;
}

void RpcExiled::Process()
{
    for (auto p : GetAllPlayerControl()) {
        if (!PlayerSelection(target).has_value() || (onlyOnTarget && target != p)) break;
        auto writer = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), target->fields._.NetId,
            uint8_t(RpcCalls__Enum::Exiled), SendOption__Enum::Reliable, p->fields._.OwnerId, NULL);
        InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
    }
}

//damn im too lazy to add new files

RpcShapeshift::RpcShapeshift(PlayerControl* Player, const PlayerSelection& target, bool animate)
{
    this->Player = Player;
    this->target = target;
    this->animate = animate;
}

void RpcShapeshift::Process()
{
    if (!PlayerSelection(Player).has_value() || !target.has_value()) return;

    PlayerControl_RpcShapeshift(Player, target.get_PlayerControl().value_or(nullptr), animate, NULL);
}

CmdCheckShapeshift::CmdCheckShapeshift(PlayerControl* Player, const PlayerSelection& target, bool animate)
{
    this->Player = Player;
    this->target = target;
    this->animate = animate;
}

void CmdCheckShapeshift::Process()
{
    if (!PlayerSelection(Player).has_value() || !target.has_value()) return;

    PlayerControl_CmdCheckShapeshift(Player, target.get_PlayerControl().value_or(nullptr), animate, NULL);
}

RpcShapeshiftAsHost::RpcShapeshiftAsHost(PlayerControl* Player, const PlayerSelection& target, bool animate)
{
    this->Player = Player;
    this->target = target;
    this->animate = animate;
}

void RpcShapeshiftAsHost::Process()
{
    if (!PlayerSelection(Player).has_value() || !target.has_value() ||
        !GetPlayerData(Player) || !Game::RoleManager.IsInstanceExists()) return;

    // original code references:
    // https://github.com/MrDiamond64/Hydra/blob/main/src/Utilities.cs#L192
    // https://github.com/MrDiamond64/Hydra/blob/main/src/Network.cs#L81

    auto prevRole = GetPlayerData(Player)->fields.Role->fields.Role;
    uint8_t gameDataTag = 5, rpcFlag = 2;
    auto targetPc = target.get_PlayerControl().value_or(nullptr);

    auto writer = MessageWriter_Get(SendOption__Enum::Reliable, NULL);
    MessageWriter_StartMessage(writer, gameDataTag, NULL);
    MessageWriter_WriteInt32(writer, (*Game::pAmongUsClient)->fields._.GameId, NULL);

    if (prevRole != RoleTypes__Enum::Shapeshifter) {
        // set the player's role temporarily to shapeshifter to get around the vanilla anticheat
        MessageWriter_StartMessage(writer, rpcFlag, NULL);
        MessageWriter_WritePacked(writer, Player->fields._.NetId, NULL);
        MessageWriter_WriteByte(writer, (uint8_t)RpcCalls__Enum::SetRole, NULL);
        MessageWriter_WriteUShort(writer, (uint16_t)RoleTypes__Enum::Shapeshifter, NULL);
        MessageWriter_WriteBoolean(writer, true, NULL); // the role should be able to be overridden
        MessageWriter_EndMessage(writer, NULL);
    }

    // actually shapeshift the player
    dPlayerControl_Shapeshift(Player, targetPc, animate, NULL); // use the hook to log shapeshift events
    MessageWriter_StartMessage(writer, rpcFlag, NULL);
    MessageWriter_WritePacked(writer, Player->fields._.NetId, NULL);
    MessageWriter_WriteByte(writer, (uint8_t)RpcCalls__Enum::Shapeshift, NULL);
    MessageExtensions_WriteNetObject(writer, (InnerNetObject*)targetPc, NULL);
    MessageWriter_WriteBoolean(writer, animate, NULL);
    MessageWriter_EndMessage(writer, NULL);

    if (prevRole != RoleTypes__Enum::Shapeshifter) {
        // set the player's role back to their previous role
        MessageWriter_StartMessage(writer, rpcFlag, NULL);
        MessageWriter_WritePacked(writer, Player->fields._.NetId, NULL);
        MessageWriter_WriteByte(writer, (uint8_t)RpcCalls__Enum::SetRole, NULL);
        MessageWriter_WriteUShort(writer, (uint16_t)prevRole, NULL);
        MessageWriter_WriteBoolean(writer, true, NULL); // the role should be able to be overridden
        MessageWriter_EndMessage(writer, NULL);
    }

    MessageWriter_EndMessage(writer, NULL);
    InnerNetClient_SendOrDisconnect((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
    MessageWriter_Recycle(writer, NULL);

    // PlayerControl_CmdCheckShapeshift(Player, target.get_PlayerControl().value_or(nullptr), animate, NULL);
}

RpcVanish::RpcVanish(PlayerControl* Player, bool appear)
{
    this->Player = Player;
    this->appear = appear;
}

void RpcVanish::Process()
{
    if (!PlayerSelection(Player).has_value()) return;

    if (appear) PlayerControl_CmdCheckAppear(Player, true, NULL);
    else PlayerControl_CmdCheckVanish(Player, 1.f, NULL);
}

RpcSendChat::RpcSendChat(PlayerControl* Player, std::string_view msg, PlayerControl* target)
{
    this->Player = Player;
    this->msg = msg;
    this->target = target;
}

void RpcSendChat::Process()
{
    if (!PlayerSelection(Player).has_value()) return;
    if (State.ChatCooldown < 3.f) return;
    //PlayerControl_RpcSendChat(Player, convert_to_string(msg), NULL);
    //this allows us to do formatting in chat message
    if (target == NULL) {
        auto writer = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), Player->fields._.NetId,
            uint8_t(RpcCalls__Enum::SendChat), SendOption__Enum::Reliable, -1, NULL);
        MessageWriter_WriteString(writer, convert_to_string(msg), NULL);
        InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
    }
    else {
        auto writer = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), Player->fields._.NetId,
            uint8_t(RpcCalls__Enum::SendChat), SendOption__Enum::Reliable, target->fields._.OwnerId, NULL);
        MessageWriter_WriteString(writer, convert_to_string(msg), NULL);
        InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
    }
    dChatController_AddChat(Game::HudManager.GetInstance()->fields.Chat, Player, convert_to_string(msg), false, NULL);
}

RpcSendChatNote::RpcSendChatNote(PlayerControl* player, int32_t type)
{
    this->player = player;
    this->type = type;
}

void RpcSendChatNote::Process()
{
    if (!PlayerSelection(player).has_value()) return;

    PlayerControl_RpcSendChatNote(*Game::pLocalPlayer, player->fields.PlayerId, (ChatNoteTypes__Enum)type, NULL);
}

RpcVotePlayer::RpcVotePlayer(PlayerControl* Player, PlayerControl* target, bool skip)
{
    this->Player = Player;
    this->target = target;
    this->skip = skip;
}

void RpcVotePlayer::Process()
{
    if (!PlayerSelection(Player).has_value() || !PlayerSelection(target).has_value()) return;
    if (MeetingHud__TypeInfo->static_fields->Instance == nullptr) return;

    if (skip)
        MeetingHud_CmdCastVote(MeetingHud__TypeInfo->static_fields->Instance, Player->fields.PlayerId, 253, NULL);
    else
        MeetingHud_CmdCastVote(MeetingHud__TypeInfo->static_fields->Instance, Player->fields.PlayerId, target->fields.PlayerId, NULL);
}

RpcOverrulePlayer::RpcOverrulePlayer(PlayerControl* target)
{
    this->target = target;
}

void RpcOverrulePlayer::Process()
{
    if (!PlayerSelection(target).has_value()) return;

    auto meetingHud = MeetingHud__TypeInfo->static_fields->Instance;

    if (meetingHud == nullptr) return;

    MeetingHud_RpcVotingComplete(meetingHud, {}, GetPlayerData(target), false, true, 67, NULL);
}

RpcVoteKick::RpcVoteKick(PlayerControl* target, bool exploit)
{
    this->target = target;
    this->exploit = exploit;
}

void RpcVoteKick::Process()
{
    if (!PlayerSelection(target).has_value())
        return;

    if (!exploit) VoteBanSystem_CmdAddVote(VoteBanSystem__TypeInfo->static_fields->Instance, target->fields._.OwnerId, NULL);
    else {
        for (auto p : GetAllPlayerControl()) {
            auto writer = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient),
                VoteBanSystem__TypeInfo->static_fields->Instance->fields._.NetId, uint8_t(RpcCalls__Enum::AddVote),
                SendOption__Enum::Reliable, InnerNetClient_GetHost((InnerNetClient*)(*Game::pAmongUsClient), NULL)->fields.Id, NULL);
            MessageWriter_WriteInt32(writer, p->fields._.OwnerId, NULL);
            MessageWriter_WriteInt32(writer, target->fields._.OwnerId, NULL);
            InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), writer, NULL);
        }
    }
}

ReportPlayer::ReportPlayer(PlayerControl* target, ReportReasons__Enum reason)
{
    this->target = target;
    this->reason = reason;
}

void ReportPlayer::Process()
{
    if (!PlayerSelection(target).has_value())
        return;

    InnerNetClient_ReportPlayer((InnerNetClient*)(*Game::pAmongUsClient), target->fields._.OwnerId, reason, NULL);
}

RpcClearVote::RpcClearVote(PlayerControl* Player)
{
    this->Player = Player;
}

void RpcClearVote::Process()
{
    if (!PlayerSelection(Player).has_value()) return;

    MeetingHud_RpcClearVote(MeetingHud__TypeInfo->static_fields->Instance, (PlayerId)Player->fields.PlayerId, NULL);
}

RpcEndMeeting::RpcEndMeeting() {

}

void RpcEndMeeting::Process()
{
    MeetingHud_RpcClose(MeetingHud__TypeInfo->static_fields->Instance, NULL);
}

EndMeeting::EndMeeting() {

}

void EndMeeting::Process()
{
    // reference (CloseMeetingCheat): https://github.com/scp222thj/MalumMenu/blob/main/src/Cheats/MalumCheats.cs

    if (State.InMeeting && MeetingHud__TypeInfo->static_fields->Instance != NULL) {
        State.InMeeting = false;
        auto meetingHud = MeetingHud__TypeInfo->static_fields->Instance;
        // MeetingHud_Close(MeetingHud__TypeInfo->static_fields->Instance, NULL);
        ((InnerNetObject*)meetingHud)->fields.DespawnOnDestroy = false;

        auto meetingGameObj = Component_get_gameObject((Component_1*)meetingHud, NULL);
        Object_Destroy((Object_1*)meetingGameObj, NULL);

        auto hud = Game::HudManager.GetInstance();
        auto hudGameObj = Component_get_gameObject((Component_1*)hud->fields.FullScreen, NULL);
        GameObject_SetActive(hudGameObj, false, NULL);

        for (auto pc : GetAllPlayerControl()) {
            if (auto player = PlayerSelection(pc).validate();
                player.has_value() && !player.is_LocalPlayer() && !player.is_Disconnected()) {
                if (auto role = player.get_PlayerData()->fields.Role;
                    role != nullptr && role->fields.CanUseKillButton && !player.get_PlayerData()->fields.IsDead) {
                    pc->fields.killTimer = (std::max)(GameOptions().GetKillCooldown(), 0.f);
                    //STREAM_DEBUG("Player " << ToString(pc) << " KillTimer " << pc->fields.killTimer);
                }
            }
        }

        (*Game::pShipStatus)->fields.EmergencyCooldown = (float)GameOptions().GetInt(Int32OptionNames__Enum::EmergencyCooldown);

        static std::string followerCamTypeName = translate_type_name("FollowerCamera, Assembly-CSharp");
        Type* followerCamType = app::Type_GetType(convert_to_string(followerCamTypeName), NULL);
        auto followerCam = (FollowerCamera*)Component_GetComponent((Component_1*)State.FollowerCam, followerCamType, NULL);
        followerCam->fields.Locked = false;

        HudManager_SetMapAndInfoButtonsEnabled(hud, true, NULL);
        if (!State.DisableHud) HudManager_SetHudActive(hud, true, NULL);

        // ControllerManager_CloseAndResetAll(ControllerManager__TypeInfo->static_fields->Instance, NULL);
    }
}

DestroyMap::DestroyMap() {

}

void DestroyMap::Process()
{
    InnerNetObject* netObj = NULL;
    if (IsInLobby() && LobbyBehaviour__TypeInfo->static_fields->Instance) netObj = (InnerNetObject*)(LobbyBehaviour__TypeInfo->static_fields->Instance);
    else if (IsInGame() && ShipStatus__TypeInfo->static_fields->Instance)netObj = (InnerNetObject*)(ShipStatus__TypeInfo->static_fields->Instance);
    if (netObj == NULL) return;
    InnerNetObject_Despawn(netObj, NULL);
}

RpcRevive::RpcRevive(PlayerControl* Player)
{
    this->Player = Player;
}

void RpcRevive::Process()
{
    if (!PlayerSelection(Player).has_value()) return;

    PlayerControl_Revive(Player, NULL);
    //PlayerControl_RpcSetColor(Player, GetPlayerOutfit(GetPlayerData(Player))->fields.ColorId, NULL);
    if (PlayerIsImpostor(GetPlayerData(Player)))
        PlayerControl_RpcSetRole(Player, RoleTypes__Enum::Impostor, true, NULL);
    else
        PlayerControl_RpcSetRole(Player, RoleTypes__Enum::Crewmate, true, NULL);
}

RpcVent::RpcVent(PlayerControl* Player, int32_t ventId, bool exit)
{
    this->Player = Player;
    this->ventId = ventId;
    this->exit = exit;
}

void RpcVent::Process()
{
    if (!PlayerSelection(Player).has_value()) return;

    if (exit)
        PlayerPhysics_RpcExitVent(Player->fields.MyPhysics, ventId, NULL);
    else
        PlayerPhysics_RpcEnterVent(Player->fields.MyPhysics, ventId, NULL);
}

RpcBootAllVents::RpcBootAllVents()
{

}

void RpcBootAllVents::Process()
{
    il2cpp::Array<Vent__Array> allVents = (*Game::pShipStatus)->fields._AllVents_k__BackingField;
    for (auto vent : allVents) {
        //PlayerPhysics_RpcBootFromVent((*Game::pLocalPlayer)->fields.MyPhysics, vent->fields.Id, NULL);
        //anticheat will kick you if you do this
        VentilationSystem_Update(VentilationSystem_Operation__Enum::BootImpostors, vent->fields.Id, NULL);
    }
}

RpcSetLevel::RpcSetLevel(PlayerControl* Player, int level)
{
    this->Player = Player;
    this->level = level;
}

void RpcSetLevel::Process()
{
    if (!PlayerSelection(Player).has_value()) return;

    PlayerControl_RpcSetLevel(Player, level - 1, NULL);
}

RpcEndGame::RpcEndGame(GameOverReason__Enum reason)
{
    this->reason = reason;
}

void RpcEndGame::Process()
{
    GameManager_RpcEndGame(GameManager__TypeInfo->static_fields->_Instance_k__BackingField, reason, false, NULL);
}

RpcProtectPlayer::RpcProtectPlayer(PlayerControl* Player, PlayerSelection target, uint8_t color)
{
    this->Player = Player;
    this->target = target;
    this->color = color;
}

void RpcProtectPlayer::Process()
{
    if (!PlayerSelection(Player).has_value() || !target.has_value()) return;

    PlayerControl_RpcProtectPlayer(Player, target.get_PlayerControl().value_or(nullptr), color, NULL);
}

CmdCheckProtect::CmdCheckProtect(PlayerControl* Player, PlayerSelection target)
{
    this->Player = Player;
    this->target = target;
}

void CmdCheckProtect::Process()
{
    if (!PlayerSelection(Player).has_value() || !target.has_value()) return;

    PlayerControl_CmdCheckProtect(Player, target.get_PlayerControl().value_or(nullptr), NULL);
}

RpcForceDetectAum::RpcForceDetectAum(const PlayerSelection& target, bool completeForce)
{
    this->target = target;
    this->completeForce = completeForce;
}

void RpcForceDetectAum::Process()
{
    if (!target.has_value()) return;
    PlayerControl* player = target.validate().get_PlayerControl();
    MessageWriter* rpcMessage = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), (completeForce ? player : *Game::pLocalPlayer)->fields._.NetId, (uint8_t)42069, SendOption__Enum::Reliable, -1, NULL);
    MessageWriter_WriteByte(rpcMessage, player->fields.PlayerId, NULL);
    //we do a little trolling >:)
    //aum only checks for the player id thus making it, so we can send whoever we want to (even as ourselves)
    InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), rpcMessage, NULL);
}

RpcForceSickoChat::RpcForceSickoChat(const PlayerSelection& target, std::string_view msg, bool completeForce)
{
    this->target = target;
    this->msg = msg;
    this->completeForce = completeForce;
}

void RpcForceSickoChat::Process()
{
    PlayerControl* player = target.validate().get_PlayerControl();
    String* playerName = NetworkedPlayerInfo_get_PlayerName(target.validate().get_PlayerData(), NULL);
    MessageWriter* rpcMessage = InnerNetClient_StartRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), (completeForce ? player : *Game::pLocalPlayer)->fields._.NetId, 101, SendOption__Enum::Reliable, -1, NULL);
    auto outfit = GetPlayerOutfit(GetPlayerData(player));
    //aum only checks for the player name and color, so we can send in anything we want (even as ourselves)
    MessageWriter_WriteString(rpcMessage, playerName, NULL);
    MessageWriter_WriteString(rpcMessage, convert_to_string(msg), NULL);
    MessageWriter_WriteInt32(rpcMessage, outfit->fields.ColorId, NULL);
    InnerNetClient_FinishRpcImmediately((InnerNetClient*)(*Game::pAmongUsClient), rpcMessage, NULL);

    State.IsProcessingSickoChat = true;
    dChatController_AddChat(Game::HudManager.GetInstance()->fields.Chat, player, convert_to_string(msg), false, NULL);
    State.IsProcessingSickoChat = false;
}

RpcSyncSettings::RpcSyncSettings() {
    //thanks Rabek009! https://github.com/Rabek009/MoreGamemodes/ <3
}

void RpcSyncSettings::Process()
{
    if (!GameOptionsManager_get_Instance || !GameOptionsManager_get_CurrentGameOptions || !GameOptionsManager_set_GameHostOptions
        || !GameManager_get_Instance || !GameManager_get_LogicOptions || !LogicOptions_SyncOptions)
        return;
    auto gameOptionsManager = GameOptionsManager_get_Instance(NULL);
    GameManager* gameManager = GameManager_get_Instance(NULL);
    if (gameOptionsManager != nullptr) {
        auto currentOptions = GameOptionsManager_get_CurrentGameOptions(gameOptionsManager, NULL);
        if (currentOptions != nullptr)
            GameOptionsManager_set_GameHostOptions(gameOptionsManager, currentOptions, NULL);
    }
    if (gameManager != nullptr) {
        auto logicOptions = GameManager_get_LogicOptions(gameManager, NULL);
        if (logicOptions != nullptr)
            LogicOptions_SyncOptions(logicOptions, NULL);
    }
}

RpcSpawnDummy::RpcSpawnDummy(uint8_t colorId, std::string_view name) {
    this->colorId = colorId;
    this->name = name;
}

void RpcSpawnDummy::Process()
{
    return; // Disable temporarily
    PlayerControl* dummyPc = (PlayerControl*)Object_1_Instantiate((Object*)(*Game::pAmongUsClient)->fields.PlayerPrefab, NULL);
    if (dummyPc != NULL) {
        try {
            GameData_AddDummy(*Game::pGameData, dummyPc, NULL);
            InnerNetClient_Spawn((InnerNetClient*)(*Game::pAmongUsClient), (InnerNetObject*)dummyPc, -2, SpawnFlags__Enum::None, NULL);
            if (colorId != -1) PlayerControl_RpcSetColor(dummyPc, colorId, NULL);
            if (name != "") PlayerControl_RpcSetName(dummyPc, convert_to_string(name), NULL);
        }
        catch (...) {
            LOG_DEBUG("Something wrong happened when spawning dummy");
        }
    }
    else LOG_DEBUG("dummyPc was null");
}

RpcBootFromVent::RpcBootFromVent(PlayerControl* Player, int ventId)
{
    this->Player = Player;
    this->ventId = ventId;
}

void RpcBootFromVent::Process()
{
    if (!PlayerSelection(Player).has_value()) return;

    if (Player == *Game::pLocalPlayer) State.AntiExploit_IsTeleportingSelf = true;
    PlayerPhysics_RpcBootFromVent(Player->fields.MyPhysics, ventId, NULL);
}

RpcBootFromVentNonHost::RpcBootFromVentNonHost(PlayerControl* Player, int ventId)
{
    this->Player = Player;
    this->ventId = ventId;
}

void RpcBootFromVentNonHost::Process()
{
    if (!PlayerSelection(Player).has_value()) return;

    SendBootVentNonHost(Player, ventId);
}

RpcClimbZipline::RpcClimbZipline(PlayerControl* Player, bool isTop)
{
    this->Player = Player;
    this->isTop = isTop;
}

void RpcClimbZipline::Process()
{
    if (!PlayerSelection(Player).has_value()) return;
    if (*Game::pShipStatus == NULL || State.mapType != Settings::MapType::Fungle) return;

    auto ziplineBehaviour = (ZiplineBehaviour*)((FungleShipStatus*)(*Game::pShipStatus))->fields._Zipline_k__BackingField;
    PlayerControl_RpcUseZipline(Player, Player, ziplineBehaviour, isTop, NULL);
}

AttemptToBan::AttemptToBan(PlayerControl* Player)
{
    this->Player = Player;
}

void AttemptToBan::Process()
{
    auto hostPc = InnerNetClient_GetHost((InnerNetClient*)(*Game::pAmongUsClient), NULL)->fields.Character;
    if (hostPc == NULL) return;

    if (Player == NULL) {
        SendBootVentNonHost(hostPc, 1, -1);
        return;
    }

    SendBootVentNonHost(hostPc, 1, Player->fields._.OwnerId);
}

SendKillImmunity::SendKillImmunity(bool enabled, int ventId)
{
    this->enabled = enabled;
    this->ventId = ventId;
}

void SendKillImmunity::Process()
{
    if (!IsInGame() || !PlayerSelection(*Game::pLocalPlayer).has_value()) return;
    auto myPhysics = (*Game::pLocalPlayer)->fields.MyPhysics;
    if (myPhysics == NULL) return;

    auto ventOp = enabled ? VentilationSystem_Operation__Enum::Enter : VentilationSystem_Operation__Enum::Exit;

    VentilationSystem_Update(ventOp, ventId, NULL);
}

PunishEveryone::PunishEveryone(bool isBan)
{
    this->isBan = isBan;
}

void PunishEveryone::Process() {
    auto allPlayers = GetAllPlayerControl();
    std::vector<app::PlayerControl*> playersToPunish;

    for (auto playerControl : allPlayers) {
        if (!playerControl || playerControl == *Game::pLocalPlayer) continue;

        auto playerData = GetPlayerDataById(playerControl->fields.PlayerId);
        if (!playerData) continue;

        if (State.Ban_IgnoreWhitelist &&
            std::find(State.WhitelistFriendCodes.begin(), State.WhitelistFriendCodes.end(),
                convert_from_string(playerData->fields.FriendCode)) != State.WhitelistFriendCodes.end()) {
            continue;
        }

        playersToPunish.push_back(playerControl);
    }

    if (playersToPunish.empty()) {
        const std::string emptyMsg = std::format("<#F00><size=-0.24><font=\"Barlow-Regular Outline\"><b>No players found!</b></font></color>");
        ChatController_AddChatWarning(Game::HudManager.GetInstance()->fields.Chat, convert_to_string(emptyMsg), NULL);
        return;
    }

    for (auto playerControl : playersToPunish) {
        app::InnerNetClient_KickPlayer((InnerNetClient*)(*Game::pAmongUsClient), playerControl->fields._.OwnerId, isBan, NULL);
    }

    const std::string resultMsg = isBan
        ? std::format("<#ff033e><size=-0.24><font=\"Barlow-Regular Outline\"><b>Everyone Has Been Banned!</b></font></color>")
        : std::format("<#ff033e><size=-0.24><font=\"Barlow-Regular Outline\"><b>Everyone Has Been Kicked!</b></font></color>");
    ChatController_AddChatWarning(Game::HudManager.GetInstance()->fields.Chat, convert_to_string(resultMsg), NULL);
}

PunishPlayer::PunishPlayer(PlayerControl* player, bool isBan)
{
    this->Player = player;
    this->isBan = isBan;
}

void PunishPlayer::Process() {
    if (!Player) return;

    std::string selfFC;
    if (Game::pLocalPlayer && *Game::pLocalPlayer) {
        selfFC = convert_from_string((*Game::pLocalPlayer)->fields.FriendCode);
    }

    std::string targetFC = convert_from_string(Player->fields.FriendCode);
    if (!selfFC.empty() && targetFC == selfFC) {
        return;
    }

    app::InnerNetClient_KickPlayer((InnerNetClient*)(*Game::pAmongUsClient), Player->fields._.OwnerId, isBan, nullptr);
}

SpamBanMinutes::SpamBanMinutes(int minutesToBan)
{
    this->minutesToBan = minutesToBan;
}

void SpamBanMinutes::Process() {
    if (!IsHost()) return;

    if (*Game::pLobbyBehaviour != NULL) {
        InnerNetObject_Despawn((InnerNetObject*)(*Game::pLobbyBehaviour), NULL);
    }

    int banPoints = (int)(minutesToBan / 5) + 2;
    // banMinutes are calculated as (banPoints - 2) * 5

    auto writer = MessageWriter_Get(SendOption__Enum::None, NULL);

    uint8_t startGameFlag = 2;

    for (int i = 0; i < banPoints; ++i) {
        InnerNetClient_SendStartGame((InnerNetClient*)(*Game::pAmongUsClient), NULL);
    }
}

RpcSendRedChat::RpcSendRedChat() {}

void RpcSendRedChat::Process() {
    if (!Game::pAmongUsClient || !*Game::pAmongUsClient || !Game::pLocalPlayer || !*Game::pLocalPlayer)
        return;

    static bool s_resolved = false;
    static uint16_t s_numImpostorsP = 0;
    static std::vector<uint16_t> s_sanctionMessages;

    if (!s_resolved) {
        s_resolved = true;
        auto* domain = il2cpp_domain_get();
        auto* assembly = domain ? il2cpp_domain_assembly_open(domain, "Assembly-CSharp") : nullptr;
        auto* stringNamesClass = (assembly && assembly->image)
            ? il2cpp_class_from_name(assembly->image, "", "StringNames")
            : nullptr;

        if (stringNamesClass) {
            auto resolveEnum = [&](const char* name, uint16_t& outVal) -> bool {
                FieldInfo* field = il2cpp_class_get_field_from_name(stringNamesClass, name);
                if (!field) return false;
                int32_t val = 0;
                il2cpp_field_static_get_value(field, &val);
                outVal = static_cast<uint16_t>(val);
                return true;
            };

            resolveEnum("NumImpostorsP", s_numImpostorsP);

            static constexpr const char* kSanctionNames[] = {
                "SanctionCheatingHacking",
                "SanctionSpamming",
                "SanctionBullying",
                "SanctionHarassment",
                "SanctionUnsportsmanlikeConduct",
                "SanctionInappropriateChatDating",
                "SanctionSelfHarmPromotion",
                "SanctionDoxing",
                "SanctionSexualMisconduct",
                "SanctionIllegalActivity",
                "SanctionImpersonationCeleb",
                "SanctionImpersonationDevelopers",
                "SanctionInappropriateNameDerogatory",
                "SanctionInappropriateNameNsfw",
                "SanctionInappropriateNameUnsportsmanlike",
                "SanctionInappropriateChatPersonalInfo",
                "SanctionRepeatOffender3",
                "SanctionRepeatOffender10",
                "SanctionWeaponizingRules",
                "SanctionUnknown",
                "SanctionDuration",
                "SanctionPermanent"
            };

            for (const char* name : kSanctionNames) {
                uint16_t val = 0;
                if (resolveEnum(name, val)) {
                    s_sanctionMessages.push_back(val);
                }
            }
        }
    }

    if (s_sanctionMessages.empty() || s_numImpostorsP == 0) {
        LOG_ERROR("RpcSendRedChat: Failed to resolve StringNames enum values.");
        return;
    }

    uint16_t randomSanction = s_sanctionMessages[rand() % s_sanctionMessages.size()];
    auto* client = *Game::pAmongUsClient;
    auto* localPlayer = *Game::pLocalPlayer;

    auto* writer = MessageWriter_Get(SendOption__Enum::Reliable, NULL);
    MessageWriter_StartMessage(writer, 5, NULL);
    MessageWriter_WriteInt32(writer, client->fields._.GameId, NULL);
    MessageWriter_StartMessage(writer, 2, NULL);
    MessageWriter_WritePacked(writer, localPlayer->fields._.NetId, NULL);
    MessageWriter_WriteByte(writer, static_cast<uint8_t>(RpcCalls__Enum::SendQuickChat), NULL);
    MessageWriter_WriteByte(writer, 3, NULL);
    MessageWriter_WriteUShort(writer, s_numImpostorsP, NULL);
    MessageWriter_WriteByte(writer, 1, NULL);
    MessageWriter_WriteByte(writer, 2, NULL);
    MessageWriter_WriteUShort(writer, randomSanction, NULL);
    MessageWriter_EndMessage(writer, NULL);
    MessageWriter_EndMessage(writer, NULL);
    InnerNetClient_SendOrDisconnect((InnerNetClient*)client, writer, NULL);
    MessageWriter_Recycle(writer, NULL);

    // Also process the same QuickChat payload locally so the message appears in our own chat
    static bool s_readerResolved = false;
    static Il2CppClass* s_byteClass = nullptr;
    static const MethodInfo* s_mrGetBytes = nullptr;
    static const MethodInfo* s_mrRecycle = nullptr;

    if (!s_readerResolved) {
        s_readerResolved = true;
        auto* corlib = il2cpp_get_corlib();
        if (corlib) {
            s_byteClass = il2cpp_class_from_name(corlib, "System", "Byte");
        }
        auto* domain = il2cpp_domain_get();
        auto* hazelAsm = domain ? il2cpp_domain_assembly_open(domain, "Hazel") : nullptr;
        auto* mrClass = (hazelAsm && hazelAsm->image)
            ? il2cpp_class_from_name(hazelAsm->image, "Hazel", "MessageReader")
            : nullptr;
        if (mrClass) {
            void* iter = nullptr;
            while (const MethodInfo* m = il2cpp_class_get_methods(mrClass, &iter)) {
                if (!m || !m->name) continue;
                if (strcmp(m->name, "Get") == 0 && il2cpp_method_get_param_count(m) == 1) {
                    const Il2CppType* paramType = il2cpp_method_get_param(m, 0);
                    char* typeName = paramType ? il2cpp_type_get_name(paramType) : nullptr;
                    if (typeName && strstr(typeName, "Byte[]") != nullptr) {
                        s_mrGetBytes = m;
                        break;
                    }
                }
            }
            s_mrRecycle = il2cpp_class_get_method_from_name(mrClass, "Recycle", 0);
        }
    }

    if (s_byteClass && s_mrGetBytes) {
        auto* byteArr = reinterpret_cast<Byte__Array*>(il2cpp_array_new(s_byteClass, 7));
        if (byteArr) {
            byteArr->vector[0] = 3;
            byteArr->vector[1] = static_cast<uint8_t>(s_numImpostorsP & 0xFF);
            byteArr->vector[2] = static_cast<uint8_t>((s_numImpostorsP >> 8) & 0xFF);
            byteArr->vector[3] = 1;
            byteArr->vector[4] = 2;
            byteArr->vector[5] = static_cast<uint8_t>(randomSanction & 0xFF);
            byteArr->vector[6] = static_cast<uint8_t>((randomSanction >> 8) & 0xFF);

            void* params[1] = { byteArr };
            Il2CppException* exc = nullptr;
            auto* reader = reinterpret_cast<MessageReader*>(
                il2cpp_runtime_invoke(s_mrGetBytes, nullptr, params, &exc));
            if (reader && !exc) {
                PlayerControl_HandleRpc(localPlayer, static_cast<uint8_t>(RpcCalls__Enum::SendQuickChat), reader, NULL);
                if (s_mrRecycle) {
                    Il2CppException* recExc = nullptr;
                    il2cpp_runtime_invoke(s_mrRecycle, reader, nullptr, &recExc);
                }
            }
        }
    }
}

RpcSpawnDummyPlayer::RpcSpawnDummyPlayer() {}

void RpcSpawnDummyPlayer::Process() {
    if (!Game::pAmongUsClient || !*Game::pAmongUsClient ||
        !Game::pLocalPlayer || !*Game::pLocalPlayer ||
        !Game::pGameData || !*Game::pGameData) {
        return;
    }

    auto* au = *Game::pAmongUsClient;
    if (!IsHost() || !IsInLobby()) return;
    if (Game::pShipStatus && *Game::pShipStatus != nullptr) return;

    auto* local = *Game::pLocalPlayer;
    auto* prefab = au->fields.PlayerPrefab;
    if (prefab == nullptr) return;

    auto players = GetAllPlayerControl();
    int existingDummies = 0;
    for (auto* p : players) {
        if (p != nullptr && p != local) existingDummies++;
    }

    Vector3 localPos = { 0.f, 0.f, 0.f };
    if (Transform* localTf = Component_get_transform((Component_1*)local, NULL)) {
        localPos = Transform_get_position(localTf, NULL);
    }
    Vector3 spawnPos = { localPos.x + 0.5f * static_cast<float>(existingDummies), localPos.y, localPos.z };

    uint8_t nextId = 0;
    bool idUsed = false;
    do {
        idUsed = false;
        for (auto* p : players) {
            if (p != nullptr && p->fields.PlayerId == nextId) {
                idUsed = true;
                nextId++;
                break;
            }
        }
    } while (idUsed && nextId < 250);

    static uint8_t s_nextDummyColor = 0;
    uint8_t colorToUse = s_nextDummyColor++;
    if (s_nextDummyColor > 18) s_nextDummyColor = 0;

    std::string dummyName = "Dummy " + std::to_string(nextId);

    auto* bot = (PlayerControl*)Object_1_Instantiate((Object*)prefab, NULL);
    if (bot == nullptr) return;

    if (Transform* botTf = Component_get_transform((Component_1*)bot, NULL)) {
        Transform_set_position(botTf, spawnPos, NULL);
    }
    bot->fields.PlayerId = nextId;

    // Register in GameData
    NetworkedPlayerInfo* dummyInfo = GameData_AddDummy(*Game::pGameData, bot, NULL);
    if (dummyInfo != nullptr) {
        static bool s_addInfoLookedUp = false;
        static const MethodInfo* s_addPlayerInfoMethod = nullptr;
        if (!s_addInfoLookedUp && (*Game::pGameData)->klass) {
            s_addInfoLookedUp = true;
            s_addPlayerInfoMethod = il2cpp_class_get_method_from_name(
                (Il2CppClass*)(*Game::pGameData)->klass, "AddPlayerInfo", 1);
        }
        if (s_addPlayerInfoMethod) {
            void* params[1] = { dummyInfo };
            Il2CppException* exc = nullptr;
            il2cpp_runtime_invoke(s_addPlayerInfoMethod, *Game::pGameData, params, &exc);
        }
    }

    // Spawn on network with SpawnFlags::IsClientCharacter (1)
    InnerNetClient_Spawn((InnerNetClient*)au, (InnerNetObject*)bot, -2, SpawnFlags__Enum::IsClientCharacter, NULL);

    // Enable NetTransform and apply appearance
    if (bot->fields.NetTransform != nullptr) {
        Behaviour_set_enabled((Behaviour*)bot->fields.NetTransform, true, NULL);
    }
    PlayerControl_RpcSetColor(bot, colorToUse, NULL);

    // Custom RpcSetName matching C# helper
    String* nameStr = convert_to_string(dummyName);
    for (auto* p : players) {
        if (p == nullptr || p == local) continue;
        auto* w = InnerNetClient_StartRpcImmediately(
            (InnerNetClient*)au,
            bot->fields._.NetId,
            static_cast<uint8_t>(RpcCalls__Enum::SetName),
            SendOption__Enum::None,
            p->fields._.OwnerId,
            NULL);
        MessageWriter_WriteInt32(w, static_cast<int32_t>(bot->fields._.NetId), NULL);
        MessageWriter_WriteString(w, nameStr, NULL);
        InnerNetClient_FinishRpcImmediately((InnerNetClient*)au, w, NULL);
    }
    PlayerControl_SetName(bot, nameStr, NULL);

    String* emptyStr = convert_to_string("");
    PlayerControl_RpcSetHat(bot, emptyStr, NULL);
    PlayerControl_RpcSetSkin(bot, emptyStr, NULL);
    PlayerControl_RpcSetPet(bot, emptyStr, NULL);
    PlayerControl_RpcSetVisor(bot, emptyStr, NULL);
    PlayerControl_RpcSetLevel(bot, 0, NULL);
    PlayerControl_RpcSetNamePlate(bot, emptyStr, NULL);
}

RpcSpawnMap::RpcSpawnMap(int mapId) : mapId(mapId) {}

void RpcSpawnMap::Process() {
    if (!IsHost() || !Game::pAmongUsClient || !*Game::pAmongUsClient) return;

    if (Game::pLobbyBehaviour && *Game::pLobbyBehaviour && Object_1_IsNotNull((Object_1*)*Game::pLobbyBehaviour)) {
        InnerNetObject_Despawn((InnerNetObject*)(*Game::pLobbyBehaviour), NULL);
    }
    if (Game::pShipStatus && *Game::pShipStatus && Object_1_IsNotNull((Object_1*)*Game::pShipStatus)) {
        GameObject* shipGo = Component_get_gameObject((Component_1*)(*Game::pShipStatus), NULL);
        if (shipGo && Object_1_IsNotNull((Object_1*)shipGo)) {
            Object_Destroy((Object_1*)shipGo, NULL);
        }
    }

    auto* au = *Game::pAmongUsClient;
    il2cpp::List shipPrefabs = au->fields.ShipPrefabs;
    if (mapId < 0 || mapId >= static_cast<int>(shipPrefabs.size()) || shipPrefabs[mapId] == nullptr) {
        LOG_ERROR("RpcSpawnMap: Invalid mapId or null AssetReference.");
        return;
    }

    auto handle = AssetReference_InstantiateAsync_1(shipPrefabs[mapId], nullptr, false, NULL);
    if (handle.m_InternalOp == nullptr) {
        LOG_ERROR("RpcSpawnMap: InstantiateAsync returned null internal op.");
        return;
    }

    auto* opObj = reinterpret_cast<Il2CppObject*>(handle.m_InternalOp);
    const MethodInfo* waitMethod = il2cpp_class_get_method_from_name(opObj->klass, "WaitForCompletion", 0);
    if (!waitMethod) {
        LOG_ERROR("RpcSpawnMap: WaitForCompletion method not found.");
        return;
    }

    Il2CppException* exc = nullptr;
    // AsyncOperationBase<GameObject>.WaitForCompletion() returns void (not GameObject);
    // the instantiated GameObject is retrieved via get_Result() after WaitForCompletion().
    Il2CppObject* waitRet = il2cpp_runtime_invoke(waitMethod, opObj, nullptr, &exc);
    if (exc) {
        LOG_ERROR("RpcSpawnMap: WaitForCompletion threw an exception.");
        return;
    }

    GameObject* mapGo = reinterpret_cast<GameObject*>(waitRet);
    if (!mapGo) {
        const MethodInfo* getResultMethod = il2cpp_class_get_method_from_name(opObj->klass, "get_Result", 0);
        if (getResultMethod) {
            Il2CppException* resExc = nullptr;
            mapGo = reinterpret_cast<GameObject*>(il2cpp_runtime_invoke(getResultMethod, opObj, nullptr, &resExc));
            if (resExc) mapGo = nullptr;
        }
    }
    if (!mapGo) {
        LOG_ERROR("RpcSpawnMap: Failed to get spawned GameObject from AsyncOperation.");
        return;
    }

    Type* shipStatusType = nullptr;
    if (ShipStatus__TypeInfo) {
        shipStatusType = reinterpret_cast<Type*>(il2cpp_type_get_object(&ShipStatus__TypeInfo->_0.byval_arg));
    }
    if (!shipStatusType) {
        static std::string shipStatusTypeName = translate_type_name("ShipStatus, Assembly-CSharp");
        shipStatusType = app::Type_GetType(convert_to_string(shipStatusTypeName), NULL);
    }

    auto* ship = (ShipStatus*)GameObject_GetComponent(mapGo, shipStatusType, NULL);
    if (ship == nullptr) {
        LOG_ERROR("RpcSpawnMap: ShipStatus component not found on spawned map.");
        return;
    }

    if (Game::pShipStatus) {
        *Game::pShipStatus = ship;
    }
    InnerNetClient_Spawn((InnerNetClient*)au, (InnerNetObject*)ship, -2, SpawnFlags__Enum::None, NULL);
    LOG_INFO(std::format("RpcSpawnMap: Spawned mapId={} netId={}", mapId, ship->fields._.NetId));
}

RpcDespawnMap::RpcDespawnMap() {}

void RpcDespawnMap::Process() {
    if (!IsHost()) return;
    if (Game::pShipStatus && *Game::pShipStatus && Object_1_IsNotNull((Object_1*)*Game::pShipStatus)) {
        InnerNetObject_Despawn((InnerNetObject*)(*Game::pShipStatus), NULL);
    }
}

RpcDespawnLobby::RpcDespawnLobby() {}

void RpcDespawnLobby::Process() {
    if (!IsHost()) return;
    if (Game::pLobbyBehaviour && *Game::pLobbyBehaviour && Object_1_IsNotNull((Object_1*)*Game::pLobbyBehaviour)) {
        InnerNetObject_Despawn((InnerNetObject*)(*Game::pLobbyBehaviour), NULL);
    }
}

RpcSpawnLobby::RpcSpawnLobby() {}

void RpcSpawnLobby::Process() {
    if (!IsHost() || !Game::pAmongUsClient || !*Game::pAmongUsClient) return;
    if (Game::pLobbyBehaviour && *Game::pLobbyBehaviour && Object_1_IsNotNull((Object_1*)*Game::pLobbyBehaviour)) {
        return; // Lobby already active
    }

    static DestroyableSingleton<app::GameStartManager*> s_gameStartManager { "Assembly-CSharp, GameStartManager" };
    if (!s_gameStartManager.IsInstanceExists()) return;
    app::GameStartManager* gsm = s_gameStartManager.GetInstance();
    if (gsm == nullptr || Object_1_IsNull((Object_1*)gsm)) return;

    app::LobbyBehaviour* lobbyPrefab = nullptr;
#ifdef __ANDROID__
    static FieldInfo* s_lobbyPrefabField = nullptr;
    static bool s_lobbyPrefabLookedUp = false;
    if (!s_lobbyPrefabLookedUp && gsm->klass) {
        s_lobbyPrefabField = il2cpp_class_get_field_from_name((Il2CppClass*)gsm->klass, "LobbyPrefab");
        s_lobbyPrefabLookedUp = true;
    }
    if (s_lobbyPrefabField) {
        lobbyPrefab = (app::LobbyBehaviour*)il2cpp_field_get_value_object(s_lobbyPrefabField, (Il2CppObject*)gsm);
    }
#else
    lobbyPrefab = gsm->fields.LobbyPrefab;
#endif

    if (lobbyPrefab == nullptr || Object_1_IsNull((Object_1*)lobbyPrefab)) {
        LOG_ERROR("RpcSpawnLobby: LobbyPrefab is null.");
        return;
    }

    auto* lobby = (app::LobbyBehaviour*)Object_1_Instantiate((Object*)lobbyPrefab, NULL);
    if (lobby == nullptr) return;
    InnerNetClient_Spawn((InnerNetClient*)(*Game::pAmongUsClient), (InnerNetObject*)lobby, -2, SpawnFlags__Enum::None, NULL);
}

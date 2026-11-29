// SPDX-License-Identifier: MIT
#include "pch.h"

#include "core/persist/persist.h"
#include "plugin/controller.h"
#include "plugin/events.h"
#include "plugin/player_update_hook.h"

namespace {

void OnMessage(SKSE::MessagingInterface::Message* msg)
{
    if (!msg) return;
    try {
        auto& c = tvk::plugin::Controller::Get();
        switch (msg->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            tvk::plugin::RegisterEvents();
            c.OnDataLoaded();
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            c.OnGameLoaded();
            break;
        case SKSE::MessagingInterface::kNewGame:
            c.OnNewGame();
            break;
        default:
            break;
        }
    } catch (const std::exception& e) {
        logs::error("message {}: {}", msg->type, e.what());
    }
}

void OnSave(SKSE::SerializationInterface* intfc)
{
    try {
        tvk::plugin::Controller::Get().Save(intfc);
    } catch (const std::exception& e) {
        logs::error("save: {}", e.what());
    }
}

void OnLoad(SKSE::SerializationInterface* intfc)
{
    try {
        tvk::plugin::Controller::Get().Load(intfc);
    } catch (const std::exception& e) {
        logs::error("load: {}", e.what());
    }
}

void OnRevert(SKSE::SerializationInterface*)
{
    try {
        tvk::plugin::Controller::Get().OnRevert();
    } catch (const std::exception& e) {
        logs::error("revert: {}", e.what());
    }
}

}  // namespace

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    // logRotate is a file count (spdlog throws above 200000): keep two previous logs, rotated at each launch.
    SKSE::Init(a_skse, { .logName = "Tinvaak", .logRotate = 2 });
    const auto ver = a_skse->RuntimeVersion();
    logs::info("Tinvaak 0.1.0 on Skyrim {}.{}.{}{}", ver.major(), ver.minor(), ver.patch(), REL::Module::IsVR() ? " VR" : "");
    try {
        tvk::plugin::Controller::Get().OnPluginLoad();
        tvk::plugin::InstallPlayerUpdateHook([](float delta) { tvk::plugin::Controller::Get().Game().OnPlayerUpdate(delta); });
        if (auto* messaging = SKSE::GetMessagingInterface(); !messaging || !messaging->RegisterListener(OnMessage)) {
            logs::error("could not register for SKSE messages");
            return false;
        }
        if (auto* ser = SKSE::GetSerializationInterface()) {
            ser->SetUniqueID(tvk::persist::kPluginId);
            ser->SetSaveCallback(OnSave);
            ser->SetLoadCallback(OnLoad);
            ser->SetRevertCallback(OnRevert);
        }
    } catch (const std::exception& e) {
        logs::critical("load failed: {}", e.what());
        return false;
    }
    return true;
}

#include "pch.h"

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    SKSE::Init(a_skse, { .logName = "Tinvaak" });
    logs::info("Tinvaak loaded");
    return true;
}

// NSIM - Npc Source Inspect Menu
// Shows where every part of a character comes from (record, file, MO2 mod, archive), what it overrides,
// and what is wrong with it: purple textures, dark faces, seams, _0/_1, bones, SMP / CBPC, skeleton ...
#include "Core.h"
#include "Env.h"
#include "Settings.h"

namespace NSIM::UI
{
	void Register();
}
namespace NSIM::Commands
{
	void Install();
}

namespace
{
	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		NSIM_TRY_BEGIN
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostPostLoad:
			NSIM::Env::OnPostPostLoad();
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			NSIM::Env::Setup();
			NSIM::Commands::Install();
			NSIM::UI::Register();
			break;
		default:
			break;
		}
		NSIM_TRY_END("OnMessage")
	}
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	NSIM::SetupLog();
	NSIM::Log(NSIM::Level::Info, std::format("NSIM - Npc Source Inspect Menu {} loaded", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string(".")));
	NSIM::LoadSettings();

	auto messaging = SKSE::GetMessagingInterface();
	if (!messaging || !messaging->RegisterListener(OnMessage)) {
		NSIM::Log(NSIM::Level::Error, "Could not register the SKSE messaging listener");
		return false;
	}
	return true;
}

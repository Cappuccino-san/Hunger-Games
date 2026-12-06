#include "Core/CornucopiaModule.h"

DEFINE_LOG_CATEGORY(LogCornucopia);

void FCornucopiaModule::StartupModule()
{
	UE_LOG(LogCornucopia, Log, TEXT("Project Cornucopia module started."));
}

void FCornucopiaModule::ShutdownModule()
{
	UE_LOG(LogCornucopia, Log, TEXT("Project Cornucopia module shut down."));
}

IMPLEMENT_PRIMARY_GAME_MODULE(FCornucopiaModule, Cornucopia, "Cornucopia");

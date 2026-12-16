#include "SteamLobbySettings.h"
#include "GeneralProjectSettings.h"
#include "Misc/App.h"

USteamLobbySettings::USteamLobbySettings()
{
	SectionName = TEXT("Steam Lobbies");
}

FString USteamLobbySettings::GetEffectiveGameTag() const
{
	if (!GameTag.IsEmpty())
	{
		return GameTag;
	}
	const FGuid& ProjectId = GetDefault<UGeneralProjectSettings>()->ProjectID;
	if (ProjectId.IsValid())
	{
		return ProjectId.ToString(EGuidFormats::Digits);
	}
	// No Project ID saved in DefaultGame.ini: the project name is less unique, but never all zeros.
	return FString(FApp::GetProjectName());
}

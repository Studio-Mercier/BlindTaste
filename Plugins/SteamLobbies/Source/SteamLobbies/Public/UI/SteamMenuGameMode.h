#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SteamMenuGameMode.generated.h"

/** Game mode of the built-in main menu map: no pawn. The lobby subsystem shows the menu screen. */
UCLASS()
class STEAMLOBBIES_API ASteamMenuGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASteamMenuGameMode();
};

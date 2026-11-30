#include "System/NonOnlineSession.h"
#include "System/NonGameInstance.h"

void UNonOnlineSession::HandleDisconnect(UWorld* World, UNetDriver* NetDriver)
{
	UNonGameInstance* GI = Cast<UNonGameInstance>(GetOuter());
	if (GI && GI->TryReturnToTown(World, NetDriver))
	{
		return;
	}
	Super::HandleDisconnect(World, NetDriver);
}

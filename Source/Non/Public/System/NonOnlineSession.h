#pragma once

#include "CoreMinimal.h"
#include "GameFramework/OnlineSession.h"
#include "NonOnlineSession.generated.h"

/**
 * 연결이 끊겼을 때 어디로 갈지 정한다 (엔진 기본은 기본 맵 = 타이틀).
 * 게임 중인 파티원은 혼자 하는 마을로, 나머지(접속 중 실패 등)는 타이틀로.
 */
UCLASS()
class NON_API UNonOnlineSession : public UOnlineSession
{
	GENERATED_BODY()

public:
	virtual void HandleDisconnect(UWorld* World, UNetDriver* NetDriver) override;
};

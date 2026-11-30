#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "NonGameInstance.generated.h"

/** 타이틀에 보여 줄 안내 (접속 실패, 연결 끊김) */
DECLARE_MULTICAST_DELEGATE_OneParam(FOnTitleMessage, const FText& /*Message*/);

/**
 * 게임 전반에서 유지되어야 할 데이터를 관리합니다.
 * (예: 로비에서 선택한 캐릭터 슬롯 정보)
 */
UCLASS()
class NON_API UNonGameInstance : public UGameInstance
{
	GENERATED_BODY()
	
public:
    virtual void Init() override;
    virtual void Shutdown() override;
    virtual TSubclassOf<UOnlineSession> GetOnlineSessionClass() override;

    /** 로컬 플레이어가 빠지기 직전에 저장. 창을 닫으면(PIE 정지 포함) 엔진이 맵을 내리기 전에
     *  방장·혼자 플레이의 컨트롤러와 캐릭터부터 파괴하므로, 이때가 저장할 수 있는 마지막 시점이다 */
    virtual bool RemoveLocalPlayer(ULocalPlayer* ExistingPlayer) override;

    // 캐릭터를 골라 게임에 들어갈 준비가 됐으면 0 (캐릭터는 하나라 0만 씀), 아니면 -1
    UPROPERTY(BlueprintReadWrite, Category = "GameData")
    int32 CurrentSlotIndex = -1;

    /** 캐릭터 세이브 파일 이름. 캐릭터는 하나만 저장한다 (2026-11-28, NON-DIS-14).
     *  저장·불러오기·삭제는 모두 이 이름을 쓴다. PIE에서는 창마다 따로 ("PIE_1_Slot0") */
    UFUNCTION(BlueprintPure, Category = "GameData")
    FString GetCharacterSaveSlotName() const;

private:
    /** PIE 창 번호를 붙인 세이브 이름 (옛 세이브와 같은 "Slot0" 이름을 유지하려고 남김) */
    FString GetSaveSlotName(int32 SlotIndex) const;

public:
    // [New] 로비 진입 시 타이틀 화면 스킵 여부 (인게임 -> 로비 이동 시 true)
    UPROPERTY(BlueprintReadWrite, Category = "GameData")
    bool bSkipTitle = false;

    /** 타이틀 [계속하기]: 방을 열지 않고 혼자 시작 (에디터 PIE에서는 접속했던 테스트 서버로 되돌아감) */
    UFUNCTION(BlueprintCallable, Category = "Title")
    void StartSolo();

    /** 타이틀 [방 만들기]: 다른 사람이 참가할 수 있게 열고 시작 */
    UFUNCTION(BlueprintCallable, Category = "Title")
    void HostRoom();

    /** 타이틀 [참가하기]: 주소(host 또는 host:port)로 접속. 주소 형식이 잘못되면 false */
    UFUNCTION(BlueprintCallable, Category = "Title")
    bool JoinRoom(const FString& Address);

    /** 접속 실패·연결 끊김 안내. 타이틀이 떠 있으면 바로, 아니면 다음 타이틀에서 ConsumeTitleMessage로 보여 준다 */
    FOnTitleMessage OnTitleMessage;
    FText ConsumeTitleMessage();

    /** 게임 맵에 들어왔음 (접속 성공) */
    void NotifyEnteredGame() { bJoining = false; bHubClosed = false; }

    /** 게임 중인 방과 연결이 끊겼을 때 (방장이 나감): 혼자 하는 마을을 연다.
     *  접속하는 중이거나 로비였으면 false (엔진 기본 처리 = 타이틀) */
    bool TryReturnToTown(UWorld* World, UNetDriver* NetDriver);

    /** 연결이 끊겨 마을로 돌아가는 중 (저장된 위치 대신 시작 지점에서 시작) */
    bool IsReturningToTown() const { return bReturningToTown; }

    /** 마을에 도착했으면 true를 한 번만 준다. 타이틀에 보여 줄 안내는 지운다 */
    bool ConsumeReturnedToTown();

    // 마지막으로 접속했던 방 주소 "host:port". 참가하기 창에 미리 채운다. 나중에 스팀 세션으로 교체
    UPROPERTY(BlueprintReadWrite, Category = "GameData")
    FString HubServerAddress;

private:
    void HandleNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& ErrorString);
    void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString);
    void SetTitleMessage(const FText& Message);

    /** 참가하기가 JoinTimeoutSeconds 안에 연결되지 않으면 취소 (엔진 기본은 60초, 에디터 PIE에서는 시간 제한이 꺼져 있음) */
    void HandleJoinTimeout();
    static constexpr float JoinTimeoutSeconds = 15.f;
    FTimerHandle JoinTimer;

    /** 참가하기로 접속하는 중 */
    bool bJoining = false;
    bool bReturningToTown = false;
    /** 마지막으로 접속했던 방이 닫힘 (PIE의 StartSolo가 닫힌 방으로 다시 접속하지 않게) */
    bool bHubClosed = false;
    FText PendingTitleMessage;
};

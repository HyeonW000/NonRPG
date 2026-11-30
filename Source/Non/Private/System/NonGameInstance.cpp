#include "System/NonGameInstance.h"
#include "System/SaveGameSubsystem.h"
#include "System/NonOnlineSession.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "Engine/PendingNetGame.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

#define LOCTEXT_NAMESPACE "NonGameInstance"

namespace
{
    const TCHAR* StartMapPath = TEXT("/Game/Non/Maps/LV_StartMap");
}

void UNonGameInstance::Init()
{
    Super::Init();
    if (GEngine)
    {
        GEngine->OnNetworkFailure().AddUObject(this, &UNonGameInstance::HandleNetworkFailure);
        GEngine->OnTravelFailure().AddUObject(this, &UNonGameInstance::HandleTravelFailure);
    }
}

void UNonGameInstance::Shutdown()
{
    if (GEngine)
    {
        GEngine->OnNetworkFailure().RemoveAll(this);
        GEngine->OnTravelFailure().RemoveAll(this);
    }
    Super::Shutdown();
}

TSubclassOf<UOnlineSession> UNonGameInstance::GetOnlineSessionClass()
{
    return UNonOnlineSession::StaticClass();
}

void UNonGameInstance::StartSolo()
{
#if WITH_EDITOR
    // PIE 클라이언트 테스트: 타이틀로 나갔다 와도 같은 테스트 서버로 되돌아감
    if (GetWorld() && GetWorld()->IsPlayInEditor() && !HubServerAddress.IsEmpty() && !bHubClosed)
    {
        JoinRoom(HubServerAddress);
        return;
    }
#endif
    CurrentSlotIndex = 0;
    bReturningToTown = false;
    PendingTitleMessage = FText::GetEmpty();
    UGameplayStatics::OpenLevel(this, FName(StartMapPath), true, TEXT("Slot=0"));
}

void UNonGameInstance::HostRoom()
{
    CurrentSlotIndex = 0;
    bReturningToTown = false;
    PendingTitleMessage = FText::GetEmpty();
    UGameplayStatics::OpenLevel(this, FName(StartMapPath), true, TEXT("listen?Slot=0"));
}

bool UNonGameInstance::JoinRoom(const FString& Address)
{
    const FString Clean = Address.TrimStartAndEnd();
    if (Clean.IsEmpty())
    {
        return false;
    }
    // 주소로 쓸 수 있는 글자만 (맵 경로나 URL 옵션이 들어가는 것 방지)
    for (const TCHAR Ch : Clean)
    {
        const bool bAscii = Ch < 128;
        if (!bAscii || !(FChar::IsAlnum(Ch) || Ch == TEXT('.') || Ch == TEXT(':') || Ch == TEXT('-')))
        {
            return false;
        }
    }

    CurrentSlotIndex = 0;
    bReturningToTown = false;
    PendingTitleMessage = FText::GetEmpty();
    bJoining = true;
    UE_LOG(LogTemp, Log, TEXT("[Title] 참가하기 %s"), *Clean);
    GetTimerManager().SetTimer(JoinTimer, this, &UNonGameInstance::HandleJoinTimeout, JoinTimeoutSeconds, false);
    UGameplayStatics::OpenLevel(this, FName(*Clean), true, TEXT("Slot=0"));
    return true;
}

void UNonGameInstance::HandleJoinTimeout()
{
    // 연결이 끝나 맵을 여는 중이면(PendingNetGame 없음) 그대로 둠
    const FWorldContext* Context = GetWorldContext();
    if (!bJoining || !Context || !Context->PendingNetGame || !GEngine)
    {
        return;
    }
    UE_LOG(LogTemp, Warning, TEXT("[Title] 참가하기 시간 초과 (%.0f초)"), JoinTimeoutSeconds);
    bJoining = false;  // 취소하면서 오는 실패 알림은 무시
    GEngine->CancelPending(GetWorld());
    SetTitleMessage(LOCTEXT("JoinFailed", "접속하지 못했습니다. 주소와 방이 열려 있는지 확인해 주세요."));
}

FText UNonGameInstance::ConsumeTitleMessage()
{
    const FText Out = PendingTitleMessage;
    PendingTitleMessage = FText::GetEmpty();
    return Out;
}

void UNonGameInstance::SetTitleMessage(const FText& Message)
{
    // 실패 하나에 알림이 여러 번 올 수 있고, 엔진이 이어서 기본 맵(타이틀)을 다시 열 수도 있으므로 다음 타이틀까지 남겨 둔다
    PendingTitleMessage = Message;
    OnTitleMessage.Broadcast(Message);
}

void UNonGameInstance::HandleNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& ErrorString)
{
    // 접속하는 중에는 월드가 없을 수 있음. 방장 쪽에서 파티원이 끊긴 알림은 무시
    const bool bMine = World ? (World->GetGameInstance() == this) : bJoining;
    const bool bClient = bJoining || (World && World->GetNetMode() == NM_Client);
    if (!bMine || !bClient)
    {
        return;
    }
    UE_LOG(LogTemp, Warning, TEXT("[Title] 네트워크 실패 %s: %s"), ENetworkFailure::ToString(FailureType), *ErrorString);

    if (FailureType == ENetworkFailure::OutdatedClient || FailureType == ENetworkFailure::OutdatedServer)
    {
        SetTitleMessage(LOCTEXT("VersionMismatch", "방과 게임 버전이 다릅니다."));
    }
    else if (bJoining)
    {
        SetTitleMessage(LOCTEXT("JoinFailed", "접속하지 못했습니다. 주소와 방이 열려 있는지 확인해 주세요."));
    }
    else
    {
        SetTitleMessage(LOCTEXT("ConnectionLost", "방과의 연결이 끊겼습니다."));
    }
    bJoining = false;
}

void UNonGameInstance::HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString)
{
    const bool bMine = World ? (World->GetGameInstance() == this) : bJoining;
    if (!bMine)
    {
        return;
    }
    UE_LOG(LogTemp, Warning, TEXT("[Title] 이동 실패 %s: %s"), ETravelFailure::ToString(FailureType), *ErrorString);
    SetTitleMessage(bJoining
        ? LOCTEXT("JoinFailed", "접속하지 못했습니다. 주소와 방이 열려 있는지 확인해 주세요.")
        : LOCTEXT("TravelFailed", "맵을 열지 못했습니다."));
    bJoining = false;
}

bool UNonGameInstance::TryReturnToTown(UWorld* World, UNetDriver* NetDriver)
{
    // 게임 맵에서 방에 접속해 있던 경우만. 접속 중인 드라이버(PendingNetGame)의 실패는 NetDriver가 월드의 것과 다르다
    if (bJoining || !World || World->bIsTearingDown || World->GetGameInstance() != this
        || !NetDriver || NetDriver != World->GetNetDriver() || NetDriver->GetNetMode() != NM_Client)
    {
        return false;
    }
    const FString MapName = World->GetMapName();
    if (MapName.Contains(TEXT("Lobby")) || MapName.Contains(TEXT("Title")))
    {
        return false;
    }

    const FWorldContext* Context = GetWorldContext();
    if (!Context || Context->PendingNetGame)
    {
        return false;
    }
    if (bReturningToTown)
    {
        // 실패 하나에 여러 번 불림: 이동 대기 중이면 그대로, 이동이 이미 실패했으면 타이틀로
        return !Context->TravelURL.IsEmpty();
    }

    UE_LOG(LogTemp, Log, TEXT("[Title] 방과의 연결이 끊김 -> 혼자 마을로"));
    CurrentSlotIndex = 0;
    bReturningToTown = true;
    bHubClosed = true;
    UGameplayStatics::OpenLevel(this, FName(StartMapPath), true, TEXT("Slot=0"));
    return true;
}

bool UNonGameInstance::ConsumeReturnedToTown()
{
    if (!bReturningToTown)
    {
        return false;
    }
    bReturningToTown = false;
    PendingTitleMessage = FText::GetEmpty();
    return true;
}

bool UNonGameInstance::RemoveLocalPlayer(ULocalPlayer* ExistingPlayer)
{
    USaveGameSubsystem* SaveSys = GetSubsystem<USaveGameSubsystem>();
    if (SaveSys && SaveSys->IsSaveReady() && ExistingPlayer == GetFirstGamePlayer())
    {
        SaveSys->SaveGame();
    }
    return Super::RemoveLocalPlayer(ExistingPlayer);
}

FString UNonGameInstance::GetCharacterSaveSlotName() const
{
    return GetSaveSlotName(0);
}

FString UNonGameInstance::GetSaveSlotName(int32 SlotIndex) const
{
    FString SlotName = FString::Printf(TEXT("Slot%d"), SlotIndex);

#if WITH_EDITOR
    // 에디터 PIE(Play In Editor) 실행 중이면, 클라이언트별로 슬롯을 분리함
    if (GIsEditor)
    {
        // WorldContext를 통해 PIE 인스턴스 번호 확인 (0, 1, 2...)
        if (const FWorldContext* CurrentContext = GetWorldContext())
        {
            // PIEInstance: 서버=0(Ded) or 리슨서버, 클라1=1, 클라2=2 ... 등등 (모드마다 다름)
            // PlayAsClient(NetMode=Client)일 때: 
            // - EditorWorld는 보통 PIEInstance가 할당됨.
            int32 PIEIndex = CurrentContext->PIEInstance;
            
            // -1이면 PIE가 아님 (일반 에디터 월드)
            if (PIEIndex != -1)
            {
                // 예: "PIE_1_Slot0"
                return FString::Printf(TEXT("PIE_%d_%s"), PIEIndex, *SlotName);
            }
        }
    }
#endif

    return SlotName;
}

#undef LOCTEXT_NAMESPACE

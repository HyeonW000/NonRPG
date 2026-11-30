#include "Core/LobbyPlayerController.h"
#include "Blueprint/UserWidget.h"
#include "Kismet/GameplayStatics.h" // [New] for GetAllActorsWithTag
#include "TimerManager.h" // [New] for Timer
#include "System/NonGameInstance.h" // [New]
#include "System/NonSaveGame.h"
#include "System/SaveGameSubsystem.h"
#include "Equipment/EquipmentComponent.h"
#include "UI/NonTitleWidget.h"

ALobbyPlayerController::ALobbyPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void ALobbyPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// 로컬 플레이어 컨트롤러인 경우에만 UI 띄우기 (서버/다른 클라 제외)
	if (IsLocalController())
	{
		// [Optimization] 자주 쓰는 카메라는 미리 찾아서 캐싱해둔다. (매번 검색 비용 절약)
		TArray<AActor*> FoundActors;
		UGameplayStatics::GetAllActorsWithTag(GetWorld(), LobbyCameraTag, FoundActors);
		if (FoundActors.Num() > 0) CachedLobbyCameraActor = FoundActors[0];

		FoundActors.Empty();
		UGameplayStatics::GetAllActorsWithTag(GetWorld(), CreationCameraTag, FoundActors);
		if (FoundActors.Num() > 0) CachedCreationCameraActor = FoundActors[0];

		// 처음 켰을 때는 "아무 키", 게임에서 돌아왔으면 메뉴부터
		bool bOpenMenu = false;
		if (UNonGameInstance* GI = Cast<UNonGameInstance>(GetGameInstance()))
		{
			bOpenMenu = GI->bSkipTitle;
			GI->bSkipTitle = false; // 일회성이므로 리셋
		}
		ShowTitle(bOpenMenu);

		// 초기 카메라 설정
		SetViewToCameraWithTag(LobbyCameraTag);
	}
}

void ALobbyPlayerController::ShowTitle(bool bOpenMenu)
{
	if (!IsLocalController()) return;

	if (CurrentWidget)
	{
		CurrentWidget->RemoveFromParent();
		CurrentWidget = nullptr;
	}

	if (TitleWidgetClass)
	{
		if (UUserWidget* Widget = CreateWidget<UUserWidget>(this, TitleWidgetClass))
		{
			Widget->AddToViewport();
			CurrentWidget = Widget;

			if (UNonTitleWidget* Title = Cast<UNonTitleWidget>(Widget))
			{
				if (bOpenMenu)
				{
					Title->OpenMenu();
				}
			}

			FInputModeUIOnly InputMode;
			InputMode.SetWidgetToFocus(Widget->TakeWidget());
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			SetInputMode(InputMode);
			bShowMouseCursor = true;
		}
	}

	RefreshLobbyCharacter();
	SetViewToCameraWithTag(LobbyCameraTag, 0.0f);
}

void ALobbyPlayerController::RefreshLobbyCharacter()
{
	UWorld* World = GetWorld();
	if (!World || !IsLocalController()) return;

	const UNonSaveGame* Save = nullptr;
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const USaveGameSubsystem* SaveSys = GI->GetSubsystem<USaveGameSubsystem>())
		{
			Save = SaveSys->LoadCharacterSave();
		}
	}

	for (int32 Index = 0; Index < 3; ++Index)
	{
		TArray<AActor*> Actors;
		UGameplayStatics::GetAllActorsWithTag(World, *FString::Printf(TEXT("LobbyChar%d"), Index), Actors);
		const bool bShow = Index == 0 && Save != nullptr;
		for (AActor* Actor : Actors)
		{
			Actor->SetActorHiddenInGame(!bShow);
			if (bShow)
			{
				if (UEquipmentComponent* Equip = Actor->FindComponentByClass<UEquipmentComponent>())
				{
					Equip->RestoreEquippedItemsFromSave(Save->EquippedItems);
				}
			}
		}
	}
}

#include "UI/CharacterCreationWidget.h" // [New] 헤더 필요 (Cast 등 위해)

void ALobbyPlayerController::StartCharacterCreation(int32 SlotIndex)
{
	if (!IsLocalController()) return;

	// 기존 위젯(선택창) 제거
	if (CurrentWidget)
	{
		CurrentWidget->RemoveFromParent();
		CurrentWidget = nullptr;
	}

	// 캐릭터 생성창 생성
	if (CharacterCreationWidgetClass)
	{
		if (UUserWidget* Widget = CreateWidget<UUserWidget>(this, CharacterCreationWidgetClass))
		{
			// [Important] 슬롯 번호 전달!
			if (UCharacterCreationWidget* CreationWidget = Cast<UCharacterCreationWidget>(Widget))
			{
				CreationWidget->TargetSlotIndex = SlotIndex;
			}
			
			Widget->AddToViewport();
			CurrentWidget = Widget;
		}
	}

	// [New] 생성용 카메라로 즉시 전환
	SetViewToCameraWithTag(CreationCameraTag, 0.0f);
}

void ALobbyPlayerController::OnCharacterCreationFinished()
{
	// [Fix] UI가 닫히거나 캐릭터가 Destroy되는 과정과 충돌할 수 있으므로, 아주 짧은 딜레이 후 실행
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		// 타이틀 메뉴로 복귀 (카메라·입력 모드·로비 캐릭터도 함께 맞춤)
		ShowTitle(true);
	}), 0.1f, false);
}

void ALobbyPlayerController::SetViewToCameraWithTag(FName Tag, float BlendTime)
{
	if (Tag.IsNone()) return;

	AActor* TargetActor = nullptr;

	// 1. 캐싱된 카메라 우선 확인
	if (Tag == LobbyCameraTag && CachedLobbyCameraActor)
	{
		TargetActor = CachedLobbyCameraActor;
	}
	else if (Tag == CreationCameraTag && CachedCreationCameraActor)
	{
		TargetActor = CachedCreationCameraActor;
	}
	else
	{
		// 2. 캐싱된 게 없으면 태그로 검색 (Fallback)
		TArray<AActor*> FoundActors;
		UGameplayStatics::GetAllActorsWithTag(GetWorld(), Tag, FoundActors);
		if (FoundActors.Num() > 0)
		{
			TargetActor = FoundActors[0];
		}
	}

	if (TargetActor)
	{
		SetViewTargetWithBlend(TargetActor, BlendTime); 
	}
	else
	{
	}
}

void ALobbyPlayerController::ServerStartGame_Implementation(const FString& MapName)
{
    if (UWorld* World = GetWorld())
    {
        // 리슨 서버로 실행하여 연결된 클라이언트들을 데리고 이동
        World->ServerTravel(MapName + TEXT("?listen"));
    }
}

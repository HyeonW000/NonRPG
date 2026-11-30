#include "Core/NonPlayerController.h"
#include "Core/NonGameplayTags.h"
#include "Character/NonDeathComponent.h"
#include "Core/NonGameMode.h"       // [New]
#include "Kismet/GameplayStatics.h" // [New]
#include "Net/UnrealNetwork.h"      // [New]
#include "Engine/NetConnection.h"
#include "System/NonGameInstance.h" // [New]
#include "System/SaveGameSubsystem.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"

#include "Character/NonCharacterBase.h"
#include "Ability/NonAttributeSet.h"
#include "Character/BossCharacter.h"
#include "Core/NonUIManagerComponent.h"
#include "Equipment/EquipmentComponent.h"
#include "Inventory/InventoryComponent.h"
#include "Interaction/NonInteractableInterface.h"
#include "UI/CharacterCreationWidget.h" // [New]
#include "UI/QuickSlot/QuickSlotManager.h"
#include "UI/InGameHUD.h"
#include "UI/Chat/ChatBoxWidget.h"
#include "UI/Loading/LoadingScreenWidget.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/VerticalBox.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Camera/PlayerCameraManager.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWidget.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "GameplayTagContainer.h"

#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Character.h"
#include "Inventory/InventoryComponent.h"
#include "Inventory/InventoryItem.h"
#include "UI/PlayerInteractionMenuWidget.h"
#include "UI/InteractionRequestWidget.h"
#include "System/PartyComponent.h"
#include "System/TradeComponent.h"

// 상호작용용 트레이스 채널 (프로젝트 세팅에서 만든 Interact 채널이
// GameTraceChannel1 이라는 가정)
static const ECollisionChannel InteractChannel =
    ECollisionChannel::ECC_GameTraceChannel1;
// IMC에서 액션을 이름으로 찾아오는 헬퍼 (UE5.5)
static const UInputAction *FindActionInIMC(const UInputMappingContext *IMC,
                                           FName ActionName) {
  if (!IMC)
    return nullptr;

  // 반환은 TConstArrayView<FEnhancedActionKeyMapping>
  const TConstArrayView<FEnhancedActionKeyMapping> Mappings =
      IMC->GetMappings();

  for (const FEnhancedActionKeyMapping &Map : Mappings) {
    if (Map.Action && Map.Action->GetFName() == ActionName) {
      return Map.Action
          .Get(); // TObjectPtr<const UInputAction> → const UInputAction*
    }
  }
  return nullptr;
}

// 이름으로 찾아 바인딩(없으면 로그만)
template <typename UserClass, typename FuncType>
static void BindIfFound(UEnhancedInputComponent *EIC,
                        const UInputMappingContext *IMC,
                        const TCHAR *ActionName, ETriggerEvent Event,
                        UserClass *Obj, FuncType Func) {
  if (!EIC || !IMC)
    return;

  if (const UInputAction *IA = FindActionInIMC(IMC, FName(ActionName))) {
    EIC->BindAction(IA, Event, Obj, Func);
  } else {
  }
}

ANonPlayerController::ANonPlayerController() {
  bShowMouseCursor = false;

  PartyComponent = CreateDefaultSubobject<UPartyComponent>(TEXT("PartyComponent"));
  TradeComponent = CreateDefaultSubobject<UTradeComponent>(TEXT("TradeComponent"));

  // [UI|Interaction] 위젯 클래스는 BP_NonPlayerController Class Defaults에서 지정 (C++에 경로를 두지 않음)
}

UPartyComponent* ANonPlayerController::GetPartyComponent()
{
  if (!PartyComponent)
  {
    PartyComponent = FindComponentByClass<UPartyComponent>();
    if (!PartyComponent)
    {
      PartyComponent = NewObject<UPartyComponent>(this, TEXT("PartyComponent_Auto"));
      PartyComponent->RegisterComponent();
    }
  }
  return PartyComponent;
}

UTradeComponent* ANonPlayerController::GetTradeComponent()
{
  if (!TradeComponent)
  {
    TradeComponent = FindComponentByClass<UTradeComponent>();
    if (!TradeComponent)
    {
      TradeComponent = NewObject<UTradeComponent>(this, TEXT("TradeComponent_Auto"));
      TradeComponent->RegisterComponent();
    }
  }
  return TradeComponent;
}

void ANonPlayerController::BeginPlay() {
  Super::BeginPlay();

  if (ULocalPlayer *LP = GetLocalPlayer()) {
    if (UEnhancedInputLocalPlayerSubsystem *Subsys =
            ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(
                LP)) {
      if (IMC_Default)
        Subsys->AddMappingContext(IMC_Default, 0);
      if (IMC_QuickSlots)
        Subsys->AddMappingContext(IMC_QuickSlots, 1);
    }
  }

  if (FSlateApplication::IsInitialized()) {
    FSlateApplication::Get().SetDragTriggerDistance(1);
  }

  // 허브 서버에 클라이언트로 접속해 있으면 주소를 기억 (캐릭터 선택 후 같은 서버로 재접속용)
  if (IsLocalController() && GetNetMode() == NM_Client) {
    if (UWorld *W = GetWorld()) {
      if (!W->URL.Host.IsEmpty()) {
        if (UNonGameInstance *GI = Cast<UNonGameInstance>(GetGameInstance())) {
          GI->NotifyEnteredGame();
          GI->HubServerAddress = FString::Printf(TEXT("%s:%d"), *W->URL.Host, W->URL.Port);
          UE_LOG(LogTemp, Log, TEXT("[Hub] remembered hub server %s"), *GI->HubServerAddress);
        }
      }
    }
  }

  // [New] 로비(UI Only)에서 넘어왔을 때를 대비해 강제로 Game Only로 설정
  if (IsLocalController()) {
    // 내 캐릭터가 이미 있는지 확인
    ANonCharacterBase *MyChar = Cast<ANonCharacterBase>(GetPawn());

    if (MyChar) {
      // 캐릭터가 있으면 게임 시작
      FInputModeGameOnly GameMode;
      SetInputMode(GameMode);
      bShowMouseCursor = false;
      bEnableClickEvents = false;
      bEnableMouseOverEvents = false;
    } else {
      // 캐릭터가 없어도, 로비에서 넘어와서 스폰 대기 중인지 확인
      int32 PendingSlotIndex = -1;
      if (UNonGameInstance *GI = Cast<UNonGameInstance>(GetGameInstance())) {
        // 인덱스가 유효한지 (-1이 아닌지) 확인
        if (GI->CurrentSlotIndex >= 0) {
          PendingSlotIndex = GI->CurrentSlotIndex;
        }
      }

      if (PendingSlotIndex >= 0) {
        // 서버에 스폰 요청
        ServerSpawnCharacter(PendingSlotIndex);
      } else {
        // 캐릭터도 없고, 대기 중인 슬롯도 없음 (예: 파티원 따라 강제 이동된
        // 경우)

        UWorld *World = GetWorld();
        FString CurrentMapName = (World ? World->GetMapName() : TEXT(""));
        CurrentMapName.RemoveFromStart(World->StreamingLevelsPrefix);

        if (CurrentMapName.Contains(TEXT("Lobby")) ||
            CurrentMapName.Contains(TEXT("Title"))) {
          // 로비에서는 타이틀 화면
          ShowTitleUI();
        } else {
          // 이미 게임 맵에 들어와 있다면 -> 바로 임시 캐릭터 스폰 (테스트용)
          if (UNonGameInstance *GI =
                  Cast<UNonGameInstance>(GetGameInstance())) {
            GI->CurrentSlotIndex =
                0; // 혹시라도 다른 로직이 참조할 수 있으므로 GI에 박아둠
          }
          ServerSpawnCharacter(0);
        }
      }
    }
  }
}

void ANonPlayerController::OnPossess(APawn *InPawn) {
  Super::OnPossess(InPawn);
  // Server: SetPawn이 호출되긴 하지만, 명시적으로 여기서도 갱신
  CachedChar = Cast<ANonCharacterBase>(InPawn);
  CachedQuick =
      (InPawn ? InPawn->FindComponentByClass<UQuickSlotManager>() : nullptr);

  // [New] 빙의가 완료된 시점에 HUD 초기화 및 갱신을 보장
  if (InPawn && IsLocalController()) {
    if (UNonUIManagerComponent *UIMan =
            InPawn->FindComponentByClass<UNonUIManagerComponent>()) {
      UIMan->InitHUD();
      UIMan->RefreshHUDState(); // 스탯/직업 즉시 갱신
    }
  }
}

void ANonPlayerController::SetPawn(APawn *InPawn) {
  Super::SetPawn(InPawn);

  // [Fix] Client/Server 모두 폰이 변경될 때 캐싱 갱신
  CachedChar = Cast<ANonCharacterBase>(InPawn);
  CachedQuick =
      (InPawn ? InPawn->FindComponentByClass<UQuickSlotManager>() : nullptr);

}

// ───── [Debug] 보스 테스트용 콘솔 명령 ─────
namespace NonDebug {
static ABossCharacter *FindNearestBoss(UWorld *World, const APawn *From) {
  ABossCharacter *Best = nullptr;
  float BestDistSq = TNumericLimits<float>::Max();
  if (!World) {
    return nullptr;
  }
  for (TActorIterator<ABossCharacter> It(World); It; ++It) {
    ABossCharacter *Boss = *It;
    if (!Boss || Boss->IsDead()) {
      continue;
    }
    const float DistSq = From ? FVector::DistSquared(From->GetActorLocation(), Boss->GetActorLocation()) : 0.f;
    if (DistSq < BestDistSq) {
      BestDistSq = DistSq;
      Best = Boss;
    }
  }
  return Best;
}
} // namespace NonDebug

void ANonPlayerController::NonBossGroggy() {
#if !UE_BUILD_SHIPPING
  Server_DebugBossGroggy();
#endif
}

void ANonPlayerController::NonBossBreakPart(const FString &PartName) {
#if !UE_BUILD_SHIPPING
  Server_DebugBossBreakPart(PartName.IsEmpty() ? NAME_None : FName(*PartName));
#endif
}

void ANonPlayerController::Server_DebugBossGroggy_Implementation() {
#if !UE_BUILD_SHIPPING
  ABossCharacter *Boss = NonDebug::FindNearestBoss(GetWorld(), GetPawn());
  if (!Boss) {
    UE_LOG(LogTemp, Warning, TEXT("[Debug] NonBossGroggy: 살아 있는 보스가 없음"));
    return;
  }
  Boss->AddGroggy(Boss->GroggyMax, GetPawn());
  UE_LOG(LogTemp, Warning, TEXT("[Debug] NonBossGroggy: %s (이미 그로기/페이즈 전환 중이면 무시됨)"), *Boss->GetName());
#endif
}

void ANonPlayerController::Server_DebugBossBreakPart_Implementation(FName PartName) {
#if !UE_BUILD_SHIPPING
  ABossCharacter *Boss = NonDebug::FindNearestBoss(GetWorld(), GetPawn());
  if (!Boss) {
    UE_LOG(LogTemp, Warning, TEXT("[Debug] NonBossBreakPart: 살아 있는 보스가 없음"));
    return;
  }

  FName Part = PartName;
  if (Part.IsNone()) {
    for (const TPair<FName, float> &Pair : Boss->PartHealthMap) {
      if (!Boss->BrokenParts.Contains(Pair.Key)) {
        Part = Pair.Key;
        break;
      }
    }
  }

  if (Part.IsNone() || !Boss->PartHealthMap.Contains(Part)) {
    FString Names;
    for (const TPair<FName, float> &Pair : Boss->PartHealthMap) {
      Names += Pair.Key.ToString() + (Boss->BrokenParts.Contains(Pair.Key) ? TEXT("(파괴됨) ") : TEXT(" "));
    }
    UE_LOG(LogTemp, Warning, TEXT("[Debug] NonBossBreakPart: 부위 '%s' 없음. 등록된 부위: %s"), *Part.ToString(), *Names);
    return;
  }
  if (Boss->BrokenParts.Contains(Part)) {
    UE_LOG(LogTemp, Warning, TEXT("[Debug] NonBossBreakPart: %s 의 '%s' 는 이미 파괴됨"), *Boss->GetName(), *Part.ToString());
    return;
  }

  Boss->ProcessPartDamage(Part, 1.0e9f);
  UE_LOG(LogTemp, Warning, TEXT("[Debug] NonBossBreakPart: %s 의 '%s' 파괴"), *Boss->GetName(), *Part.ToString());
#endif
}

void ANonPlayerController::Server_CheatAddItems_Implementation(
    const TArray<FName> &ItemIds, int32 QuantityPerItem) {
  // 테스트용 치트: 배포(Shipping) 빌드에서는 무시. 에디터(PIE)와 Development 패키징에서는 그대로 동작
#if !UE_BUILD_SHIPPING
  if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetPawn())) {
    if (UInventoryComponent *InvComp =
            Char->FindComponentByClass<UInventoryComponent>()) {
      InvComp->AddMultipleItems(ItemIds, QuantityPerItem);
    }
  }
#endif
}

TSharedPtr<SViewport>
ANonPlayerController::GetGameViewportSViewport(UWorld *World) {
  if (!World)
    return nullptr;
  if (UGameViewportClient *GVC = World->GetGameViewport()) {
    return GVC->GetGameViewportWidget();
  }
  return nullptr;
}

void ANonPlayerController::PlayerTick(float DeltaTime) {
  Super::PlayerTick(DeltaTime);

  if (FSlateApplication::IsInitialized() &&
      FSlateApplication::Get().IsDragDropping()) {
    FInputModeGameAndUI Mode;
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    Mode.SetHideCursorDuringCapture(false);
    Mode.SetWidgetToFocus(nullptr);
    SetInputMode(Mode);

    if (TSharedPtr<SViewport> VP = GetGameViewportSViewport(GetWorld())) {
      const uint32 UserIdx = FSlateApplication::Get().GetUserIndexForKeyboard();
      FSlateApplication::Get().SetUserFocus(
          UserIdx, StaticCastSharedPtr<SWidget>(VP), EFocusCause::SetDirectly);
      FSlateApplication::Get().SetKeyboardFocus(VP, EFocusCause::SetDirectly);
    }
  }

  UpdateInteractFocus(DeltaTime);

  // [New] 대화 쿨다운 갱신
  if (DialogueEndCooldown > 0.f) {
    DialogueEndCooldown -= DeltaTime;
  }

  // 🏃 [Auto-Run] 자동 달리기 프레임 처리
  if (bIsAutoRunning) {
    ProcessAutoRun();
  }
}

void ANonPlayerController::SetupInputComponent() {
  Super::SetupInputComponent();

  // ── [전역 단축키] 파티/거래/결투 알림 팝업 수락(Y) / 거절(N) 바인딩 ──
  if (InputComponent)
  {
    InputComponent->BindKey(EKeys::Y, IE_Pressed, this, &ANonPlayerController::OnHotkeyAcceptRequest);
    InputComponent->BindKey(EKeys::N, IE_Pressed, this, &ANonPlayerController::OnHotkeyDeclineRequest);
  }

  UEnhancedInputComponent *EIC = Cast<UEnhancedInputComponent>(InputComponent);
  if (!EIC)
    return;

  // 기본 IMC에서 자동 바인딩 (이전 방식: 이름 검색) -> [Change] 명시적 Property
  // 사용 BindIfFound(EIC, IMC_Default, TEXT("IA_Move"),
  // ETriggerEvent::Triggered, this, &ThisClass::OnMove); // 캐릭터에서 처리함
  // BindIfFound(EIC, IMC_Default, TEXT("IA_Look"), ETriggerEvent::Triggered,
  // this, &ThisClass::OnLook); // 캐릭터에서 처리함

  // 캐릭터 Movement는 캐릭터(SetupPlayerInputComponent)에서 직접 바인딩하므로
  // 여기서는 생략 능.
  // -> [Refactor] 사용자의 요청으로 Controller로 통합.

  // Movement & Combat
  if (IA_Move)
    EIC->BindAction(IA_Move, ETriggerEvent::Triggered, this,
                    &ThisClass::OnMove);
  if (IA_Look)
    EIC->BindAction(IA_Look, ETriggerEvent::Triggered, this,
                    &ThisClass::OnLook);

  if (IA_Jump) {
    EIC->BindAction(IA_Jump, ETriggerEvent::Started, this,
                    &ThisClass::OnJumpStart);
    EIC->BindAction(IA_Jump, ETriggerEvent::Completed, this,
                    &ThisClass::OnJumpStop);
  }

  if (IA_Attack)
    EIC->BindAction(IA_Attack, ETriggerEvent::Started, this,
                    &ThisClass::OnAttack);
  if (IA_Dodge)
    EIC->BindAction(IA_Dodge, ETriggerEvent::Started, this,
                    &ThisClass::OnDodge);

  if (IA_Guard) {
    EIC->BindAction(IA_Guard, ETriggerEvent::Started, this,
                    &ThisClass::OnGuardPressed);
    EIC->BindAction(IA_Guard, ETriggerEvent::Completed, this,
                    &ThisClass::OnGuardReleased);
    EIC->BindAction(IA_Guard, ETriggerEvent::Canceled, this,
                    &ThisClass::OnGuardReleased);
  }

  // UI 관련 기능은 여기서 바인딩.
  if (IA_Inventory) {
    EIC->BindAction(IA_Inventory, ETriggerEvent::Started, this,
                    &ThisClass::OnInventory);
  }

  if (IA_SkillWindow)
    EIC->BindAction(IA_SkillWindow, ETriggerEvent::Started, this,
                    &ThisClass::OnToggleSkillWindow);
  if (IA_CharacterWindow)
    EIC->BindAction(IA_CharacterWindow, ETriggerEvent::Started, this,
                    &ThisClass::OnToggleCharacterWindow);
  if (IA_Interact)
    EIC->BindAction(IA_Interact, ETriggerEvent::Started, this,
                    &ANonPlayerController::OnInteract);
  if (IA_ESC)
    EIC->BindAction(IA_ESC, ETriggerEvent::Started, this,
                    &ANonPlayerController::OnEsc);
  if (IA_ToggleArmed)
    EIC->BindAction(IA_ToggleArmed, ETriggerEvent::Started, this,
                    &ThisClass::OnToggleArmed);
  if (IA_CursorToggle)
    EIC->BindAction(IA_CursorToggle, ETriggerEvent::Started, this,
                    &ThisClass::ToggleCursorLook);
  if (IA_Zoom)
    EIC->BindAction(IA_Zoom, ETriggerEvent::Triggered, this,
                    &ThisClass::OnZoom);
  if (IA_Chat)
    EIC->BindAction(IA_Chat, ETriggerEvent::Started, this,
                    &ThisClass::OnToggleChat);
  if (IA_AutoRun)
    EIC->BindAction(IA_AutoRun, ETriggerEvent::Started, this,
                    &ThisClass::ToggleAutoRun);

  // 퀵슬롯 IMC가 있으면 자동 바인딩 (여전히 이름 규칙 사용 - 퀵슬롯은 1~0
  // 규칙적이므로 유지해도 됨) 혹은 개별 Property로 뺄 수도 있지만, 슬롯이
  // 많으므로 기존 방식 유지 또는 리팩토링 고려. 일단 기존 코드가 IMC_Default에
  // 의존하던 부분만 제거.

  // QuickSlot은 예외적으로 "IA_QS_1" 등 이름을 그대로 씀 (필요하면 이것도
  // Property화 가능)
  if (IMC_QuickSlots) {
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_1"), ETriggerEvent::Started,
                this, &ThisClass::OnQS1);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_2"), ETriggerEvent::Started,
                this, &ThisClass::OnQS2);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_3"), ETriggerEvent::Started,
                this, &ThisClass::OnQS3);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_4"), ETriggerEvent::Started,
                this, &ThisClass::OnQS4);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_5"), ETriggerEvent::Started,
                this, &ThisClass::OnQS5);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_6"), ETriggerEvent::Started,
                this, &ThisClass::OnQS6);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_7"), ETriggerEvent::Started,
                this, &ThisClass::OnQS7);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_8"), ETriggerEvent::Started,
                this, &ThisClass::OnQS8);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_9"), ETriggerEvent::Started,
                this, &ThisClass::OnQS9);
    BindIfFound(EIC, IMC_QuickSlots, TEXT("IA_QS_0"), ETriggerEvent::Started,
                this, &ThisClass::OnQS0);
  }
}

// QuickSlot
void ANonPlayerController::OnQS0(const FInputActionInstance &) {
  HandleQuickSlot(10);
}
void ANonPlayerController::OnQS1(const FInputActionInstance &) {
  HandleQuickSlot(1);
}
void ANonPlayerController::OnQS2(const FInputActionInstance &) {
  HandleQuickSlot(2);
}
void ANonPlayerController::OnQS3(const FInputActionInstance &) {
  HandleQuickSlot(3);
}
void ANonPlayerController::OnQS4(const FInputActionInstance &) {
  HandleQuickSlot(4);
}
void ANonPlayerController::OnQS5(const FInputActionInstance &) {
  HandleQuickSlot(5);
}
void ANonPlayerController::OnQS6(const FInputActionInstance &) {
  HandleQuickSlot(6);
}
void ANonPlayerController::OnQS7(const FInputActionInstance &) {
  HandleQuickSlot(7);
}
void ANonPlayerController::OnQS8(const FInputActionInstance &) {
  HandleQuickSlot(8);
}
void ANonPlayerController::OnQS9(const FInputActionInstance &) {
  HandleQuickSlot(9);
}

void ANonPlayerController::ToggleAutoRun() {
  SetAutoRunning(!bIsAutoRunning);
}

void ANonPlayerController::SetAutoRunning(bool bEnable) {
  if (bEnable) {
    if (!CachedChar || CachedChar->IsDead()) {
      bIsAutoRunning = false;
      return;
    }
    if (UNonUIManagerComponent *UIMan = CachedChar->FindComponentByClass<UNonUIManagerComponent>()) {
      if (UIMan->IsDialogueActive() || UIMan->IsMerchantShopOpen()) {
        bIsAutoRunning = false;
        return;
      }
    }
    bIsAutoRunning = true;
  } else {
    bIsAutoRunning = false;
  }
}


bool ANonPlayerController::IsActionInputBlocked() const {
  // 잡힘 태그는 서버가 클라이언트까지 복제하므로 본인 화면에서도 바로 막힘
  if (const ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetPawn())) {
    if (const UAbilitySystemComponent *ASC = Char->GetAbilitySystemComponent()) {
      return ASC->HasMatchingGameplayTag(NonTags::State_Grabbed.GetTag());
    }
  }
  return false;
}

void ANonPlayerController::ProcessAutoRun() {
  if (IsActionInputBlocked()) {
    return;
  }
  if (!CachedChar || CachedChar->IsDead()) {
    bIsAutoRunning = false;
    return;
  }

  if (UNonUIManagerComponent *UIMan = CachedChar->FindComponentByClass<UNonUIManagerComponent>()) {
    if (UIMan->IsDialogueActive() || UIMan->IsMerchantShopOpen()) {
      bIsAutoRunning = false;
      return;
    }
  }

  // 카메라가 바라보는 전방(Forward) 방향으로 1.0 입력 공급
  const FRotator Rotation = GetControlRotation();
  const FRotator YawRotation(0, Rotation.Yaw, 0);
  const FVector Forward = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);

  CachedChar->AddMovementInput(Forward, 1.0f);
}

void ANonPlayerController::OnMove(const FInputActionValue &Value) {
  if (IsActionInputBlocked()) {
    return;
  }
  if (CachedChar && CachedChar->IsGuardImpactActive()) {
    return;
  }

  const FVector2D MoveVal = Value.Get<FVector2D>();

  // 🏃 자동 달리기 중 이동 입력 처리:
  // 전/후 입력(W, S: MoveVal.Y)이 감지되면 자동 달리기를 해제하지만,
  // 좌/우 입력(A, D: MoveVal.X)은 자동 달리기를 풀지 않고 방향 조절을 허용합니다!
  if (bIsAutoRunning && FMath::Abs(MoveVal.Y) > 0.1f) {
    SetAutoRunning(false);
  }

  if (CachedChar)
    CachedChar->MoveInput(Value);
}
void ANonPlayerController::OnLook(const FInputActionValue &Value) {
  if (CachedChar)
    CachedChar->LookInput(Value);
}
void ANonPlayerController::OnZoom(const FInputActionValue &Value) {
  // 마우스 커서가 UI 위에 있다면 줌을 무시합니다 (인벤토리 스크롤 등과 겹치는 문제 방지)
  if (bShowMouseCursor) {
    bool bOverUI = false;
    if (APawn *P = GetPawn()) {
      if (UNonUIManagerComponent *UIMan =
              P->FindComponentByClass<UNonUIManagerComponent>()) {
        bOverUI = UIMan->IsCursorOverUI();
      }
    }
    
    if (bOverUI) {
      return;
    }
  }

  if (CachedChar)
    CachedChar->CameraZoom(Value.Get<float>());
}
void ANonPlayerController::OnJumpStart(const FInputActionValue & /*Value*/) {
  if (IsActionInputBlocked()) {
    return;
  }
  if (!CachedChar)
    return;

  if (CachedChar->IsGuardImpactActive()) {
    return;
  }

  // 캐릭터에서 ASC 꺼내기
  UAbilitySystemComponent *ASC = nullptr;
  if (IAbilitySystemInterface *ASI =
          Cast<IAbilitySystemInterface>(CachedChar)) {
    ASC = ASI->GetAbilitySystemComponent();
  }

  // 태그 있으면 점프 막기
  if (ASC) {
    static const FGameplayTag DodgeTag =
        NonTags::State_Dodge.GetTag();

    static const FGameplayTag AttackTag =
        NonTags::State_Attack.GetTag();

    static const FGameplayTag ComboActiveTag =
        NonTags::Ability_Combo.GetTag();

    static const FGameplayTag SkillTag =
        NonTags::State_Skill.GetTag();

    static const FGameplayTag GuardTag =
        NonTags::State_Guard.GetTag();

    static const FGameplayTag KnockdownTag =
        NonTags::State_Knockdown.GetTag();

    static const FGameplayTag HitTag =
        NonTags::State_HitReacting.GetTag();

    static const FGameplayTag CCTag =
        NonTags::State_CrowdControl.GetTag();

    static const FGameplayTag DeadTag =
        NonTags::State_Dead.GetTag();

    if (ASC->HasMatchingGameplayTag(DodgeTag) ||
        ASC->HasMatchingGameplayTag(AttackTag) ||
        ASC->HasMatchingGameplayTag(ComboActiveTag) ||
        ASC->HasMatchingGameplayTag(SkillTag) ||
        ASC->HasMatchingGameplayTag(GuardTag) ||
        ASC->HasMatchingGameplayTag(KnockdownTag) ||
        ASC->HasMatchingGameplayTag(HitTag) ||
        ASC->HasMatchingGameplayTag(CCTag) ||
        ASC->HasMatchingGameplayTag(DeadTag)) {
      return; // 점프 안 함
    }
  }

  // 캐릭터 점프 가능 여부 최종 확인 후 점프
  if (CachedChar->CanJump()) {
    CachedChar->Jump();
  }
}

void ANonPlayerController::OnJumpStop(const FInputActionValue & /*Value*/) {
  if (CachedChar)
    CachedChar->StopJumping();
}

void ANonPlayerController::OnInteract(
    const FInputActionInstance & /*Instance*/) {
  if (IsActionInputBlocked()) {
    return;
  }
  // ── [F 키 토글] 이미 플레이어 상호작용 메뉴가 열려 있다면 F 키 입력 시 즉시 닫기 ──
  if (PlayerInteractionMenuWidget && PlayerInteractionMenuWidget->IsInViewport() &&
      PlayerInteractionMenuWidget->GetVisibility() == ESlateVisibility::Visible)
  {
      PlayerInteractionMenuWidget->CloseMenu();
      return;
  }

  if (!CachedChar)
    return;

  // ASC 꺼내기
  UAbilitySystemComponent *ASC = nullptr;
  if (IAbilitySystemInterface *ASI =
          Cast<IAbilitySystemInterface>(CachedChar)) {
    ASC = ASI->GetAbilitySystemComponent();
  }

  if (ASC) {
    static const FGameplayTag DodgeTag =
        NonTags::State_Dodge.GetTag();
    static const FGameplayTag AttackTag =
        NonTags::State_Attack.GetTag();
    static const FGameplayTag SkillTag =
        NonTags::State_Skill.GetTag();
    static const FGameplayTag GuardTag =
        NonTags::State_Guard.GetTag();
    static const FGameplayTag ComboTag =
        NonTags::Ability_Combo.GetTag();

    if (ASC->HasMatchingGameplayTag(DodgeTag) ||
        ASC->HasMatchingGameplayTag(AttackTag) ||
        ASC->HasMatchingGameplayTag(SkillTag) ||
        ASC->HasMatchingGameplayTag(GuardTag) ||
        ASC->HasMatchingGameplayTag(ComboTag)) {
      // 전투 중이면 상호작용 무시
      return;
    }
  }

  // ==== 여기부터 캡슐 스윕 대신 포커스 타겟 사용 ====

  AActor *Target = CurrentInteractTarget.Get();
  if (!Target) {
    // 현재 바라보는 상호작용 대상이 없으면 아무 것도 안 함
    return;
  }

  // 💡 [핵심] 대상이 다른 플레이어(ANonCharacterBase)인 경우:
  // 상호작용 메뉴 팝업은 순수 로컬 UI이므로 즉시 내 화면에 메뉴 팝업을 띄움!
  if (ANonCharacterBase* TargetPlayer = Cast<ANonCharacterBase>(Target))
  {
    ShowPlayerInteractionMenu(TargetPlayer);
    return;
  }

  // 혹시 모를 안전 체크 (인터페이스 달려있는지)
  if (!Target->GetClass()->ImplementsInterface(
          UNonInteractableInterface::StaticClass())) {
    return;
  }

  // 실제 상호작용 호출 (서버 권한이 있으면 직접 실행, 클라이언트면 Server RPC로 서버에 요청)
  if (HasAuthority()) {
    INonInteractableInterface::Execute_Interact(Target, CachedChar);
  } else {
    Server_Interact(Target);
  }
}

void ANonPlayerController::Server_Interact_Implementation(AActor* TargetActor) {
  ANonCharacterBase* InteractorChar = CachedChar ? CachedChar : Cast<ANonCharacterBase>(GetPawn());
  if (!TargetActor || !InteractorChar) return;

  if (TargetActor->GetClass()->ImplementsInterface(UNonInteractableInterface::StaticClass())) {
    INonInteractableInterface::Execute_Interact(TargetActor, InteractorChar);
  }
}

bool ANonPlayerController::Server_Interact_Validate(AActor* TargetActor) {
  return true;
}

void ANonPlayerController::OnAttack(const FInputActionValue &Value) {
  if (IsActionInputBlocked()) {
    return;
  }
  // ── [전투 액션 시 자동 달리기 즉시 해제] ──
  if (bIsAutoRunning) {
    SetAutoRunning(false);
  }

  if (bShowMouseCursor) {
    bool bOverUI = false;
    if (APawn *P = GetPawn()) {
      if (UNonUIManagerComponent *UIMan =
              P->FindComponentByClass<UNonUIManagerComponent>()) {
        bOverUI = UIMan->IsCursorOverUI();
      }
    }

    if (!bOverUI) {
      // [New Fix] 마우스 클릭(Pressed) 처리 도중에 즉각 SetInputMode를 하면 Slate 입력 이벤트 스트림이 꼬여서 
      // 화면 회전이 먹통이 되는 고질적 문제를 해결하기 위해, 클릭이 완결된 다음 프레임(0.02초 뒤)에 비동기로 안전하게 인풋을 복구합니다.
      if (UWorld* World = GetWorld()) {
        FTimerHandle TempHandle;
        TWeakObjectPtr<ANonPlayerController> WeakThis(this);
        World->GetTimerManager().SetTimer(TempHandle, [WeakThis]() {
          if (WeakThis.IsValid()) {
            WeakThis->SetShowMouseCursor(false);
            FInputModeGameOnly GameOnly;
            WeakThis->SetInputMode(GameOnly);
            WeakThis->bEnableClickEvents = false;
            WeakThis->bEnableMouseOverEvents = false;

            if (UWorld* InnerWorld = WeakThis->GetWorld()) {
              if (UGameViewportClient* ViewportClient = InnerWorld->GetGameViewport()) {
                ViewportClient->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown);
              }
            }
          }
        }, 0.02f, false);
      }
    }
    return;
  }

  if (CachedChar) {
    CachedChar->HandleAttackInput(Value);

    // [New Fix] 평상시(UI가 없는 일반 필드 전투) 공격 클릭 시에도 마우스 포커스가 미세하게 유실되어 시점이 굳어버리는 고질적 문제를 방지하기 위해,
    // 클릭 처리가 안전하게 소멸된 다음 프레임(0.02초 뒤)에 비동기로 뷰포트 포커스를 강제로 가져오고 마우스 캡처 및 게임모드를 완벽하게 복원합니다.
    if (UWorld* World = GetWorld()) {
      FTimerHandle TempHandle;
      TWeakObjectPtr<ANonPlayerController> WeakThis(this);
      World->GetTimerManager().SetTimer(TempHandle, [WeakThis]() {
        if (WeakThis.IsValid()) {
          WeakThis->SetShowMouseCursor(false);
          FInputModeGameOnly GameOnly;
          WeakThis->SetInputMode(GameOnly);
          WeakThis->bEnableClickEvents = false;
          WeakThis->bEnableMouseOverEvents = false;

          if (UWorld* InnerWorld = WeakThis->GetWorld()) {
            if (UGameViewportClient* ViewportClient = InnerWorld->GetGameViewport()) {
              ViewportClient->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown);
            }
            if (TSharedPtr<SViewport> VP = WeakThis->GetGameViewportSViewport(InnerWorld)) {
              const uint32 UserIdx = FSlateApplication::Get().GetUserIndexForKeyboard();
              FSlateApplication::Get().SetUserFocus(UserIdx, StaticCastSharedPtr<SWidget>(VP), EFocusCause::SetDirectly);
              FSlateApplication::Get().SetKeyboardFocus(VP, EFocusCause::SetDirectly);
            }
          }
        }
      }, 0.02f, false);
    }
  }
}

void ANonPlayerController::OnToggleArmed(const FInputActionValue & /*Value*/) {
  if (IsActionInputBlocked()) {
    return;
  }
  if (!CachedChar)
    return;

  // 1) 무기 없으면: 무장 상태면 강제로 해제만 하고 끝
  if (UEquipmentComponent *Eq =
          CachedChar->FindComponentByClass<UEquipmentComponent>()) {
    if (!Eq->GetEquippedItemBySlot(EEquipmentSlot::WeaponMain)) {
      if (CachedChar->IsArmed()) {
        CachedChar->SetArmed(false);
      }
      return;
    }
  }

  // 2) ASC 통해 GA_ToggleWeapon 발동
  UAbilitySystemComponent *ASC = nullptr;
  if (IAbilitySystemInterface *ASI =
          Cast<IAbilitySystemInterface>(CachedChar)) {
    ASC = ASI->GetAbilitySystemComponent();
  }
  if (!ASC)
    return;

  static const FGameplayTag ToggleTag =
      NonTags::Ability_ToggleWeapon.GetTag();

  FGameplayTagContainer TagContainer;
  TagContainer.AddTag(ToggleTag);

  const bool bSuccess = ASC->TryActivateAbilitiesByTag(TagContainer);
}

void ANonPlayerController::OnInventory() {
  if (APawn *P = GetPawn()) {
    if (UNonUIManagerComponent *UIMan =
            P->FindComponentByClass<UNonUIManagerComponent>()) {
      UIMan->ToggleInventory();
    } else {
    }
  }
}

void ANonPlayerController::OnToggleSkillWindow() {
  if (APawn *P = GetPawn()) {
    if (UNonUIManagerComponent *UIMan =
            P->FindComponentByClass<UNonUIManagerComponent>()) {
      UIMan->ToggleSkillWindow();
      return;
    }
  }
}

void ANonPlayerController::ToggleCursorLook() {
  if (bShowMouseCursor) {
    bCursorFree = false;
    SetShowMouseCursor(false);
    FInputModeGameOnly GameOnly;
    SetInputMode(GameOnly);
    bEnableClickEvents = false;
    bEnableMouseOverEvents = false;

    // [New] 마우스 커서 해제 단축키로 커서가 사라질 때 마우스 캡처 방식을 기본값으로 복구
    if (UWorld* World = GetWorld()) {
      if (UGameViewportClient* ViewportClient = World->GetGameViewport()) {
        ViewportClient->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown);
      }
    }
    return;
  }

  bCursorFree = true;
  SetShowMouseCursor(true);

  FInputModeGameAndUI GameAndUI;
  GameAndUI.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
  GameAndUI.SetHideCursorDuringCapture(false);
  GameAndUI.SetWidgetToFocus(nullptr);
  SetInputMode(GameAndUI);

  bEnableClickEvents = true;
  bEnableMouseOverEvents = true;

  // [New] 단축키를 눌러 마우스 커서가 나온 상태에서는 월드 클릭 시 커서가 사라지지 않도록 방지
  if (UWorld* World = GetWorld()) {
    if (UGameViewportClient* ViewportClient = World->GetGameViewport()) {
      ViewportClient->SetMouseCaptureMode(EMouseCaptureMode::NoCapture);
    }
  }
}



void ANonPlayerController::OnToggleCharacterWindow() {
  if (APawn *P = GetPawn()) {
    if (UNonUIManagerComponent *UIMan =
            P->FindComponentByClass<UNonUIManagerComponent>()) {
      UIMan->ToggleCharacter();
    } else {
    }
  }
}

void ANonPlayerController::OnGuardPressed(
    const FInputActionInstance & /*Instance*/) {
  if (IsActionInputBlocked()) {
    return;
  }
  // ── [가드 시 자동 달리기 즉시 해제] ──
  if (bIsAutoRunning) {
    SetAutoRunning(false);
  }

  if (!CachedChar)
    return;

  UAbilitySystemComponent *ASC = nullptr;
  if (IAbilitySystemInterface *ASI =
          Cast<IAbilitySystemInterface>(CachedChar)) {
    ASC = ASI->GetAbilitySystemComponent();
  }
  if (!ASC)
    return;

  // ★ 피격(경직/넉다운/스턴) 및 사망/CC 상태 중에는 가드 입력 자체를 원천 차단
  static const FGameplayTag HitReactingTag = NonTags::State_HitReacting.GetTag();
  static const FGameplayTag KnockdownTag = NonTags::State_Knockdown.GetTag();
  static const FGameplayTag StunTag = NonTags::State_Stunned.GetTag();
  static const FGameplayTag DeadTag = NonTags::State_Dead.GetTag();
  static const FGameplayTag CCTag = NonTags::State_CrowdControl.GetTag();

  if (ASC->HasMatchingGameplayTag(HitReactingTag) ||
      ASC->HasMatchingGameplayTag(KnockdownTag) ||
      ASC->HasMatchingGameplayTag(StunTag) ||
      ASC->HasMatchingGameplayTag(DeadTag) ||
      ASC->HasMatchingGameplayTag(CCTag)) {
    return;
  }

  // 설계서 3.7 확정: 납도 상태에서 가드 키 입력 시 발도 모션만 재생 (가드로 이어지지 않음)
  if (CachedChar->TryAutoDrawWeapon()) {
    return;
  }

  static const FGameplayTag GuardTag =
      NonTags::Ability_Guard.GetTag();

  FGameplayTagContainer GuardTags;
  GuardTags.AddTag(GuardTag);

  ASC->TryActivateAbilitiesByTag(GuardTags);
}

void ANonPlayerController::OnGuardReleased(
    const FInputActionInstance & /*Instance*/) {
  if (!CachedChar)
    return;

  UAbilitySystemComponent *ASC = nullptr;
  if (IAbilitySystemInterface *ASI =
          Cast<IAbilitySystemInterface>(CachedChar)) {
    ASC = ASI->GetAbilitySystemComponent();
  }
  if (!ASC)
    return;

  static const FGameplayTag GuardTag =
      NonTags::Ability_Guard.GetTag();

  FGameplayTagContainer GuardTags;
  GuardTags.AddTag(GuardTag);

  ASC->CancelAbilities(&GuardTags);
}

void ANonPlayerController::HandleQuickSlot(int32 OneBased) {
  if (IsActionInputBlocked()) {
    return;
  }
  int32 ZeroBased = -1;
  if (OneBased == 10)
    ZeroBased = 9;
  else if (OneBased >= 1 && OneBased <= 9)
    ZeroBased = OneBased - 1;
  else {
    return;
  }

  if (!CachedQuick) {
    if (APawn *P = GetPawn()) {
      CachedQuick = P->FindComponentByClass<UQuickSlotManager>();
    }
  }

  if (CachedQuick) {
    CachedQuick->UseQuickSlot(ZeroBased);
  } else {
  }
}

void ANonPlayerController::OnDodge(const FInputActionValue &Value) {
  if (IsActionInputBlocked()) {
    return;
  }
  if (!CachedChar)
    return;

  // 🛡️ 가드 중 피격 경직(GuardImpact) 중에는 회피 불가
  if (CachedChar->IsGuardImpactActive()) {
    return;
  }

  // ★ 피격(경직/넉다운/스턴) 중에는 회피 입력 자체를 무시
  if (UAbilitySystemComponent* ASC = CachedChar->GetAbilitySystemComponent()) {
    static const FGameplayTag HitReactingTag = NonTags::State_HitReacting.GetTag();
    static const FGameplayTag KnockdownTag1 = NonTags::State_Knockdown.GetTag();
    static const FGameplayTag KnockdownTag2 = NonTags::State_Knockdown.GetTag();
    static const FGameplayTag StunTag = NonTags::State_Stunned.GetTag();
    static const FGameplayTag DeadTag = NonTags::State_Dead.GetTag();
    static const FGameplayTag CCTag = NonTags::State_CrowdControl.GetTag();

    if (ASC->HasMatchingGameplayTag(HitReactingTag) ||
        ASC->HasMatchingGameplayTag(KnockdownTag1) ||
        ASC->HasMatchingGameplayTag(KnockdownTag2) ||
        ASC->HasMatchingGameplayTag(StunTag) ||
        ASC->HasMatchingGameplayTag(DeadTag) ||
        ASC->HasMatchingGameplayTag(CCTag)) {
      return;
    }
  }

  // ── [회피(Dodge) 시 자동 달리기 즉시 해제] ──
  if (bIsAutoRunning) {
    SetAutoRunning(false);
  }

  FVector2D Input2D = FVector2D::ZeroVector;

  // 1) IA_Dodge 값
  if (Value.GetValueType() == EInputActionValueType::Axis2D) {
    Input2D = Value.Get<FVector2D>();
  }

  // 2) IA_Move 값
  if (Input2D.IsNearlyZero() && InputComponent) {
    if (const UEnhancedInputComponent *EIC =
            Cast<UEnhancedInputComponent>(InputComponent)) {
      if (IA_MoveCached) {
        const FInputActionValue MoveVal =
            EIC->GetBoundActionValue(IA_MoveCached);
        if (MoveVal.GetValueType() == EInputActionValueType::Axis2D) {
          Input2D = MoveVal.Get<FVector2D>();
        }
      }
    }
  }

  // 3) 최근 이동 입력
  if (Input2D.IsNearlyZero()) {
    const FVector Last = CachedChar->GetLastMovementInputVector();
    if (!Last.IsNearlyZero()) {
      const FRotator CtrlYaw(0.f, GetControlRotation().Yaw, 0.f);
      const FVector Fwd = FRotationMatrix(CtrlYaw).GetUnitAxis(EAxis::X);
      const FVector Right = FRotationMatrix(CtrlYaw).GetUnitAxis(EAxis::Y);

      const FVector L2D = Last.GetSafeNormal2D();
      Input2D.X = FVector::DotProduct(L2D, Fwd);
      Input2D.Y = FVector::DotProduct(L2D, Right);
    }
  }

  // 4) 속도 방향
  if (Input2D.IsNearlyZero()) {
    const FVector Vel = CachedChar->GetVelocity();
    if (Vel.SizeSquared2D() > KINDA_SMALL_NUMBER) {
      const FRotator CtrlYaw(0.f, GetControlRotation().Yaw, 0.f);
      const FVector Fwd = FRotationMatrix(CtrlYaw).GetUnitAxis(EAxis::X);
      const FVector Right = FRotationMatrix(CtrlYaw).GetUnitAxis(EAxis::Y);

      const FVector V2D = FVector(Vel.X, Vel.Y, 0.f).GetSafeNormal();
      Input2D.X = FVector::DotProduct(V2D, Fwd);
      Input2D.Y = FVector::DotProduct(V2D, Right);
    }
  }

  // 5) 정규화(대각/직각 유지)
  if (!Input2D.IsNearlyZero()) {
    const float ax = FMath::Abs(Input2D.X);
    const float ay = FMath::Abs(Input2D.Y);
    const float maxa = FMath::Max(ax, ay);
    if (maxa > SMALL_NUMBER) {
      Input2D /= maxa;
    }
  }

  // === 여기까지는 방향 계산용 (나중에 GA_Dodge에서 쓰고 싶으면 캐릭터에 저장)
  // ===

  // 지금은 GA_Dodge가 Char->GetLastMovementInputVector() 기준으로 방향
  // 계산하니까 Input2D는 그냥 무시하고, Ability만 실행해도 됨.
  CachedChar->TryDodge();
}

void ANonPlayerController::UpdateInteractFocus(float DeltaTime) {
  if (!IsLocalController())
    return;

  if (!CachedChar)
    return;

  // [New] 대화 카메라(시네마틱) 연출 중이거나, 상점이 열려 있거나, 종료 직후 쿨다운 중이면 상호작용 프롬프트 무시
  bool bIsShopOpen = false;
  if (UNonUIManagerComponent* UI = CachedChar->FindComponentByClass<UNonUIManagerComponent>()) {
      bIsShopOpen = UI->IsMerchantShopOpen();
  }

  if (CachedChar->bIsDialogueCameraActive || bIsShopOpen || DialogueEndCooldown > 0.f) {
      if (UNonUIManagerComponent *UI = CachedChar->FindComponentByClass<UNonUIManagerComponent>()) {
          UI->HideInteractPrompt();
      }
      
      // 혹시 하이라이트된 타겟이 남아있다면 끔
      if (AActor* OldTarget = CurrentInteractTarget.Get()) {
          if (OldTarget->GetClass()->ImplementsInterface(UNonInteractableInterface::StaticClass())) {
              INonInteractableInterface::Execute_SetInteractHighlight(OldTarget, false);
          }
          CurrentInteractTarget = nullptr;
      }
      return;
  }

  // ── [상호작용 메뉴가 열려 있는 경우] ──
  if (PlayerInteractionMenuWidget && PlayerInteractionMenuWidget->IsInViewport() &&
      PlayerInteractionMenuWidget->GetVisibility() == ESlateVisibility::Visible)
  {
      // 1) 대상 플레이어와 거리가 멀어졌다면 메뉴 닫기 (3.5미터 이상 벌어졌을 때)
      ANonCharacterBase* TargetChar = PlayerInteractionMenuWidget->GetTargetCharacter();
      if (!TargetChar || FVector::Dist2D(CachedChar->GetActorLocation(), TargetChar->GetActorLocation()) > 350.f)
      {
          PlayerInteractionMenuWidget->CloseMenu();
          return;
      }

      // 2) 메뉴가 열려 있는 동안에는 [F] 상호작용 프롬프트 팝업 숨기기 및 추가 탐색 중단
      if (UNonUIManagerComponent *UI = CachedChar->FindComponentByClass<UNonUIManagerComponent>())
      {
          UI->HideInteractPrompt();
      }
      return;
  }

  // 캐릭터 캡슐 정보 가져오기
  UCapsuleComponent *Capsule = CachedChar->GetCapsuleComponent();
  if (!Capsule)
    return;

  const float TraceDistance = 250.f; // 상호작용 적정 거리 (약 2.5미터, 자연스러운 대화 거리)

  // 캡슐 중심 기준에서 앞쪽으로 스윕 (카메라 시선 방향 및 캐릭터 전방 방향 탐색)
  FVector Start = CachedChar->GetActorLocation();
  FVector ForwardDir = GetControlRotation().Vector();
  ForwardDir.Z = FMath::Clamp(ForwardDir.Z, -0.6f, 0.6f);
  ForwardDir.Normalize();
  FVector End = Start + ForwardDir * TraceDistance;

  // 조준을 더 부드럽게 감지하도록 스피어(반경 25cm)로 스윕
  FCollisionShape Shape = FCollisionShape::MakeSphere(25.f);

  FHitResult Hit;
  FCollisionQueryParams Params(SCENE_QUERY_STAT(InteractFocus), false,
                               CachedChar);

  bool bHit = GetWorld()->SweepSingleByChannel(
      Hit, Start, End, FQuat::Identity, InteractChannel, Shape, Params);

  // 카메라 시선 방향에서 대상을 찾지 못했으면 캐릭터 몸통 전방으로 2차 탐색
  if (!bHit || !Hit.GetActor() || !Hit.GetActor()->Implements<UNonInteractableInterface>() || Hit.GetActor() == CachedChar) {
    End = Start + CachedChar->GetActorForwardVector() * TraceDistance;
    bHit = GetWorld()->SweepSingleByChannel(
        Hit, Start, End, FQuat::Identity, InteractChannel, Shape, Params);
  }

  // 💡 [핵심] 캐릭터 간 실제 물리적 수평 거리(Dist2D)를 직접 검사하여 멀리서 뜨는 현상 방지 (최대 2.8m 이내)
  constexpr float MaxInteractPhysicalDistance = 280.f;

  AActor *NewTarget = nullptr;
  if (bHit && Hit.GetActor() && Hit.GetActor() != CachedChar &&
      Hit.GetActor()->Implements<UNonInteractableInterface>()) {
    // 이미 루팅을 완료한 시체라면 상호작용 대상에서 제외
    if (!HasLootedCorpse(Hit.GetActor()))
    {
      FVector TargetPos = Hit.GetComponent() ? Hit.GetComponent()->GetComponentLocation() : Hit.GetActor()->GetActorLocation();
      const float ActualDist = FVector::Dist2D(CachedChar->GetActorLocation(), TargetPos);
      if (ActualDist <= MaxInteractPhysicalDistance)
      {
        NewTarget = Hit.GetActor();
      }
    }
  }

  UNonUIManagerComponent *UI =
      CachedChar->FindComponentByClass<UNonUIManagerComponent>();

  // 1) 아무 것도 안 맞았으면 → 프롬프트 끄기 + 하이라이트 해제
  if (!NewTarget) {
    AActor *OldTarget = CurrentInteractTarget.Get();
    CurrentInteractTarget = nullptr;

    if (OldTarget && OldTarget->GetClass()->ImplementsInterface(
                         UNonInteractableInterface::StaticClass())) {
      INonInteractableInterface::Execute_SetInteractHighlight(OldTarget, false);
    }

    if (UI) {
      UI->HideInteractPrompt();
    }
    return;
  }

  // 2) 새 타겟으로 변경됐을 때만 처리
  if (NewTarget != CurrentInteractTarget.Get()) {
    AActor *OldTarget = CurrentInteractTarget.Get();
    CurrentInteractTarget = NewTarget;

    // 이전 타겟 하이라이트 해제
    if (OldTarget && OldTarget->GetClass()->ImplementsInterface(
                         UNonInteractableInterface::StaticClass())) {
      INonInteractableInterface::Execute_SetInteractHighlight(OldTarget, false);
    }

    // 새 타겟 하이라이트 on
    if (NewTarget->GetClass()->ImplementsInterface(
            UNonInteractableInterface::StaticClass())) {
      INonInteractableInterface::Execute_SetInteractHighlight(NewTarget, true);
    }

    if (UI) {
      FText Label = FText::FromString(TEXT("상호작용"));

      if (NewTarget->GetClass()->ImplementsInterface(
              UNonInteractableInterface::StaticClass())) {
        Label = INonInteractableInterface::Execute_GetInteractLabel(NewTarget);
      }

      UI->ShowInteractPrompt(Label);
    }
  }
}

void ANonPlayerController::OnEsc(const FInputActionInstance & /*Instance*/) {
  // 0) 플레이어 상호작용 메뉴가 열려 있다면 최우선으로 닫기 (시스템 메뉴 중복 오픈 방지)
  if (PlayerInteractionMenuWidget && PlayerInteractionMenuWidget->IsInViewport() &&
      PlayerInteractionMenuWidget->GetVisibility() == ESlateVisibility::Visible)
  {
    PlayerInteractionMenuWidget->CloseMenu();
    return;
  }

  // 1) UI 매니저에게 창 닫기 요청
  if (APawn *P = GetPawn()) {
    if (UNonUIManagerComponent *UIMan =
            P->FindComponentByClass<UNonUIManagerComponent>()) {
      if (UIMan->CloseTopWindow()) {
        // UI가 하나라도 닫혔으면 여기서 끝 (메뉴 안 띄움)
        return;
      }
    }
  }

  // 2) 닫을 UI가 없었다면 -> 게임 메뉴(시스템 메뉴) 띄우기
  if (APawn *P = GetPawn()) {
    if (UNonUIManagerComponent *UIMan =
            P->FindComponentByClass<UNonUIManagerComponent>()) {
      UIMan->ToggleWindow(EGameWindowType::SystemMenu);
    }
  }
}

void ANonPlayerController::GetLifetimeReplicatedProps(
    TArray<FLifetimeProperty> &OutLifetimeProps) const {
  Super::GetLifetimeReplicatedProps(OutLifetimeProps);
  DOREPLIFETIME(ANonPlayerController, SelectedSlotIndex);
  DOREPLIFETIME(ANonPlayerController, CurrentDuelOpponent);
  DOREPLIFETIME(ANonPlayerController, PlayerNickname);
}

void ANonPlayerController::StartDialogueCooldown(float Duration) {
  DialogueEndCooldown = Duration;
}

void ANonPlayerController::ShowTitleUI() {
  if (!IsLocalController())
    return;

  if (!TitleWidgetClass) {
    return;
  }

  if (CurrentWidget) {
    CurrentWidget->RemoveFromParent();
    CurrentWidget = nullptr;
  }

  if (UUserWidget *Widget = CreateWidget<UUserWidget>(this, TitleWidgetClass))
  {
    Widget->AddToViewport();
    CurrentWidget = Widget;

    // 입력 모드 UI Only
    FInputModeUIOnly InputMode;
    InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(InputMode);
    bShowMouseCursor = true;
  }
}

void ANonPlayerController::StartCharacterCreation(int32 SlotIndex) {
  if (!IsLocalController())
    return;

  if (!CharacterCreationWidgetClass)
  {
    return;
  }

  if (CurrentWidget) {
    CurrentWidget->RemoveFromParent();
    CurrentWidget = nullptr;
  }

  if (UCharacterCreationWidget *Widget = CreateWidget<UCharacterCreationWidget>(
          this, CharacterCreationWidgetClass))
  {

    Widget->TargetSlotIndex = SlotIndex; // 슬롯 정보 전달
    Widget->AddToViewport();
    CurrentWidget = Widget;

    // 입력 모드 UI Only
    FInputModeUIOnly InputMode;
    InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(InputMode);
    bShowMouseCursor = true;
  }
}

void ANonPlayerController::OnCharacterCreationFinished() {
  ShowTitleUI();
}

bool ANonPlayerController::LoadLocalSpawnData(int32 SlotIndex, FNonSpawnCharacterData &OutData) const {
  OutData = FNonSpawnCharacterData();

  // 캐릭터는 하나 (SlotIndex는 옛 흐름 호환용). 본 파일이 깨졌으면 백업에서 읽음
  USaveGameSubsystem *SaveSys = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveGameSubsystem>() : nullptr;
  const UNonSaveGame *Save = SaveSys ? SaveSys->LoadCharacterSave() : nullptr;
  if (!Save || Save->PlayerName.IsEmpty())
    return false;

  OutData.bHasSave = true;
  OutData.PlayerName = Save->PlayerName;
  OutData.JobClass = Save->JobClass;
  OutData.Level = Save->Level;
  OutData.EXP = Save->EXP;
  OutData.CurrentHP = Save->CurrentHP;
  OutData.CurrentMP = Save->CurrentMP;
  OutData.Gold = Save->Gold;
  OutData.SkillPoints = Save->SkillPoints;
  for (const TPair<FName, int32> &Pair : Save->SkillLevels) {
    FSkillLevelSaveEntry Entry;
    Entry.SkillId = Pair.Key;
    Entry.Level = Pair.Value;
    OutData.SkillLevels.Add(Entry);
  }
  OutData.InventoryItems = Save->InventoryItems;
  OutData.EquippedItems = Save->EquippedItems;
  OutData.SavedMapName = Save->SavedMapName;
  OutData.PlayerTransform = Save->PlayerTransform;

  // 시작 지점에서 시작하는 경우 (싸우던 자리로 돌아가지 않음)
  const UNonGameInstance *GI = Cast<UNonGameInstance>(GetGameInstance());
  if (GI && GI->IsReturningToTown()) {
    OutData.SavedMapName = NAME_None;  // 방장이 나가 마을로 돌아옴: 본인이 나간 게 아니므로 벌칙 없음
  } else if (Save->bWasDead) {
    OutData.SavedMapName = NAME_None;  // 죽은 채 나감: "부활 지점에서 부활"을 고른 것과 같게
    OutData.bWasDead = true;
  } else if (Save->bWasInCombat) {
    OutData.SavedMapName = NAME_None;  // 전투 중에 나감: 벌칙 없이 위치만
  }
  return true;
}

void ANonPlayerController::ServerSpawnCharacter(int32 SlotIndex) {
  // 세이브는 이 PC에만 있으므로 여기(로컬)에서 읽어 서버로 보낸다
  FNonSpawnCharacterData Data;
  LoadLocalSpawnData(SlotIndex, Data);
  Server_SpawnCharacterWithData(SlotIndex, Data);
}

void ANonPlayerController::Server_SpawnCharacterWithData_Implementation(
    int32 SlotIndex, const FNonSpawnCharacterData &Data) {
  SelectedSlotIndex = SlotIndex;

  if (UWorld *World = GetWorld()) {
    if (ANonGameMode *GM = Cast<ANonGameMode>(World->GetAuthGameMode())) {
      GM->SpawnPlayerWithData(this, Data); // 스폰 완료 알림(ClientOnSpawnFinished)은 내부에서 호출
    }
  }
}

void ANonPlayerController::ClientOnSpawnFinished_Implementation() {
  if (LoadingWidget) {
    // 1. 스마트 로딩바: 0.6초 동안 100%까지 마무리 채우기
    LoadingWidget->FinishLoading(0.6f);

    FTimerHandle FinishTimer;
    GetWorld()->GetTimerManager().SetTimer(FinishTimer, FTimerDelegate::CreateWeakLambda(this, [this]() {
      HideLoadingScreen();

      // UI 제거
      if (CurrentWidget) {
        CurrentWidget->RemoveFromParent();
        CurrentWidget = nullptr;
      }

      // 입력 모드 게임으로 복구
      FInputModeGameOnly GameMode;
      SetInputMode(GameMode);
      bShowMouseCursor = false;
      bEnableClickEvents = false;
      bEnableMouseOverEvents = false;
    }), 0.7f, false);
  } else {
    HideLoadingScreen();

    // UI 제거
    if (CurrentWidget) {
      CurrentWidget->RemoveFromParent();
      CurrentWidget = nullptr;
    }

    // 입력 모드 게임으로 복구
    FInputModeGameOnly GameMode;
    SetInputMode(GameMode);
    bShowMouseCursor = false;
    bEnableClickEvents = false;
    bEnableMouseOverEvents = false;
  }

  // 서버가 적용한 세이브가 복제로 도착하면 퀵슬롯 복원 후 저장 시작 (도착 전에 저장하면 빈 상태로 덮어씀)
  SaveAppliedChecks = 0;
  GetWorld()->GetTimerManager().SetTimer(SaveAppliedTimer, this, &ANonPlayerController::CheckSaveApplied, 0.5f, true);
}

void ANonPlayerController::CheckSaveApplied() {
  USaveGameSubsystem *SaveSys = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveGameSubsystem>() : nullptr;
  ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetPawn());
  if (!IsLocalController() || !SaveSys) {
    GetWorld()->GetTimerManager().ClearTimer(SaveAppliedTimer);
    return;
  }
  if (!Char)
    return;  // 아직 폰이 복제되지 않음

  constexpr int32 MaxChecks = 20;  // 0.5초 x 20 = 10초 지나면 그냥 시작
  ++SaveAppliedChecks;

  bool bApplied = true;
  if (const UNonSaveGame *Save = SaveSys->LoadCharacterSave()) {
    // 레벨
    if (const UNonAttributeSet *AS = Cast<UNonAttributeSet>(Char->GetAttributeSet())) {
      bApplied &= static_cast<int32>(AS->GetLevel()) == Save->Level;
    }
    // 아이템 (세이브에 아이템이 없으면 직업 기본 장비를 그대로 쓰므로 비교 안 함)
    if (Save->InventoryItems.Num() > 0 || Save->EquippedItems.Num() > 0) {
      if (UInventoryComponent *Inv = Char->FindComponentByClass<UInventoryComponent>()) {
        bApplied &= Inv->GetItemsForSave().Num() == Save->InventoryItems.Num();
      }
      if (UEquipmentComponent *Eq = Char->FindComponentByClass<UEquipmentComponent>()) {
        bApplied &= Eq->GetEquippedItemsForSave().Num() == Save->EquippedItems.Num();
      }
    }
  }

  if (!bApplied && SaveAppliedChecks < MaxChecks)
    return;

  GetWorld()->GetTimerManager().ClearTimer(SaveAppliedTimer);
  if (!bApplied) {
    // 무엇이 다른지 남기고, 다음 저장이 덮어쓰기 전에 원본을 따로 보관
    const UNonSaveGame *Save = SaveSys->LoadCharacterSave();
    const UNonAttributeSet *AS = Cast<UNonAttributeSet>(Char->GetAttributeSet());
    const UInventoryComponent *Inv = Char->FindComponentByClass<UInventoryComponent>();
    const UEquipmentComponent *Eq = Char->FindComponentByClass<UEquipmentComponent>();
    UE_LOG(LogTemp, Warning,
           TEXT("[Save] 세이브 적용 확인 시간 초과 - 지금 상태로 저장 시작 (레벨 %d/%d, 인벤토리 %d/%d, 장비 %d/%d). 원본은 _Recovery로 보관"),
           AS ? static_cast<int32>(AS->GetLevel()) : -1, Save ? Save->Level : -1,
           Inv ? Inv->GetItemsForSave().Num() : -1, Save ? Save->InventoryItems.Num() : -1,
           Eq ? Eq->GetEquippedItemsForSave().Num() : -1, Save ? Save->EquippedItems.Num() : -1);
    SaveSys->KeepRecoveryCopy();
  }
  RestoreLocalQuickSlots();

  // 저장을 시작하면 세이브의 기록이 지금 상태로 바뀌므로, 안내에 쓸 값을 먼저 읽어 둔다
  if (const UNonSaveGame *EntrySave = SaveSys->LoadCharacterSave()) {
    bLeftWhileDead = EntrySave->bWasDead;
    bLeftInCombat = EntrySave->bWasInCombat;
  }
  SaveSys->SetSaveReady(true);
  SaveSys->RequestSaveSoon(0.f);  // 벌칙이 적용된 상태를 바로 저장

  UNonGameInstance *GI = Cast<UNonGameInstance>(GetGameInstance());
  if (GI && GI->ConsumeReturnedToTown()) {
    Client_AddSystemMessage(TEXT("방과의 연결이 끊겨 마을로 돌아왔습니다."));
  } else if (bLeftWhileDead) {
    Client_AddSystemMessage(TEXT("쓰러진 채 나가서 부활 지점에서 다시 시작합니다."));
  } else if (bLeftInCombat) {
    Client_AddSystemMessage(TEXT("전투 중에 나가서 시작 지점에서 다시 시작합니다."));
  }
  bLeftWhileDead = false;
  bLeftInCombat = false;
}

void ANonPlayerController::ClientRequestSave_Implementation() {
  if (USaveGameSubsystem *SaveSys = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveGameSubsystem>() : nullptr) {
    SaveSys->RequestSaveSoon(0.5f);  // 서버에서 바뀐 값이 복제로 도착할 시간
  }
}

void ANonPlayerController::RestoreLocalQuickSlots() {
  if (!IsLocalController())
    return;

  ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetPawn());
  if (!Char)
    return;

  USaveGameSubsystem *SaveSys = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveGameSubsystem>() : nullptr;
  const UNonSaveGame *Save = SaveSys ? SaveSys->LoadCharacterSave() : nullptr;
  if (!Save || Save->QuickSlots.Num() == 0)
    return;

  if (UQuickSlotManager *QM = Char->GetQuickSlotManager()) {
    QM->RestoreQuickSlotsFromSave(Save->QuickSlots,
                                  Char->FindComponentByClass<UInventoryComponent>(),
                                  Char->FindComponentByClass<UEquipmentComponent>());
  }
}

void ANonPlayerController::ServerStartGame_Implementation(
    const FString &MapName) {
  if (UWorld *World = GetWorld()) {
    // 서버 측에서 맵 이동 (Seamless Travel 권장)
    // World->ServerTravel(MapName + TEXT("?listen")); // 필요하다면 옵션 추가
    World->ServerTravel(MapName);
  }
}

void ANonPlayerController::ShowGameOverUI_Implementation(bool bCanReviveInPlace) {
  if (!GameOverWidgetClass) return;

  if (CurrentWidget) {
    CurrentWidget->RemoveFromParent();
    CurrentWidget = nullptr;
  }

  if (UUserWidget* Widget = CreateWidget<UUserWidget>(this, GameOverWidgetClass)) {
    // 가장 위에 보이게 ZOrder 9999
    Widget->AddToViewport(9999);
    CurrentWidget = Widget;

    // 부활 부적이 없으면 제자리 부활 버튼 비활성화 + 안내 문구 (WBP_Gameover의 Btn_RespawnInPlace)
    if (UButton* InPlaceButton = Cast<UButton>(Widget->GetWidgetFromName(TEXT("Btn_RespawnInPlace")))) {
      InPlaceButton->SetIsEnabled(bCanReviveInPlace);
      if (!bCanReviveInPlace) {
        if (UTextBlock* Label = Cast<UTextBlock>(InPlaceButton->GetContent())) {
          Label->SetText(FText::FromString(TEXT("제자리 부활 (부활 부적 필요)")));
        }
      }
    }

    FInputModeUIOnly InputMode;
    InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(InputMode);
    
    bShowMouseCursor = true;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;
  }
}

int32 ANonPlayerController::FindResurrectionAmuletSlot() const {
  const ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetPawn());
  const UInventoryComponent* InvComp = Char ? Char->GetInventoryComponent() : nullptr;
  const UNonDeathComponent* DeathComp = Char ? Char->GetDeathComponent() : nullptr;
  if (!InvComp || !DeathComp) return INDEX_NONE;

  for (int32 i = 0; i < InvComp->Slots.Num(); ++i) {
    if (const UInventoryItem* Item = InvComp->Slots[i]) {
      if (Item->ItemId == DeathComp->ResurrectionAmuletItemId && Item->Quantity > 0) {
        return i;
      }
    }
  }
  return INDEX_NONE;
}

void ANonPlayerController::ServerRespawnPlayer_Implementation(bool bInPlace) {
  if (ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetPawn())) {
    const int32 AmuletSlotIndex = FindResurrectionAmuletSlot();
    const bool bHasAmulet = (AmuletSlotIndex != INDEX_NONE);
    UInventoryComponent* InvComp = Char->GetInventoryComponent();

    // 부적 없이 제자리 부활 요청 시 아래 기본 부활로 처리 (UI에서 버튼은 비활성화됨)
    if (bInPlace && bHasAmulet && InvComp) {
      // 1. 부적 사용 제자리 부활 (부적 소모, 패널티 없음)
      InvComp->RemoveAt(AmuletSlotIndex, 1);
      Char->Revive(true);
    } else {
      // 2. 기본 부활 (가장 가까운 부활석, 경험치 하락 및 디버프 적용)
      AActor* BestStart = nullptr;
      float MinDistSq = MAX_flt;
      
      for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It) {
         float DistSq = It->GetSquaredDistanceTo(Char);
         if (DistSq < MinDistSq) {
             MinDistSq = DistSq;
             BestStart = *It;
         }
      }
      
      if (BestStart) {
         Char->SetActorLocation(BestStart->GetActorLocation(), false, nullptr, ETeleportType::TeleportPhysics);
         Char->SetActorRotation(BestStart->GetActorRotation());
      }

      Char->ApplyResurrectionPenalty();
      Char->Revive(false);
    }
    
    // 사망 UI 닫기 및 입력 모드 복귀
    ClientOnSpawnFinished(); 
  }
}

bool ANonPlayerController::Server_RequestDuel_Validate(ANonPlayerController* TargetPlayer) {
  return true;
}

void ANonPlayerController::Server_RequestDuel_Implementation(ANonPlayerController* TargetPlayer) {
  if (!TargetPlayer || TargetPlayer == this || CurrentDuelOpponent || TargetPlayer->CurrentDuelOpponent) {
    return;
  }
  TargetPlayer->Client_ReceiveDuelRequest(this);
  Client_AddSystemMessage(FString::Printf(TEXT("%s 님에게 1:1 결투를 신청했습니다!"), *TargetPlayer->GetPlayerNickname()));
}

bool ANonPlayerController::Server_RequestDuelByCharacter_Validate(ANonCharacterBase* TargetChar) {
  return true;
}

void ANonPlayerController::Server_RequestDuelByCharacter_Implementation(ANonCharacterBase* TargetChar) {
  if (!TargetChar) return;

  ANonPlayerController* TargetPC = Cast<ANonPlayerController>(TargetChar->GetController());
  if (!TargetPC && GetWorld()) {
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It) {
      if (ANonPlayerController* NonPC = Cast<ANonPlayerController>(It->Get())) {
        if (NonPC->GetPawn() == TargetChar || NonPC->GetCharacter() == TargetChar) {
          TargetPC = NonPC;
          break;
        }
      }
    }
  }

  if (TargetPC) {
    Server_RequestDuel(TargetPC);
  }
}

void ANonPlayerController::Client_ReceiveDuelRequest_Implementation(ANonPlayerController* Requester) {
  if (!Requester) return;

  FString ReqName = Requester->GetPlayerNickname();
  Client_AddSystemMessage(FString::Printf(TEXT("%s 님이 1:1 결투를 신청했습니다! [수락: Y / 거절: N]"), *ReqName));
  ShowInteractionRequest(EInteractionRequestType::DuelRequest, ReqName, Requester, 15.f);
}

bool ANonPlayerController::Server_AcceptDuel_Validate(ANonPlayerController* Requester) {
  return true;
}

void ANonPlayerController::Server_AcceptDuel_Implementation(ANonPlayerController* Requester) {
  if (!Requester || CurrentDuelOpponent || Requester->CurrentDuelOpponent) {
    return;
  }
  
  ANonCharacterBase* MyChar = Cast<ANonCharacterBase>(GetPawn());
  ANonCharacterBase* ReqChar = Cast<ANonCharacterBase>(Requester->GetPawn());
  
  if (!MyChar || !ReqChar || MyChar->IsDead() || ReqChar->IsDead()) {
    return;
  }
  
  float Dist = FVector::Dist(MyChar->GetActorLocation(), ReqChar->GetActorLocation());
  if (Dist > DuelMaxDistance) {
    return; 
  }
  
  CurrentDuelOpponent = Requester;
  Requester->CurrentDuelOpponent = this;
  
  FGameplayTag DuelTag = NonTags::State_Combat_Dueling.GetTag();
  if (MyChar->GetAbilitySystemComponent()) {
    MyChar->GetAbilitySystemComponent()->AddLooseGameplayTag(DuelTag);
  }
  if (ReqChar->GetAbilitySystemComponent()) {
    ReqChar->GetAbilitySystemComponent()->AddLooseGameplayTag(DuelTag);
  }
  
  GetWorldTimerManager().SetTimer(DuelDistanceCheckTimerHandle, this, &ANonPlayerController::CheckDuelDistanceAndRules, 0.5f, true);
  
  Client_AddSystemMessage(FString::Printf(TEXT("%s 님과의 1:1 결투가 시작되었습니다!"), *Requester->GetPlayerNickname()));
  Requester->Client_AddSystemMessage(FString::Printf(TEXT("%s 님과의 1:1 결투가 시작되었습니다!"), *GetPlayerNickname()));
}

bool ANonPlayerController::Server_DeclineDuel_Validate(ANonPlayerController* Requester) {
  return true;
}

void ANonPlayerController::Server_DeclineDuel_Implementation(ANonPlayerController* Requester) {
  if (!Requester) return;
  
  ANonCharacterBase* MyChar = Cast<ANonCharacterBase>(GetPawn());
  FString MyName = MyChar ? MyChar->GetPlayerName() : GetName();
  
  Client_AddSystemMessage(FString::Printf(TEXT("%s 님의 결투 신청을 거절했습니다."), *Requester->GetPlayerNickname()));
  Requester->Client_DeclineDuelNotification(MyName);
}

void ANonPlayerController::Client_DeclineDuelNotification_Implementation(const FString& RefuserName) {
  Client_AddSystemMessage(FString::Printf(TEXT("%s 님이 결투 신청을 거절했습니다."), *RefuserName));
}

void ANonPlayerController::Multicast_EndDuel_Implementation(ANonPlayerController* Winner, ANonPlayerController* Loser, bool bDraw) {
  ANonCharacterBase* MyChar = Cast<ANonCharacterBase>(GetPawn());
  if (MyChar && MyChar->GetAbilitySystemComponent()) {
    FGameplayTag DuelTag = NonTags::State_Combat_Dueling.GetTag();
    MyChar->GetAbilitySystemComponent()->RemoveLooseGameplayTag(DuelTag);
  }
  
  CurrentDuelOpponent = nullptr;
  GetWorldTimerManager().ClearTimer(DuelDistanceCheckTimerHandle);
  
  if (GEngine) {
    if (bDraw) {
      GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Yellow, TEXT("결투 시간 초과로 무승부 처리되었습니다."));
    } else {
      if (Winner == this) {
        GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Green, TEXT("결투에서 승리했습니다!"));
      } else if (Loser == this) {
        GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Red, TEXT("결투에서 패배했습니다."));
      }
    }
  }
}

void ANonPlayerController::CheckDuelDistanceAndRules() {
  if (!HasAuthority()) return;
  
  if (!CurrentDuelOpponent) {
    GetWorldTimerManager().ClearTimer(DuelDistanceCheckTimerHandle);
    return;
  }
  
  ANonCharacterBase* MyChar = Cast<ANonCharacterBase>(GetPawn());
  ANonCharacterBase* OppChar = Cast<ANonCharacterBase>(CurrentDuelOpponent->GetPawn());
  
  if (!MyChar || !OppChar) {
    Multicast_EndDuel(nullptr, nullptr, true);
    return;
  }
  
  float Dist = FVector::Dist(MyChar->GetActorLocation(), OppChar->GetActorLocation());
  if (Dist > DuelMaxDistance) {
    Multicast_EndDuel(CurrentDuelOpponent, this);
  }
}

void ANonPlayerController::OnToggleChat()
{
  if (!IsLocalController()) return;

  if (APawn* MyPawn = GetPawn())
  {
    if (UNonUIManagerComponent* UIMgr = MyPawn->FindComponentByClass<UNonUIManagerComponent>())
    {
      if (UInGameHUD* HUD = UIMgr->GetInGameHUD())
      {
        if (HUD->IsChatInputFocused())
        {
          HUD->UnfocusChatInput();
        }
        else
        {
          HUD->FocusChatInput();
        }
      }
    }
  }
}

void ANonPlayerController::Server_SendChatMessage_Implementation(const FChatMessage& Message)
{
  if (!HasAuthority() || !GetWorld()) return;

  // 1. 파티 채팅 (Party) 분기: 오직 동일한 파티원들에게만 전송
  if (Message.Channel == EChatChannel::Party)
  {
    UPartyComponent* SenderPartyComp = GetPartyComponent();
    if (!SenderPartyComp || !SenderPartyComp->IsInParty())
    {
      Client_AddSystemMessage(TEXT("파티에 가입되어 있지 않습니다."));
      return;
    }

    const FGuid SenderPartyId = SenderPartyComp->GetPartyData().PartyId;

    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
      if (ANonPlayerController* TargetPC = Cast<ANonPlayerController>(It->Get()))
      {
        if (UPartyComponent* TargetPartyComp = TargetPC->GetPartyComponent())
        {
          if (TargetPartyComp->IsInParty() && TargetPartyComp->GetPartyData().PartyId == SenderPartyId)
          {
            TargetPC->Client_ReceiveChatMessage(Message);
          }
        }
      }
    }
    return;
  }

  // 2. 일반 채팅 등 기타 브로드캐스트
  for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
  {
    if (ANonPlayerController* PC = Cast<ANonPlayerController>(It->Get()))
    {
      PC->Client_ReceiveChatMessage(Message);
    }
  }
}

void ANonPlayerController::Client_ReceiveChatMessage_Implementation(const FChatMessage& Message)
{
  if (!IsLocalController()) return;

  bool bDelivered = false;
  if (APawn* MyPawn = GetPawn())
  {
    if (UNonUIManagerComponent* UIMgr = MyPawn->FindComponentByClass<UNonUIManagerComponent>())
    {
      if (UInGameHUD* HUD = UIMgr->GetInGameHUD())
      {
        HUD->AddChatMessage(Message);
        bDelivered = true;
      }
    }
  }

  // Fallback: Pawn이나 UIManager에서 못 찾은 경우 월드 뷰포트의 InGameHUD 검색
  if (!bDelivered && GetWorld())
  {
    TArray<UUserWidget*> FoundHUDs;
    UWidgetBlueprintLibrary::GetAllWidgetsOfClass(GetWorld(), FoundHUDs, UInGameHUD::StaticClass(), false);
    for (UUserWidget* Widget : FoundHUDs)
    {
      if (UInGameHUD* HUD = Cast<UInGameHUD>(Widget))
      {
        HUD->AddChatMessage(Message);
        bDelivered = true;
        break;
      }
    }
  }
}

void ANonPlayerController::Client_AddSystemMessage_Implementation(const FString& MessageText)
{
  if (!IsLocalController()) return;

  // 1. [시스템] 접두사 중복 방지 (이미 들어있다면 깨끗하게 제거 후 전달)
  FString CleanText = MessageText;
  if (CleanText.StartsWith(TEXT("[시스템]")))
  {
    CleanText = CleanText.Mid(5).TrimStart();
  }
  else if (CleanText.StartsWith(TEXT("[System]"), ESearchCase::IgnoreCase))
  {
    CleanText = CleanText.Mid(8).TrimStart();
  }

  FChatMessage SysMsg(EChatChannel::System, TEXT("시스템"), CleanText);
  SysMsg.CustomColor = FLinearColor(1.0f, 0.85f, 0.2f); // 따뜻한 시스템 메시지 황금색

  bool bDelivered = false;

  // 2. Pawn의 UIManager를 통한 HUD 전달 시도
  if (APawn* MyPawn = GetPawn())
  {
    if (UNonUIManagerComponent* UIMgr = MyPawn->FindComponentByClass<UNonUIManagerComponent>())
    {
      if (UInGameHUD* HUD = UIMgr->GetInGameHUD())
      {
        HUD->AddChatMessage(SysMsg);
        bDelivered = true;
      }
    }
  }

  // 3. Fallback: Pawn 또는 UIManager에서 HUD를 못 찾았을 경우 뷰포트 위젯 직접 탐색
  if (!bDelivered && GetWorld())
  {
    TArray<UUserWidget*> FoundHUDs;
    UWidgetBlueprintLibrary::GetAllWidgetsOfClass(GetWorld(), FoundHUDs, UInGameHUD::StaticClass(), false);
    for (UUserWidget* Widget : FoundHUDs)
    {
      if (UInGameHUD* HUD = Cast<UInGameHUD>(Widget))
      {
        HUD->AddChatMessage(SysMsg);
        bDelivered = true;
        break;
      }
    }

    if (!bDelivered)
    {
      TArray<UUserWidget*> FoundChatBoxes;
      UWidgetBlueprintLibrary::GetAllWidgetsOfClass(GetWorld(), FoundChatBoxes, UChatBoxWidget::StaticClass(), false);
      for (UUserWidget* Widget : FoundChatBoxes)
      {
        if (UChatBoxWidget* ChatBox = Cast<UChatBoxWidget>(Widget))
        {
          ChatBox->AddChatMessage(SysMsg);
          bDelivered = true;
          break;
        }
      }
    }
  }

  // 4. 화면 상단 실시간 디버그 피드백 (HUD 미표시 상황에서도 무조건 보장)
  if (GEngine)
  {
    GEngine->AddOnScreenDebugMessage(-1, 4.5f, FColor(255, 215, 0), FString::Printf(TEXT("[시스템] %s"), *CleanText));
  }
}

FString ANonPlayerController::GetPlayerNickname() const
{
  // 1순위: 폰(캐릭터)이 있고 캐릭터 이름이 유효하다면 최우선 반환 (머리 위 이름과 100% 일치 보장)
  if (ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetPawn()))
  {
    const FString CharName = Char->GetPlayerName().TrimStartAndEnd();
    if (!CharName.IsEmpty() && !CharName.Equals(TEXT("Player")))
    {
      return CharName;
    }
  }

  // 2순위: 컨트롤러에 저장된 닉네임이 있다면 반환
  if (!PlayerNickname.IsEmpty())
  {
    return PlayerNickname.TrimStartAndEnd();
  }

  // 3순위: 개발/테스트용 기본 임의 닉네임
  const int32 UniqueNum = static_cast<int32>(GetUniqueID() % 100) + 1;
  return FString::Printf(TEXT("버서커_%d"), UniqueNum);
}

void ANonPlayerController::SetPlayerNickname(const FString& NewNickname)
{
  PlayerNickname = NewNickname;
}

void ANonPlayerController::Client_ShowPlayerInteractionMenu_Implementation(ANonCharacterBase* TargetCharacter)
{
  ShowPlayerInteractionMenu(TargetCharacter);
}

void ANonPlayerController::ShowPlayerInteractionMenu(ANonCharacterBase* TargetCharacter)
{
  if (!TargetCharacter) return;

  // 서버에서 호출되었을 경우 해당 클라이언트에게 Client RPC로 메뉴 표시 요청
  if (!IsLocalController())
  {
    Client_ShowPlayerInteractionMenu(TargetCharacter);
    return;
  }

  // 💡 상호작용 메뉴를 열 때 기존 [F] 상호작용 프롬프트 팝업 즉시 숨기기
  if (CachedChar)
  {
    if (UNonUIManagerComponent* UI = CachedChar->FindComponentByClass<UNonUIManagerComponent>())
    {
      UI->HideInteractPrompt();
    }
  }

  FString TargetName = TargetCharacter->GetPlayerName();
  if (TargetName.IsEmpty())
  {
    TargetName = TEXT("플레이어");
  }

  // 상호작용 목록 UI 위젯 생성 및 초기화 (BP_NonPlayerController 에디터 디테일 패널에서 지정한 클래스 사용)
  if (!PlayerInteractionMenuWidgetClass)
  {
    UE_LOG(LogTemp, Warning, TEXT("⚠️ [Interaction] BP_NonPlayerController의 [UI|Interaction] 카테고리에 PlayerInteractionMenuWidgetClass가 지정되지 않았습니다!"));
    return;
  }

  if (!PlayerInteractionMenuWidget)
  {
    PlayerInteractionMenuWidget = CreateWidget<UPlayerInteractionMenuWidget>(this, PlayerInteractionMenuWidgetClass);
  }

  if (PlayerInteractionMenuWidget)
  {
    PlayerInteractionMenuWidget->InitializeMenu(TargetCharacter);
    if (!PlayerInteractionMenuWidget->IsInViewport())
    {
      PlayerInteractionMenuWidget->AddToViewport(150);
    }
    PlayerInteractionMenuWidget->SetVisibility(ESlateVisibility::Visible);
  }
  else if (PlayerInteractionMenuWidgetClass)
  {
    if (UUserWidget* GenericWidget = CreateWidget<UUserWidget>(this, PlayerInteractionMenuWidgetClass))
    {
      if (!GenericWidget->IsInViewport())
      {
        GenericWidget->AddToViewport(150);
      }
      GenericWidget->SetVisibility(ESlateVisibility::Visible);
    }
  }

  // 마우스 커서 표시 및 UI 상호작용 가능 모드로 전환
  bShowMouseCursor = true;
  FInputModeGameAndUI Mode;
  Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
  Mode.SetHideCursorDuringCapture(false);
  if (PlayerInteractionMenuWidget)
  {
    Mode.SetWidgetToFocus(PlayerInteractionMenuWidget->TakeWidget());
  }
  SetInputMode(Mode);

  // 블루프린트 위젯(WBP_PlayerInteractionMenu) 이벤트도 호출
  OnShowPlayerInteractionMenu(TargetCharacter, TargetName);
}

void ANonPlayerController::ShowInteractionRequest(EInteractionRequestType RequestType, const FString& RequesterName, ANonPlayerController* RequesterPC, float TimeoutSeconds)
{
  if (!IsLocalController())
  {
    return;
  }

  FString TypeName = TEXT("상호작용");
  switch (RequestType)
  {
  case EInteractionRequestType::PartyInvite:  TypeName = TEXT("파티 초대"); break;
  case EInteractionRequestType::TradeRequest: TypeName = TEXT("1:1 거래 신청"); break;
  case EInteractionRequestType::DuelRequest:  TypeName = TEXT("1:1 결투 신청"); break;
  }

  if (!InteractionRequestWidgetClass)
  {
    UE_LOG(LogTemp, Warning, TEXT("⚠️ [Interaction] BP_NonPlayerController의 [UI|Interaction] 카테고리에 InteractionRequestWidgetClass가 지정되지 않았습니다!"));
    return;
  }
  {
    if (!InteractionRequestWidget || !InteractionRequestWidget->IsInViewport())
    {
      InteractionRequestWidget = CreateWidget<UInteractionRequestWidget>(this, InteractionRequestWidgetClass);
    }

    if (InteractionRequestWidget)
    {
      InteractionRequestWidget->SetupRequest(RequestType, RequesterName, RequesterPC, TimeoutSeconds);
      if (!InteractionRequestWidget->IsInViewport())
      {
        InteractionRequestWidget->AddToViewport(200);
      }
      InteractionRequestWidget->SetVisibility(ESlateVisibility::Visible);
    }
    else
    {
      // 만약 캐스팅 생성에 실패했다면 일반 위젯으로라도 띄움
      if (UUserWidget* FallbackWidget = CreateWidget<UUserWidget>(this, InteractionRequestWidgetClass))
      {
        if (!FallbackWidget->IsInViewport())
        {
          FallbackWidget->AddToViewport(200);
        }
        FallbackWidget->SetVisibility(ESlateVisibility::Visible);
      }
    }
  }

  OnShowInteractionRequest(RequestType, RequesterName);
}

// ── [직통 RPC] 파티 초대 및 거래 신청 구현 ──

bool ANonPlayerController::Server_SendPartyInviteDirect_Validate(ANonCharacterBase* TargetChar) {
  return true;
}

void ANonPlayerController::Server_SendPartyInviteDirect_Implementation(ANonCharacterBase* TargetChar) {
  if (!TargetChar) return;

  ANonPlayerController* TargetPC = Cast<ANonPlayerController>(TargetChar->GetController());
  if (!TargetPC && GetWorld()) {
    const FString TargetCharName = TargetChar->GetPlayerName().TrimStartAndEnd();
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It) {
      if (ANonPlayerController* NonPC = Cast<ANonPlayerController>(It->Get())) {
        if (NonPC->GetPawn() == TargetChar || NonPC->GetCharacter() == TargetChar) {
          TargetPC = NonPC;
          break;
        }

        const FString PCNick = NonPC->GetPlayerNickname().TrimStartAndEnd();
        FString PawnCharName = TEXT("");
        if (ANonCharacterBase* PawnChar = Cast<ANonCharacterBase>(NonPC->GetPawn())) {
          PawnCharName = PawnChar->GetPlayerName().TrimStartAndEnd();
        }

        if (!TargetCharName.IsEmpty() && (PCNick.Equals(TargetCharName, ESearchCase::IgnoreCase) || PawnCharName.Equals(TargetCharName, ESearchCase::IgnoreCase))) {
          TargetPC = NonPC;
          break;
        }
      }
    }
  }

  if (!TargetPC || TargetPC == this) {
    if (TargetPC == this) {
      Client_AddSystemMessage(TEXT("[시스템] 자기 자신은 파티에 초대할 수 없습니다."));
    }
    return;
  }

  // 파티 초대 사전 유효성 검사 (이미 같은 파티, 다른 파티, 권한, 정원 초과 등)
  UPartyComponent* PartyComp = GetPartyComponent();
  if (!PartyComp) {
    PartyComp = FindComponentByClass<UPartyComponent>();
  }

  if (PartyComp) {
    FString FailReason;
    if (!PartyComp->CanInvite(TargetPC, FailReason)) {
      Client_AddSystemMessage(FailReason);
      return;
    }
    PartyComp->InvitePartyInternal(TargetPC);
  }

  // 1. 상대방 컨트롤러에 초대 알림 직통 전송 (RPC 전달 100% 보장)
  TargetPC->PendingPartyInviterPC = this;
  TargetPC->Client_ReceivePartyInviteDirect(GetPlayerNickname(), this);

  // 2. 초대를 보낸 나 자신에게 시스템 메시지 전송
  Client_AddSystemMessage(FString::Printf(TEXT("[시스템] %s 님에게 파티 초대를 보냈습니다."), *TargetPC->GetPlayerNickname()));
}

void ANonPlayerController::Client_ReceivePartyInviteDirect_Implementation(const FString& InviterNickname, ANonPlayerController* InviterPC) {
  PendingPartyInviterPC = InviterPC;

  Client_AddSystemMessage(FString::Printf(TEXT("%s 님이 파티에 초대했습니다. [수락: Y / 거절: N]"), *InviterNickname));
  ShowInteractionRequest(EInteractionRequestType::PartyInvite, InviterNickname, InviterPC, 15.f);
}

bool ANonPlayerController::Server_RespondPartyInviteDirect_Validate(bool bAccept) {
  return true;
}

void ANonPlayerController::Server_RespondPartyInviteDirect_Implementation(bool bAccept) {
  if (PendingPartyInviterPC.IsValid()) {
    if (bAccept) {
      Client_AddSystemMessage(FString::Printf(TEXT("%s 님의 파티 초대를 수락했습니다."), *PendingPartyInviterPC->GetPlayerNickname()));
      PendingPartyInviterPC->Client_AddSystemMessage(FString::Printf(TEXT("%s 님이 파티 초대를 수락했습니다."), *GetPlayerNickname()));
    } else {
      Client_AddSystemMessage(FString::Printf(TEXT("%s 님의 파티 초대를 거절했습니다."), *PendingPartyInviterPC->GetPlayerNickname()));
      PendingPartyInviterPC->Client_AddSystemMessage(FString::Printf(TEXT("%s 님이 파티 초대를 거절했습니다."), *GetPlayerNickname()));
    }

    if (UPartyComponent* MyParty = GetPartyComponent()) {
      MyParty->SetPendingInviterPC(PendingPartyInviterPC.Get());
      MyParty->Server_RespondPartyInvite(bAccept);
    }
  }
  PendingPartyInviterPC = nullptr;
}

bool ANonPlayerController::Server_SendTradeRequestDirect_Validate(ANonCharacterBase* TargetChar) {
  return true;
}

void ANonPlayerController::Server_SendTradeRequestDirect_Implementation(ANonCharacterBase* TargetChar) {
  if (!TargetChar) return;

  ANonPlayerController* TargetPC = Cast<ANonPlayerController>(TargetChar->GetController());
  if (!TargetPC && GetWorld()) {
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It) {
      if (ANonPlayerController* NonPC = Cast<ANonPlayerController>(It->Get())) {
        if (NonPC->GetPawn() == TargetChar || NonPC->GetCharacter() == TargetChar) {
          TargetPC = NonPC;
          break;
        }
      }
    }
  }

  if (!TargetPC || TargetPC == this) return;

  TargetPC->PendingTradeRequesterPC = this;
  TargetPC->Client_ReceiveTradeRequestDirect(GetPlayerNickname(), this);

  Client_AddSystemMessage(FString::Printf(TEXT("%s 님에게 1:1 개인 거래를 신청했습니다."), *TargetPC->GetPlayerNickname()));
}

void ANonPlayerController::Client_ReceiveTradeRequestDirect_Implementation(const FString& RequesterNickname, ANonPlayerController* RequesterPC) {
  PendingTradeRequesterPC = RequesterPC;

  Client_AddSystemMessage(FString::Printf(TEXT("%s 님이 1:1 개인 거래를 신청했습니다. [수락: Y / 거절: N]"), *RequesterNickname));
  ShowInteractionRequest(EInteractionRequestType::TradeRequest, RequesterNickname, RequesterPC, 15.f);
}

bool ANonPlayerController::Server_RespondTradeRequestDirect_Validate(bool bAccept) {
  return true;
}

void ANonPlayerController::Server_RespondTradeRequestDirect_Implementation(bool bAccept) {
  if (PendingTradeRequesterPC.IsValid()) {
    if (bAccept) {
      Client_AddSystemMessage(FString::Printf(TEXT("%s 님과의 1:1 개인 거래를 시작합니다."), *PendingTradeRequesterPC->GetPlayerNickname()));
      PendingTradeRequesterPC->Client_AddSystemMessage(FString::Printf(TEXT("%s 님이 거래 신청을 수락했습니다."), *GetPlayerNickname()));
    } else {
      Client_AddSystemMessage(FString::Printf(TEXT("%s 님의 거래 신청을 거절했습니다."), *PendingTradeRequesterPC->GetPlayerNickname()));
      PendingTradeRequesterPC->Client_AddSystemMessage(FString::Printf(TEXT("%s 님이 거래 신청을 거절했습니다."), *GetPlayerNickname()));
    }

    if (UTradeComponent* MyTrade = GetTradeComponent()) {
      MyTrade->SetPendingRequesterPC(PendingTradeRequesterPC.Get());
      MyTrade->Server_RespondTradeRequest(bAccept);
    }
  }
  PendingTradeRequesterPC = nullptr;
}

bool ANonPlayerController::Server_SendPartyInviteByNickname_Validate(const FString& TargetNickname) {
  return true;
}

void ANonPlayerController::Server_SendPartyInviteByNickname_Implementation(const FString& TargetNickname) {
  const FString TrimmedName = TargetNickname.TrimStartAndEnd();
  if (TrimmedName.IsEmpty()) {
    Client_AddSystemMessage(TEXT("초대할 플레이어의 닉네임을 입력해 주세요. (예: /파티초대 닉네임)"));
    return;
  }

  ANonPlayerController* TargetPC = nullptr;
  if (GetWorld()) {
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It) {
      if (ANonPlayerController* NonPC = Cast<ANonPlayerController>(It->Get())) {
        const FString PCNick = NonPC->GetPlayerNickname().TrimStartAndEnd();
        FString CharName = TEXT("");
        if (ANonCharacterBase* Char = Cast<ANonCharacterBase>(NonPC->GetPawn())) {
          CharName = Char->GetPlayerName().TrimStartAndEnd();
        }

        if (PCNick.Equals(TrimmedName, ESearchCase::IgnoreCase) ||
            (!CharName.IsEmpty() && CharName.Equals(TrimmedName, ESearchCase::IgnoreCase))) {
          TargetPC = NonPC;
          break;
        }
      }
    }
  }

  if (!TargetPC) {
    Client_AddSystemMessage(FString::Printf(TEXT("'%s' 님을 찾을 수 없습니다. (오프라인이거나 이름이 다릅니다)"), *TrimmedName));
    return;
  }

  if (TargetPC == this) {
    Client_AddSystemMessage(TEXT("[시스템] 자기 자신은 파티에 초대할 수 없습니다."));
    return;
  }

  // 파티 초대 사전 유효성 검사 (이미 같은 파티, 다른 파티, 권한, 정원 초과 등)
  UPartyComponent* PartyComp = GetPartyComponent();
  if (!PartyComp) {
    PartyComp = FindComponentByClass<UPartyComponent>();
  }

  if (PartyComp) {
    FString FailReason;
    if (!PartyComp->CanInvite(TargetPC, FailReason)) {
      Client_AddSystemMessage(FailReason);
      return;
    }
    PartyComp->InvitePartyInternal(TargetPC);
  }

  // 1. 상대방 컨트롤러에 초대 알림 직통 전송 (RPC 전달 100% 보장)
  TargetPC->PendingPartyInviterPC = this;
  TargetPC->Client_ReceivePartyInviteDirect(GetPlayerNickname(), this);

  // 2. 초대를 보낸 나 자신에게 시스템 메시지 전송
  Client_AddSystemMessage(FString::Printf(TEXT("[시스템] %s 님에게 파티 초대를 보냈습니다."), *TargetPC->GetPlayerNickname()));
}

bool ANonPlayerController::Server_LeavePartyDirect_Validate() {
  return true;
}

void ANonPlayerController::Server_LeavePartyDirect_Implementation() {
  if (UPartyComponent* MyParty = GetPartyComponent()) {
    if (!MyParty->IsInParty()) {
      Client_AddSystemMessage(TEXT("[시스템] 현재 속해 있는 파티가 없습니다."));
      return;
    }

    MyParty->LeaveParty();
  }
}

bool ANonPlayerController::IsChatFocused() const
{
  if (FSlateApplication::IsInitialized())
  {
    TSharedPtr<SWidget> FocusedWidget = FSlateApplication::Get().GetKeyboardFocusedWidget();
    if (FocusedWidget.IsValid())
    {
      const FString WidgetType = FocusedWidget->GetTypeAsString();
      if (WidgetType.Contains(TEXT("EditableText")) || WidgetType.Contains(TEXT("MultiLineEditableText")))
      {
        return true;
      }
    }
  }
  return false;
}

void ANonPlayerController::OnHotkeyAcceptRequest()
{
  if (!IsLocalController()) return;

  if (InteractionRequestWidget && InteractionRequestWidget->IsInViewport() && InteractionRequestWidget->GetVisibility() == ESlateVisibility::Visible)
  {
    if (!IsChatFocused())
    {
      InteractionRequestWidget->AcceptRequest();
    }
  }
}

void ANonPlayerController::OnHotkeyDeclineRequest()
{
  if (!IsLocalController()) return;

  if (InteractionRequestWidget && InteractionRequestWidget->IsInViewport() && InteractionRequestWidget->GetVisibility() == ESlateVisibility::Visible)
  {
    if (!IsChatFocused())
    {
      InteractionRequestWidget->DeclineRequest();
    }
  }
}

void ANonPlayerController::ShowLoadingScreen(const FString& LoadingMessage)
{
  if (!IsLocalController()) return;

  // 1. 카메라 화면 페이드 아웃 (화면 전체 100% 암전 - 엔진 레벨 안전 처리)
  if (PlayerCameraManager)
  {
    PlayerCameraManager->StartCameraFade(0.0f, 1.0f, 0.4f, FLinearColor::Black, true, true);
  }

  // 2. 입력 제한 (로딩 중 불필요한 조작 잠금)
  FInputModeUIOnly UIOnlyMode;
  SetInputMode(UIOnlyMode);

  // 3. 로딩 위젯 생성 (LoadingWidgetClass가 지정되어 있지 않으면 ULoadingScreenWidget 기본 클래스 사용)
  if (!LoadingWidget)
  {
    TSubclassOf<ULoadingScreenWidget> ClassToUse = LoadingWidgetClass ? LoadingWidgetClass : TSubclassOf<ULoadingScreenWidget>(ULoadingScreenWidget::StaticClass());
    LoadingWidget = CreateWidget<ULoadingScreenWidget>(this, ClassToUse);
    if (LoadingWidget)
    {
      if (LoadingWidget->Text_Tip && !LoadingMessage.IsEmpty())
      {
        LoadingWidget->Text_Tip->SetText(FText::FromString(LoadingMessage));
      }
      if (!LoadingWidget->IsInViewport())
      {
        LoadingWidget->AddToViewport(99999);
      }
    }
  }
}

void ANonPlayerController::HideLoadingScreen()
{
  if (!IsLocalController()) return;

  // 로딩 위젯 제거
  if (LoadingWidget)
  {
    LoadingWidget->RemoveFromParent();
    LoadingWidget = nullptr;
  }

  // 카메라 화면 페이드 인 (서서히 밝아짐)
  if (PlayerCameraManager)
  {
    PlayerCameraManager->StartCameraFade(1.0f, 0.0f, 0.6f, FLinearColor::Black, false, false);
  }

  // 게임 입력 복구
  FInputModeGameOnly GameMode;
  SetInputMode(GameMode);
  bShowMouseCursor = false;
}

void ANonPlayerController::Client_HostDungeon_Implementation(const FString& InMapName)
{
  if (!IsLocalController()) return;

  // 1. 즉시 로딩 화면 표시 및 암전(Fade Out)
  ShowLoadingScreen(TEXT("던전 맵을 생성하고 있습니다..."));

  // 2. 이동 전 캐릭터 데이터 자동 세이브
  if (UGameInstance* GI = GetGameInstance())
  {
    if (USaveGameSubsystem* SaveSys = GI->GetSubsystem<USaveGameSubsystem>())
    {
      SaveSys->SaveGame();
      UE_LOG(LogTemp, Log, TEXT("[HostDungeon] 파티장 던전 이동 전 세이브 완료."));
    }
  }

  // 3. 방장도 로딩 화면(게이지, 팁)을 1.2초간 여유 있게 감상한 후 맵 오픈!
  FString FinalURL = InMapName;
  if (!FinalURL.StartsWith(TEXT("/Game/")))
  {
    FinalURL = FString::Printf(TEXT("/Game/Non/Maps/%s"), *InMapName);
  }
  FinalURL += TEXT("?listen");

  FTimerHandle HostTimer;
  GetWorld()->GetTimerManager().SetTimer(HostTimer, FTimerDelegate::CreateWeakLambda(this, [this, FinalURL]()
  {
    UE_LOG(LogTemp, Log, TEXT("[HostDungeon] 파티장 던전 호스팅 오픈: %s"), *FinalURL);
    ClientTravel(FinalURL, ETravelType::TRAVEL_Absolute);
  }), 1.2f, false);
}

void ANonPlayerController::Client_JoinDungeon_Implementation(const FString& InHostAddress, float DelaySeconds)
{
  if (!IsLocalController()) return;

  // 주소가 비어 있으면(파티장 = 허브 서버를 띄운 호스트) 내가 지금 접속해 있는 서버 주소로 접속
  FString HostAddress = InHostAddress;
  if (HostAddress.IsEmpty())
  {
    if (UNetConnection* ServerConn = GetNetConnection())
    {
      HostAddress = ServerConn->LowLevelGetRemoteAddress(false);
      HostAddress.RemoveFromStart(TEXT("::ffff:"));
    }
    if (HostAddress.IsEmpty())
    {
      HostAddress = TEXT("127.0.0.1");
    }
  }

  // 1. 즉시 로딩 화면 표시 및 암전(Fade Out) -> 2초 대기 체감 딜레이 완전 해소!
  ShowLoadingScreen(TEXT("파티장의 던전에 입장하는 중입니다..."));

  // 2. 이동 전 캐릭터 데이터 자동 세이브
  if (UGameInstance* GI = GetGameInstance())
  {
    if (USaveGameSubsystem* SaveSys = GI->GetSubsystem<USaveGameSubsystem>())
    {
      SaveSys->SaveGame();
      UE_LOG(LogTemp, Log, TEXT("[JoinDungeon] 파티원 던전 이동 전 세이브 완료."));
    }
  }

  // 3. 파티장이 리슨 서버를 띄울 수 있도록 약간 대기 후 호스트 IP로 접속!
  if (DelaySeconds > 0.0f)
  {
    FTimerHandle JoinTimer;
    GetWorld()->GetTimerManager().SetTimer(JoinTimer, FTimerDelegate::CreateWeakLambda(this, [this, HostAddress]()
    {
      UE_LOG(LogTemp, Log, TEXT("[JoinDungeon] 파티장 방으로 접속 시작: %s"), *HostAddress);
      ClientTravel(HostAddress, ETravelType::TRAVEL_Absolute);
    }), DelaySeconds, false);
  }
  else
  {
    UE_LOG(LogTemp, Log, TEXT("[JoinDungeon] 파티장 방으로 즉시 접속 시작: %s"), *HostAddress);
    ClientTravel(HostAddress, ETravelType::TRAVEL_Absolute);
  }
}

bool ANonPlayerController::Server_RequestPartyDungeonTravel_Validate(const FString& InMapName)
{
  return true;
}

void ANonPlayerController::Server_RequestPartyDungeonTravel_Implementation(const FString& InMapName)
{
  if (InMapName.IsEmpty()) return;

  UPartyComponent* PartyComp = GetPartyComponent();
  if (PartyComp && PartyComp->IsInParty())
  {
    // 파티 중인 경우: 파티장만 출발 명령 가능
    if (!PartyComp->IsPartyLeader())
    {
      UE_LOG(LogTemp, Warning, TEXT("[DungeonTravel] 파티장이 아니므로 던전 이동을 요청할 수 없습니다."));
      return;
    }

    const FPartyData& PartyData = PartyComp->GetPartyData();
    UE_LOG(LogTemp, Log, TEXT("[DungeonTravel] 파티원 %d명 워프레임 방식 던전 이동 시작: %s"), PartyData.Members.Num(), *InMapName);

    // 파티원이 접속할 주소 = 이 서버가 보는 파티장 PC의 IP (한 PC 테스트면 127.0.0.1)
    // 파티장이 이 서버를 직접 띄운 호스트면 연결이 없으므로 빈 문자열 -> 파티원이 자기가 접속 중인 서버 주소를 사용
    FString LeaderAddress;
    if (UNetConnection* LeaderConn = GetNetConnection())
    {
      LeaderAddress = LeaderConn->LowLevelGetRemoteAddress(false);
      LeaderAddress.RemoveFromStart(TEXT("::ffff:"));
    }

    // 1. 파티장(본인)에게 먼저 리슨 서버(?listen) 오픈 명령
    Client_HostDungeon(InMapName);

    // 2. 다른 파티원들에게는 2초 후 파티장 방으로 접속(Join) 명령!
    for (const FPartyMemberInfo& Member : PartyData.Members)
    {
      if (ANonPlayerController* MemberPC = Member.PlayerController.Get())
      {
        if (MemberPC != this) // 파티원만 접속 명령
        {
          MemberPC->Client_JoinDungeon(LeaderAddress, 2.8f);
        }
      }
    }
  }
  else
  {
    // 솔로 플레이어인 경우: 혼자 리슨 서버로 오픈
    UE_LOG(LogTemp, Log, TEXT("[DungeonTravel] 솔로 플레이어 던전 입장: %s"), *InMapName);
    Client_HostDungeon(InMapName);
  }
}

void ANonPlayerController::Client_OnCorpseLooted_Implementation(AActor* LootedCorpse)
{
  if (!LootedCorpse) return;

  LootedCorpses.Add(LootedCorpse);

  // 1) 해당 시체의 외곽선(아웃라인) 즉시 Off
  if (LootedCorpse->GetClass()->ImplementsInterface(UNonInteractableInterface::StaticClass()))
  {
    INonInteractableInterface::Execute_SetInteractHighlight(LootedCorpse, false);
  }

  // 2) 만약 현재 바라보고 있던 타겟이 이 시체라면 타겟 해제 및 [F] 프롬프트 UI 닫기
  if (CurrentInteractTarget.Get() == LootedCorpse)
  {
    CurrentInteractTarget = nullptr;
    if (CachedChar)
    {
      if (UNonUIManagerComponent* UI = CachedChar->FindComponentByClass<UNonUIManagerComponent>())
      {
        UI->HideInteractPrompt();
      }
    }
  }
}


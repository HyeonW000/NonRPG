// GA_GroundTarget.cpp
// 모든 몽타주/AOE/캐스팅 파라미터를 SkillDataAsset의 FAOEConfig 에서 읽음
// → GA 블루프린트 1개로 모든 장판 스킬 처리

#include "Ability/Skills/GA_GroundTarget.h"
#include "Core/NonGameplayTags.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitInputPress.h"
#include "Ability/NonAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Character/NonCharacterBase.h"
#include "Character/EnemyCharacter.h"
#include "Combat/DamageAOE.h"
#include "Core/NonUIManagerComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "Skill/SkillManagerComponent.h"
#include "Skill/SkillTypes.h"
#include "TimerManager.h"
#include "UI/InGameHUD.h"

// ── 헬퍼: UIManager → InGameHUD ──────────────────────────────────
namespace
{
    static UInGameHUD* GetHUDFor_GroundTarget(const FGameplayAbilityActorInfo* Info)
    {
        if (!Info || !Info->AvatarActor.IsValid())
        {
            return nullptr;
        }
        if (UNonUIManagerComponent* M = Cast<UNonUIManagerComponent>(
                Info->AvatarActor.Get()->GetComponentByClass(
                    UNonUIManagerComponent::StaticClass())))
        {
            return M->GetInGameHUD();
        }
        return nullptr;
    }
}


// ─────────────────────────────────────────────────────────────────
UGA_GroundTarget::UGA_GroundTarget() {
  InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}

// ═════════════════════════════════════════════════════════════════
// ActivateAbility
// ═════════════════════════════════════════════════════════════════
void UGA_GroundTarget::ActivateAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo *ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData *TriggerEventData) {
  if (!ActorInfo || !ActorInfo->OwnerActor.IsValid()) {
    EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
    return;
  }

  AActor *Owner = ActorInfo->OwnerActor.Get();
  UAbilitySystemComponent *ASC = ActorInfo->AbilitySystemComponent.Get();
  if (!Owner || !ASC) {
    EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
    return;
  }

  USkillManagerComponent *SkillMgr =
      Owner->FindComponentByClass<USkillManagerComponent>();
  if (!SkillMgr) {
    EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
    return;
  }

  // 이 어빌리티 등록(핸들)이 어떤 스킬인지 (스킬마다 별도 등록)
  const FName SkillId = SkillMgr->FindSkillIdBySpecHandle(Handle);
  if (SkillId.IsNone()) {
    EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
    return;
  }

  USkillDataAsset *DA = SkillMgr->GetDataAsset();
  if (!DA) {
    EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
    return;
  }

  CachedRow = DA->Skills.Find(SkillId);
  if (!CachedRow || !CachedRow->Casting.bIsGroundTarget) {
    EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
    return;
  }

  // 레벨/계수
  const int32 Level = SkillMgr->GetSkillLevel(SkillId);
  CurrentSkillLevel = FMath::Max(1, Level);
  CurrentDamageScale = 1.f;
  float StunDuration = 0.f;

  if (CachedRow->Combat.LevelScalars.IsValidIndex(CurrentSkillLevel - 1))
    CurrentDamageScale = CachedRow->Combat.LevelScalars[CurrentSkillLevel - 1];
  if (CachedRow->StatusEffect.StunDurations.IsValidIndex(CurrentSkillLevel - 1))
    StunDuration = CachedRow->StatusEffect.StunDurations[CurrentSkillLevel - 1];

  if (ANonCharacterBase *NC =
          Cast<ANonCharacterBase>(ActorInfo->AvatarActor.Get())) {
    NC->SetLastSkillDamageScale(CurrentDamageScale);
    NC->SetLastSkillGroggy(CachedRow->Combat.GroggyAmount);
    NC->SetLastSkillThreat(CachedRow->Combat.ThreatMultiplier);
    NC->SetLastSkillLevel(CurrentSkillLevel);
    NC->SetLastSkillStunDuration(StunDuration);
    NC->SetLastSkillSpawnClass(CachedRow->Casting.ProjectileClass);
    NC->SetForceFullBody(true);
  }

  // 자원 소모
  const float CostVal = SkillMgr->GetSkillCost(*CachedRow, Level);
  if (CostVal > 0.f) {
    FGameplayAttribute CostAttr;
    if (CachedRow->Cost.CostType == ESkillCostType::SP)
        CostAttr = UNonAttributeSet::GetSPAttribute();
    else if (CachedRow->Cost.CostType == ESkillCostType::MP)
        CostAttr = UNonAttributeSet::GetMPAttribute();
    else if (CachedRow->Cost.CostType == ESkillCostType::HP)
        CostAttr = UNonAttributeSet::GetHPAttribute();

    if (CostAttr.IsValid()) {
      const float CurrentVal = ASC->GetNumericAttribute(CostAttr);
      const bool bIsHPCost = (CachedRow->Cost.CostType == ESkillCostType::HP);
      if (CurrentVal < CostVal || (bIsHPCost && CurrentVal <= 1.0f)) {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
        return;
      }
      // 서버에서만 비용 GameplayEffect 적용 (HP 소모는 1 미만으로 안 내림)
      SkillMgr->ApplySkillCost(*CachedRow, Level);
    }
  }

  if (!CommitAbility(Handle, ActorInfo, ActivationInfo)) {
    EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
    return;
  }

  // 발동 확정: 연계 정리, 다음 연계 대기, 쿨타임 시작 (서버·본인 양쪽)
  SkillMgr->OnSkillActivated(SkillId);

  if (CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::InstantAoE)
  {
      FVector TargetLoc;
      const float Range = CachedRow->Casting.AOEConfig.MaxTargetRange;
      GetCameraAimGroundLocation(TargetLoc, Range);
      ConfirmedTargetLocation = TargetLoc;
      
      if (ANonCharacterBase* NC = Cast<ANonCharacterBase>(ActorInfo->AvatarActor.Get()))
      {
          NC->SetLastSkillTargetLocation(ConfirmedTargetLocation);
          NC->SetLastSkillTargetActor(NC->FocusedActor);
      }
      
      StartReleasingPhase();
  }
  else
  {
      StartCastingPhase();
  }
}

// ═════════════════════════════════════════════════════════════════
// [1단계] 캐스팅
// ═════════════════════════════════════════════════════════════════
void UGA_GroundTarget::StartCastingPhase() {
  CurrentPhase = EGroundTargetPhase::Casting;
  RegisterHitCancelListener();

  const float CastTime = CachedRow ? CachedRow->Casting.CastTime : 2.f;

  UAnimMontage *CastMontage =
      CachedRow ? CachedRow->Casting.CastingMontage.Get() : nullptr;
  if (CastMontage) {
    UAbilityTask_PlayMontageAndWait *Task =
        UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
            this, FName("CastingMontageTask"), CastMontage, 1.f);
    if (Task)
      Task->ReadyForActivation();
  }

  // 이동 감지 Tick
  GetWorld()->GetTimerManager().SetTimer(
      CastingTickHandle, this, &UGA_GroundTarget::CastingTick, 0.05f, true);

  // HUD + 이벤트
  OnCastingStarted(CastTime);
  if (UInGameHUD *HUD = GetHUDFor_GroundTarget(CurrentActorInfo))
    HUD->StartCasting(CastTime);

  // [New] 동시 조준 모드인 경우 캐스팅과 동시에 데칼 조준 활성화
  if (CachedRow && (CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::SimultaneousCastAndTarget ||
                    CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::SimultaneousCastThenClick))
  {
      TSubclassOf<AActor> DClass = CachedRow->Casting.AOEConfig.DecalClass;
      const float Range = CachedRow->Casting.AOEConfig.MaxTargetRange;
      FVector InitLoc;
      GetCameraAimGroundLocation(InitLoc, Range);
      SpawnDecal(InitLoc, DClass);
      
      GetWorld()->GetTimerManager().SetTimer(TargetingTickHandle, this,
                                             &UGA_GroundTarget::TargetingTick,
                                             0.016f, true);
  }

  if (CastTime <= 0.f)
    OnCastingTimerExpired();
  else
    GetWorld()->GetTimerManager().SetTimer(
        CastTimerHandle, this, &UGA_GroundTarget::OnCastingTimerExpired,
        CastTime, false);
}

void UGA_GroundTarget::OnCastingTimerExpired() {
  GetWorld()->GetTimerManager().ClearTimer(CastingTickHandle);

  OnCastingCompleted();
  if (UInGameHUD *HUD = GetHUDFor_GroundTarget(CurrentActorInfo))
    HUD->StopCasting();

  // [New] 동시 조준 모드인 경우 캐스팅 만료와 동시에 자동 확정 및 발사 처리
  if (CachedRow && CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::SimultaneousCastAndTarget)
  {
      OnConfirmTarget();
  }
  else if (CachedRow && CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::SimultaneousCastThenClick)
  {
      // 캐스팅은 완료되었지만 즉시 격발하지 않고, 데칼 조준이 유지된 상태로 클릭 입력을 대기합니다.
      CurrentPhase = EGroundTargetPhase::Targeting;
  }
  else
  {
      StartTargetingPhase();
  }
}

// ─────────────────────────────────────────────────────────────────
void UGA_GroundTarget::CastingTick() {
  if (CachedRow && CachedRow->Casting.bCanMoveWhileCasting)
    return;
  if (!CurrentActorInfo || !CurrentActorInfo->AvatarActor.IsValid())
    return;
  APawn *Pawn = Cast<APawn>(CurrentActorInfo->AvatarActor.Get());
  if (Pawn && Pawn->GetVelocity().SizeSquared2D() > 100.f * 100.f)
    OnCancelTarget();
}

// ─────────────────────────────────────────────────────────────────
// 피격 캔슬
// ─────────────────────────────────────────────────────────────────
void UGA_GroundTarget::RegisterHitCancelListener() {
  UAbilitySystemComponent *ASC =
      CurrentActorInfo ? CurrentActorInfo->AbilitySystemComponent.Get()
                       : nullptr;
  if (!ASC)
    return;
  const FGameplayTag Tag =
      NonTags::State_HitReacting.GetTag();
  HitTagEventHandle =
      ASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved)
          .AddUObject(this, &UGA_GroundTarget::OnHitTagChanged);
}

void UGA_GroundTarget::UnregisterHitCancelListener() {
  UAbilitySystemComponent *ASC =
      CurrentActorInfo ? CurrentActorInfo->AbilitySystemComponent.Get()
                       : nullptr;
  if (!ASC)
    return;
  const FGameplayTag Tag =
      NonTags::State_HitReacting.GetTag();
  ASC->UnregisterGameplayTagEvent(HitTagEventHandle, Tag,
                                  EGameplayTagEventType::NewOrRemoved);
}

void UGA_GroundTarget::OnHitTagChanged(const FGameplayTag Tag, int32 NewCount) {
  if (NewCount > 0 && IsActive())
    OnCancelTarget();
}

// ═════════════════════════════════════════════════════════════════
// [2단계] 조준
// ═════════════════════════════════════════════════════════════════
void UGA_GroundTarget::StartTargetingPhase() {
  CurrentPhase = EGroundTargetPhase::Targeting;

  if (CurrentActorInfo && CurrentActorInfo->AvatarActor.IsValid()) {
    if (ANonCharacterBase *NC =
            Cast<ANonCharacterBase>(CurrentActorInfo->AvatarActor.Get())) {
      if (CachedRow && CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::CastThenTarget)
      {
          NC->SetLookInputBlocked(true);

          if (APlayerController* PC = Cast<APlayerController>(NC->GetController()))
          {
              FVector ForwardStartLoc = NC->GetActorLocation() + (NC->GetActorForwardVector() * 400.f);
              FVector2D ScreenPos;
              if (PC->ProjectWorldLocationToScreen(ForwardStartLoc, ScreenPos))
              {
                  PC->SetMouseLocation(FMath::RoundToInt(ScreenPos.X), FMath::RoundToInt(ScreenPos.Y));
              }
          }
      }
    }
  }

  TSubclassOf<AActor> DClass =
      CachedRow ? CachedRow->Casting.AOEConfig.DecalClass : nullptr;
  const float Range = CachedRow ? CachedRow->Casting.AOEConfig.MaxTargetRange : 1000.f;
  FVector InitLoc;
  
  if (CachedRow && CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::CastThenTarget)
  {
      GetMouseGroundLocation(InitLoc, Range);
  }
  else
  {
      GetCameraAimGroundLocation(InitLoc, Range);
  }
  SpawnDecal(InitLoc, DClass);

  GetWorld()->GetTimerManager().SetTimer(TargetingTickHandle, this,
                                         &UGA_GroundTarget::TargetingTick,
                                         0.016f, true);
}

void UGA_GroundTarget::TargetingTick() {
  const float Range = CachedRow ? CachedRow->Casting.AOEConfig.MaxTargetRange : 1000.f;

  FVector TargetLoc;
  bool bGotLoc = false;
  if (CachedRow && CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::CastThenTarget)
  {
      bGotLoc = GetMouseGroundLocation(TargetLoc, Range);
  }
  else
  {
      bGotLoc = GetCameraAimGroundLocation(TargetLoc, Range);
  }

  if (bGotLoc && ActiveDecal.IsValid()) {
    ActiveDecal->SetActorLocation(TargetLoc);
  }

  if (CurrentActorInfo && CurrentActorInfo->AvatarActor.IsValid()) {
    if (APawn *Pawn = Cast<APawn>(CurrentActorInfo->AvatarActor.Get())) {
      if (Pawn->GetVelocity().SizeSquared2D() > 100.f * 100.f) {
        OnCancelTarget();
        return;
      }

      if (APlayerController *PC =
              Cast<APlayerController>(Pawn->GetController())) {
        if (PC->IsInputKeyDown(EKeys::LeftMouseButton)) {
          if (CachedRow && (CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::SimultaneousCastAndTarget ||
                            CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::SimultaneousCastThenClick))
          {
              if (CurrentPhase == EGroundTargetPhase::Targeting)
              {
                  OnConfirmTarget();
                  return;
              }
          }
          else
          {
              OnConfirmTarget();
              return;
          }
        }

        if (PC->IsInputKeyDown(EKeys::RightMouseButton)) {
          OnCancelTarget();
          return;
        }
      }
    }
  }
}

void UGA_GroundTarget::OnConfirmTarget() {
  GetWorld()->GetTimerManager().ClearTimer(TargetingTickHandle);

  const float Range = CachedRow ? CachedRow->Casting.AOEConfig.MaxTargetRange : 1000.f;
  
  if (CachedRow && CachedRow->Casting.AOEConfig.TargetType == EGroundTargetType::CastThenTarget)
  {
      GetMouseGroundLocation(ConfirmedTargetLocation, Range);
  }
  else
  {
      GetCameraAimGroundLocation(ConfirmedTargetLocation, Range);
  }

  if (CurrentActorInfo && CurrentActorInfo->AvatarActor.IsValid()) {
    if (ANonCharacterBase *NC =
            Cast<ANonCharacterBase>(CurrentActorInfo->AvatarActor.Get())) {
      NC->SetLastSkillTargetLocation(ConfirmedTargetLocation);
      NC->SetLastSkillTargetActor(NC->FocusedActor);
      NC->SetLookInputBlocked(false);
    }
  }

  DestroyDecal();
  UnregisterHitCancelListener();

  StartReleasingPhase();
}

void UGA_GroundTarget::CancelCastingForWeaponChange() {
  if (!IsActive())
    return;
  if (CurrentPhase == EGroundTargetPhase::Casting || CurrentPhase == EGroundTargetPhase::Targeting) {
    OnCancelTarget();
  }
}

void UGA_GroundTarget::OnCancelTarget() {
  GetWorld()->GetTimerManager().ClearTimer(CastTimerHandle);
  GetWorld()->GetTimerManager().ClearTimer(CastingTickHandle);
  GetWorld()->GetTimerManager().ClearTimer(TargetingTickHandle);
  UnregisterHitCancelListener();
  DestroyDecal();

  if (CurrentActorInfo && CurrentActorInfo->AvatarActor.IsValid()) {
    if (ANonCharacterBase *NC =
            Cast<ANonCharacterBase>(CurrentActorInfo->AvatarActor.Get())) {
      NC->SetLookInputBlocked(false);
    }
  }

  OnSkillCancelled();
  if (UInGameHUD *HUD = GetHUDFor_GroundTarget(CurrentActorInfo))
    HUD->StopCasting();
  EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true,
             true);
}

// ═════════════════════════════════════════════════════════════════
// [3단계] 격발
// ═════════════════════════════════════════════════════════════════
void UGA_GroundTarget::StartReleasingPhase() {
  CurrentPhase = EGroundTargetPhase::Releasing;

  // 클릭 즉시 데미지/장판 스폰
  SpawnAOE();

  // 다른 슬롯(UpperBody 구별)을 사용할 경우 기존 Cast(DefaultSlot)가 살아있어서
  // 충돌하는 것을 방지
  if (CurrentActorInfo && CurrentActorInfo->AvatarActor.IsValid()) {
    if (ACharacter *C = Cast<ACharacter>(CurrentActorInfo->AvatarActor.Get())) {
      UAnimMontage *CastMontage =
          CachedRow ? CachedRow->Casting.CastingMontage.Get() : nullptr;
      if (CastMontage)
        C->StopAnimMontage(CastMontage);

      // [핵심 픽스] 캐스팅 단계에서 다리 이동을 막기 위해 켜뒀던 ForceFullBody를 꺼줍니다!
      // 이걸 꺼야만 유저님의 애님 그래프가 Ground Speed > 1 일 때 UpperBodyPose 블렌딩으로 정상 전환됩니다.
      if (ANonCharacterBase *NC = Cast<ANonCharacterBase>(C)) {
        NC->SetForceFullBody(false);
      }
    }
  }

  UAnimMontage *RelMontage = CachedRow ? CachedRow->Combat.Montage.Get() : nullptr;
  if (RelMontage) {
    UAbilityTask_PlayMontageAndWait *Task =
        UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
            this, FName("ShootMontageTask"), RelMontage, 1.f);
    if (Task) {
      Task->OnCompleted.AddDynamic(this,
                                   &UGA_GroundTarget::OnReleaseMontageFinished);
      Task->OnCancelled.AddDynamic(
          this, &UGA_GroundTarget::OnReleaseMontageCancelled);
      Task->OnInterrupted.AddDynamic(
          this, &UGA_GroundTarget::OnReleaseMontageCancelled);
      Task->ReadyForActivation();
      return;
    }
  }

  // 몽타주가 없거나 실행 실패 시 즉시 종료
  if (IsActive())
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true,
               false);
}

void UGA_GroundTarget::OnReleaseMontageFinished() {
  // 몽타주가 끝났으므로 어빌리티 최종 종료
  if (IsActive())
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true,
               false);
}

void UGA_GroundTarget::OnReleaseMontageCancelled() {
  if (IsActive())
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true,
               true);
}

void UGA_GroundTarget::SpawnAOE() {
  if (!IsActive() || !CachedRow)
    return;

  const FAOEConfig &Cfg = CachedRow->Casting.AOEConfig;
  if (!Cfg.AOEClass || !GetWorld()) {
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo,
               false, false);
    return;
  }

  AActor *Owner =
      CurrentActorInfo ? CurrentActorInfo->AvatarActor.Get() : nullptr;

  const FVector SpawnLoc = ConfirmedTargetLocation + FVector(0.f, 0.f, 10.f);
  ADamageAOE *AOE = GetWorld()->SpawnActorDeferred<ADamageAOE>(
      Cfg.AOEClass, FTransform(FRotator::ZeroRotator, SpawnLoc), Owner,
      Cast<APawn>(Owner), ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

  if (AOE) {
    // 시전자(Owner)에 따른 피격 대상 팀(Team) 동적 연동
    if (Cast<ANonCharacterBase>(Owner))
    {
        AOE->Team = ETeamSide::Player;
    }
    else if (Cast<AEnemyCharacter>(Owner))
    {
        AOE->Team = ETeamSide::Enemy;
    }

    // DataAsset 파라미터 전달
    AOE->bDebugDraw = Cfg.bDebugDraw;
    AOE->bServerOnly = Cfg.bServerOnly;

    if (Cfg.AdditionalEffects.Num() > 0) {
      AOE->AdditionalEffect = Cfg.AdditionalEffects[0];
    }

    // Shape별로 Configure 호출 (BeginPlay 전)
    switch (Cfg.Shape) {
    case EAOEShape::Sphere:
      AOE->ConfigureSphere(Cfg.Radius, CurrentDamageScale, Cfg.Lifespan);
      break;
    case EAOEShape::Box:
      AOE->ConfigureBox(Cfg.BoxExtent, CurrentDamageScale, Cfg.Lifespan);
      break;
    case EAOEShape::Capsule:
      // Capsule 전용 Configure 가 없으면 Sphere 로 폴백
      AOE->ConfigureSphere(Cfg.Radius, CurrentDamageScale, Cfg.Lifespan);
      break;
    }

    AOE->FinishSpawning(FTransform(FRotator::ZeroRotator, SpawnLoc));
    OnAOESpawned(AOE, ConfirmedTargetLocation);
  }

  // 여기서 EndAbility를 부르지 않음! (몽타주 끝날 때까지 스킬 유지)
}

// ═════════════════════════════════════════════════════════════════
// EndAbility
// ═════════════════════════════════════════════════════════════════
void UGA_GroundTarget::EndAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo *ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    bool bReplicateEndAbility, bool bWasCancelled) {
  if (GetWorld()) {
    GetWorld()->GetTimerManager().ClearTimer(CastTimerHandle);
    GetWorld()->GetTimerManager().ClearTimer(CastingTickHandle);
    GetWorld()->GetTimerManager().ClearTimer(TargetingTickHandle);
  }
  UnregisterHitCancelListener();
  DestroyDecal();

  if (ActorInfo && ActorInfo->AvatarActor.IsValid())
    if (ANonCharacterBase *NC =
            Cast<ANonCharacterBase>(ActorInfo->AvatarActor.Get())) {
      NC->SetLookInputBlocked(false);
      NC->SetForceFullBody(false);
    }

  Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility,
                    bWasCancelled);
}

// ─────────────────────────────────────────────────────────────────
// 유틸리티
// ─────────────────────────────────────────────────────────────────
bool UGA_GroundTarget::GetMouseGroundLocation(FVector &OutLocation,
                                              float MaxRange) const {
  if (!CurrentActorInfo || !CurrentActorInfo->AvatarActor.IsValid())
    return false;
  APawn *Pawn = Cast<APawn>(CurrentActorInfo->AvatarActor.Get());
  if (!Pawn)
    return false;
  APlayerController *PC = Cast<APlayerController>(Pawn->GetController());
  if (!PC)
    return false;

  // 카메라 기준 마우스 레이
  FVector WorldLoc, WorldDir;
  if (!PC->DeprojectMousePositionToWorld(WorldLoc, WorldDir))
    return false;

  FCollisionQueryParams Params;
  Params.AddIgnoredActor(Pawn);
  const FVector PawnLoc = Pawn->GetActorLocation();

  // [마법의 수학 투사] 장애물(돌, 나무)에 걸리는 것을 무시하기 위해 카메라 뷰를
  // 캐릭터 발밑 절대 평면에 수식 투사!
  FVector PlaneLoc;
  if (FMath::Abs(WorldDir.Z) > 0.001f) {
    float T = (PawnLoc.Z - WorldLoc.Z) / WorldDir.Z;
    if (T > 0.f)
      PlaneLoc = WorldLoc + WorldDir * T;
    else {
      // T가 음수면 카메라가 하늘이나 벼랑을 향하고 있다는 뜻! (이전 Snap 문제
      // 원인) 카메라가 가리키는 X, Y 방향성을 그대로 가져와서 그 방향으로 투사
      FVector FlatDir = FVector(WorldDir.X, WorldDir.Y, 0.f).GetSafeNormal();
      if (FlatDir.IsNearlyZero())
        FlatDir = Pawn->GetActorForwardVector();
      PlaneLoc = PawnLoc + FlatDir * MaxRange;
    }
  } else {
    PlaneLoc = PawnLoc + Pawn->GetActorForwardVector() * MaxRange;
  }

  // 수평 거리 제어 (MaxRange 클램프)
  FVector Delta = PlaneLoc - PawnLoc;
  Delta.Z = 0.f; // 2D 평면 거리
  const float Dist = Delta.Size();

  if (Dist > MaxRange && Dist > 0.001f) {
    const float S = MaxRange / Dist;
    PlaneLoc.X = PawnLoc.X + Delta.X * S;
    PlaneLoc.Y = PawnLoc.Y + Delta.Y * S;
  }

  // 구해진 이상적인 위치(허공/바닥 아래일 수 있음)에서 진짜 지형 바닥을 찾기
  // 위해 수직 레이저 트레이스 발사
  FVector TraceStart = PlaneLoc;
  TraceStart.Z = PawnLoc.Z + 2000.f; // 머리 한참 위에서 시작
  FVector TraceEnd = TraceStart - FVector(0, 0, 4000.f);

  FHitResult DownHit;
  // 이제 순수하게 위에서 아래로만 쏘기 때문에, 시야를 가리는 나무 같은 것에
  // 전혀 안 걸립니다.
  if (GetWorld()->LineTraceSingleByChannel(DownHit, TraceStart, TraceEnd,
                                           ECC_Visibility, Params))
    PlaneLoc.Z = DownHit.ImpactPoint.Z;
  else
    PlaneLoc.Z = PawnLoc.Z; // 안전 장치

  OutLocation = PlaneLoc;
  return true;
}

void UGA_GroundTarget::SpawnDecal(const FVector &Location,
                                  TSubclassOf<AActor> DecalClass) {
  if (!DecalClass || !GetWorld())
    return;
  FActorSpawnParameters P;
  P.SpawnCollisionHandlingOverride =
      ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  ActiveDecal = GetWorld()->SpawnActor<AActor>(DecalClass, Location,
                                               FRotator::ZeroRotator, P);
}

void UGA_GroundTarget::DestroyDecal() {
  if (ActiveDecal.IsValid()) {
    ActiveDecal->Destroy();
    ActiveDecal.Reset();
  }
}

// ─────────────────────────────────────────────────────────────────
// 입력 액션 콜백
// ─────────────────────────────────────────────────────────────────
void UGA_GroundTarget::OnConfirmTargetInput(float TimeWaited) {
  OnConfirmTarget();
}

void UGA_GroundTarget::OnCancelTargetInput(float TimeWaited) {
  OnCancelTarget();
}

bool UGA_GroundTarget::GetCameraAimGroundLocation(FVector &OutLocation, float MaxRange) const {
  if (!CurrentActorInfo || !CurrentActorInfo->AvatarActor.IsValid())
    return false;
  APawn *Pawn = Cast<APawn>(CurrentActorInfo->AvatarActor.Get());
  if (!Pawn)
    return false;
  APlayerController *PC = Cast<APlayerController>(Pawn->GetController());
  if (!PC)
    return false;

  FVector CameraLoc;
  FRotator CameraRot;
  PC->GetPlayerViewPoint(CameraLoc, CameraRot);
  FVector CameraDir = CameraRot.Vector();

  FCollisionQueryParams Params;
  Params.AddIgnoredActor(Pawn);
  const FVector PawnLoc = Pawn->GetActorLocation();

  FVector PlaneLoc;
  if (FMath::Abs(CameraDir.Z) > 0.001f) {
    float T = (PawnLoc.Z - CameraLoc.Z) / CameraDir.Z;
    if (T > 0.f)
      PlaneLoc = CameraLoc + CameraDir * T;
    else {
      FVector FlatDir = FVector(CameraDir.X, CameraDir.Y, 0.f).GetSafeNormal();
      if (FlatDir.IsNearlyZero())
        FlatDir = Pawn->GetActorForwardVector();
      PlaneLoc = PawnLoc + FlatDir * MaxRange;
    }
  } else {
    PlaneLoc = PawnLoc + Pawn->GetActorForwardVector() * MaxRange;
  }

  FVector Delta = PlaneLoc - PawnLoc;
  Delta.Z = 0.f;
  const float Dist = Delta.Size();
  if (Dist > MaxRange && Dist > 0.001f) {
    const float S = MaxRange / Dist;
    PlaneLoc.X = PawnLoc.X + Delta.X * S;
    PlaneLoc.Y = PawnLoc.Y + Delta.Y * S;
  }

  FVector TraceStart = PlaneLoc;
  TraceStart.Z = PawnLoc.Z + 2000.f;
  FVector TraceEnd = TraceStart - FVector(0, 0, 4000.f);

  FHitResult DownHit;
  if (GetWorld()->LineTraceSingleByChannel(DownHit, TraceStart, TraceEnd, ECC_Visibility, Params))
    PlaneLoc.Z = DownHit.ImpactPoint.Z;
  else
    PlaneLoc.Z = PawnLoc.Z;

  OutLocation = PlaneLoc;
  return true;
}

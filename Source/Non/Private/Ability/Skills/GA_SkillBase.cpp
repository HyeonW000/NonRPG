#include "Ability/Skills/GA_SkillBase.h"
#include "Core/NonGameplayTags.h"
#include "Skill/SkillManagerComponent.h"
#include "Skill/SkillTypes.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Character/NonCharacterBase.h"
#include "Character/EnemyCharacter.h"
#include "Combat/NonThreatComponent.h"
#include "EngineUtils.h"
#include "Ability/NonAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UI/InGameHUD.h"
#include "Core/NonUIManagerComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"

// ── 헬퍼: UIManager → InGameHUD ──────────────────────────────────
namespace
{
    static UInGameHUD* GetHUDFor_SkillBase(const FGameplayAbilityActorInfo* Info)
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


namespace
{
    /** 두 캐릭터 사이를 벽이 가리는지 (캐릭터와 겹침 전용 영역은 무시) */
    bool IsWallBetween(const AActor* From, const AActor* To)
    {
        const UWorld* World = From->GetWorld();
        FCollisionQueryParams Params(SCENE_QUERY_STAT(TauntWall), false, From);
        Params.AddIgnoredActor(To);
        const FVector Start = From->GetActorLocation() + FVector(0.f, 0.f, 60.f);
        const FVector End = To->GetActorLocation() + FVector(0.f, 0.f, 60.f);
        for (int32 i = 0; i < 8; ++i)
        {
            FHitResult Hit;
            if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
            {
                return false;
            }
            const AActor* HitActor = Hit.GetActor();
            const bool bBelongsToPawn = HitActor && (HitActor->IsA<APawn>() || (HitActor->GetOwner() && HitActor->GetOwner()->IsA<APawn>()));
            if (!bBelongsToPawn)
            {
                return true;
            }
            Params.AddIgnoredActor(HitActor); // 다른 캐릭터나 그 무기는 벽이 아님
        }
        return false;
    }
}

UGA_SkillBase::UGA_SkillBase()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    bRetriggerInstancedAbility = true; // [Combo Fix] 1타 시전 도중 2타 연계 스킬(동일 어빌리티 클래스) 재시전 허용!
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;

    // 🔥 스킬 실행 동안 캐릭터에게 State.Skill 태그 부여 (상체/풀바디 회전 판별 및 점프/상호작용 차단용)
    ActivationOwnedTags.AddTag(NonTags::State_Skill.GetTag());

    // 💥 넉다운/스턴/사망 중에는 공격 및 스킬 발동을 원천 차단! (에디터에서도 자유롭게 추가/수정 가능)
    ActivationBlockedTags.AddTag(NonTags::State_Knockdown.GetTag());
    ActivationBlockedTags.AddTag(NonTags::State_CrowdControl.GetTag());
    ActivationBlockedTags.AddTag(NonTags::State_Dead.GetTag());
}

void UGA_SkillBase::ActivateAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

    if (!ActorInfo || !ActorInfo->OwnerActor.IsValid())
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
        return;
    }

    AActor* OwnerActor = ActorInfo->OwnerActor.Get();
    if (!OwnerActor)
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
        return;
    }

    // ASC 필수
    UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get();
    if (!ASC)
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
        return;
    }

    // SkillManager 찾기
    USkillManagerComponent* SkillMgr =
        OwnerActor->FindComponentByClass<USkillManagerComponent>();

    if (!SkillMgr)
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
        return;
    }

    // 이 어빌리티 등록(핸들)이 어떤 스킬인지 (스킬마다 별도 등록)
    const FName SkillId = SkillMgr->FindSkillIdBySpecHandle(Handle);
    if (SkillId.IsNone())
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
        return;
    }

    const FSkillRow* Row = SkillMgr->FindSkillRow(SkillId);
    if (!Row)
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
        return;
    }

    // 🔥 풀바디 모션 vs 상체 블렌딩 모션 결정:
    // 버프 스킬이거나, Combat.bForceFullBody 가 false 인 스킬은 상체 블렌딩(Pose_UpperBodyBlend)을 유지!
    const bool bShouldForceFullBody = Row->Combat.bForceFullBody && !Row->Buff.bHasBuff;

    if (ACharacter* Char = Cast<ACharacter>(ActorInfo->AvatarActor.Get()))
    {
        if (ANonCharacterBase* Non = Cast<ANonCharacterBase>(Char))
        {
            if (bShouldForceFullBody)
            {
                Non->SetForceFullBody(true);
                bHasRequestedFullBody = true;
                Non->StartAttackAlignToCamera();
            }
            else
            {
                // 버프 및 상체 전용 스킬: 풀바디를 요청하지 않고 상체 블렌드(Pose_UpperBodyBlend) 유지!
                // ※ 상체/버프 스킬은 과거 각도 고정 정렬(StartAttackAlignToCamera)을 호출하지 않고 마우스(카메라)를 실시간 자유 추종합니다.
                bHasRequestedFullBody = false;
            }
        }
    }

    // 🔥 [New] 분노 상태(State.Rage) 전용 스킬 체크!
    if (Row->Combo.bRequiresRageState)
    {
        static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
        UAbilitySystemComponent* CurrentASC = GetAbilitySystemComponentFromActorInfo();
        if (!CurrentASC || !CurrentASC->HasMatchingGameplayTag(RageStateTag))
        {
            UE_LOG(LogTemp, Verbose, TEXT("[GA_SkillBase] Skill '%s' blocked: State.Rage required"), *SkillId.ToString());
            EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
            return;
        }
    }

    const int32 Level = SkillMgr->GetSkillLevel(SkillId);
    // 데미지 계수 계산 (DataAsset 기반)
    CurrentSkillLevel = FMath::Max(1, Level);
    CurrentDamageScale = 1.f;
    float CurrentStunDuration = 0.f;

    if (Row->Combat.LevelScalars.IsValidIndex(CurrentSkillLevel - 1))
    {
        CurrentDamageScale = Row->Combat.LevelScalars[CurrentSkillLevel - 1];
    }

    // 반격(Def_P_Counter): 패링 뒤 다음 공격 스킬 피해 증가 (서버)
    if (OwnerActor->HasAuthority() && Row->Combat.Montage && !Row->Buff.bHasBuff)
    {
        if (ANonCharacterBase* CounterChar = Cast<ANonCharacterBase>(ActorInfo->AvatarActor.Get()))
        {
            CurrentDamageScale *= CounterChar->ConsumeCounterMultiplier();
        }
    }

    // [New] 레벨별 스턴 시간 데이터가 있다면 가져오기
    if (Row->StatusEffect.StunDurations.IsValidIndex(CurrentSkillLevel - 1))
    {
        CurrentStunDuration = Row->StatusEffect.StunDurations[CurrentSkillLevel - 1];
    }

    // [New] 레벨별 상태이상 지속시간 데이터가 있다면 가져오기
    float CurrentStatusEffectDuration = 0.f;
    if (Row->StatusEffect.StatusEffectDurations.IsValidIndex(CurrentSkillLevel - 1))
    {
        CurrentStatusEffectDuration = Row->StatusEffect.StatusEffectDurations[CurrentSkillLevel - 1];
    }

    // [New] 레벨별 상태이상 발동 확률 데이터가 있다면 가져오기
    float CurrentStatusEffectChance = 0.f;
    if (Row->StatusEffect.StatusEffectChances.IsValidIndex(CurrentSkillLevel - 1))
    {
        CurrentStatusEffectChance = Row->StatusEffect.StatusEffectChances[CurrentSkillLevel - 1];
    }

    // [New] 레벨별 상태이상 수치/계수 데이터가 있다면 가져오기
    float CurrentStatusEffectValue = 0.f;
    if (Row->StatusEffect.StatusEffectValues.IsValidIndex(CurrentSkillLevel - 1))
    {
        CurrentStatusEffectValue = Row->StatusEffect.StatusEffectValues[CurrentSkillLevel - 1];
    }

    // 여기서 캐릭터에 계수 및 레벨 전달
    if (AActor* Avatar = ActorInfo->AvatarActor.Get())
    {
        if (ANonCharacterBase* NonChar = Cast<ANonCharacterBase>(Avatar))
        {
            NonChar->SetLastSkillDamageScale(CurrentDamageScale);
            NonChar->SetLastSkillGroggy(Row->Combat.GroggyAmount); // 보스 그로기 누적량 (타격 1회당)
            NonChar->SetLastSkillThreat(Row->Combat.ThreatMultiplier); // 어그로 배율
            {
                const FSkillStatusEffectInfo& Status = Row->StatusEffect;
                const bool bAttackDown = Status.bHasAttackDown && Status.AttackDownRatios.IsValidIndex(CurrentSkillLevel - 1);
                NonChar->SetLastSkillAttackDown(
                    bAttackDown ? Status.AttackDownRatios[CurrentSkillLevel - 1] : 0.f,
                    Status.AttackDownDurations.IsValidIndex(CurrentSkillLevel - 1) ? Status.AttackDownDurations[CurrentSkillLevel - 1] : 5.f);
            }
            NonChar->SetLastSkillLevel(CurrentSkillLevel); // [New] 레벨 저장
            NonChar->SetLastSkillStunDuration(CurrentStunDuration); // [New] 스턴 시간 저장
            NonChar->SetLastSkillStatusEffectDuration(CurrentStatusEffectDuration); // [New] 상태이상 시간 저장
            NonChar->SetLastSkillStatusEffectChance(CurrentStatusEffectChance); // [New] 상태이상 확률 저장
            NonChar->SetLastSkillStatusEffectValue(CurrentStatusEffectValue); // [New] 상태이상 수치 저장
            NonChar->SetLastSkillSpawnClass(Row->Casting.ProjectileClass); // [New] 스폰 클래스 캐시
        }
    }
    
    // === 1) 자원 소모량 계산 및 체크 ===
    const float CostVal = SkillMgr->GetSkillCost(*Row, Level);

    if (CostVal > 0.f)
    {
        FGameplayAttribute CostAttr;
        if (Row->Cost.CostType == ESkillCostType::SP)
            CostAttr = UNonAttributeSet::GetSPAttribute();
        else if (Row->Cost.CostType == ESkillCostType::MP)
            CostAttr = UNonAttributeSet::GetMPAttribute();
        else if (Row->Cost.CostType == ESkillCostType::HP)
            CostAttr = UNonAttributeSet::GetHPAttribute();

        if (CostAttr.IsValid())
        {
            const float CurrentVal = ASC->GetNumericAttribute(CostAttr);
            const bool bIsHPCost = (Row->Cost.CostType == ESkillCostType::HP);

            // 자원 부족 → 스킬 실패 (설계서 3.1: 체력 소모 스킬은 HP 1 미만으로 내리지 않음)
            if (CurrentVal < CostVal || (bIsHPCost && CurrentVal <= 1.0f))
            {
                EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
                return;
            }

            // 서버에서만 비용 GameplayEffect 적용 (HP 소모는 1 미만으로 안 내림)
            SkillMgr->ApplySkillCost(*Row, Level);
        }
    }

    //  여기서 CommitAbility() 호출해서 쿨타임 GE 사용 가능
    if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
        return;
    }

    // 발동 확정: 연계 정리, 다음 연계 대기, 쿨타임 시작 (서버·본인 양쪽)
    SkillMgr->OnSkillActivated(SkillId);

    CachedRow = Row;

    // [New] 캐스팅/시전 시작 시점에 크로스헤어가 가리키는 조준점(타겟) 미리 계산 및 락온
    if (ANonCharacterBase* NonChar = Cast<ANonCharacterBase>(ActorInfo->AvatarActor.Get()))
    {
        APlayerController* PC = Cast<APlayerController>(NonChar->GetController());
        if (PC)
        {
            FVector CameraLoc;
            FRotator CameraRot;
            PC->GetPlayerViewPoint(CameraLoc, CameraRot);
            
            FVector Start = CameraLoc;
            FVector End = Start + (CameraRot.Vector() * 2500.f); // 사거리
            
            FHitResult HitResult;
            FCollisionQueryParams TraceParams;
            TraceParams.AddIgnoredActor(NonChar);
            
            FVector TargetLoc = End;
            AActor* TargetActor = nullptr;
            
            FCollisionShape SphereShape = FCollisionShape::MakeSphere(50.f);
            if (GetWorld()->SweepSingleByChannel(HitResult, Start, End, FQuat::Identity, ECC_Pawn, SphereShape, TraceParams))
            {
                TargetLoc = HitResult.ImpactPoint;
                TargetActor = HitResult.GetActor();
            }
            else
            {
                if (GetWorld()->LineTraceSingleByChannel(HitResult, Start, End, ECC_Visibility, TraceParams))
                {
                    TargetLoc = HitResult.ImpactPoint;
                }
            }
            
            NonChar->SetLastSkillTargetLocation(TargetLoc);
            NonChar->SetLastSkillTargetActor(TargetActor);
        }
    }



    // ── 🛡️ [New] 액티브 버프 시스템 (BuffEffect 및 BuffRadius 아군 광역 버프 적용) ──
    if (CachedRow && CachedRow->Buff.bHasBuff && CachedRow->Buff.BuffEffect && ASC)
    {
        FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
        Ctx.AddSourceObject(this);
        Ctx.AddInstigator(ActorInfo->OwnerActor.Get(), ActorInfo->AvatarActor.Get());

        FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(CachedRow->Buff.BuffEffect, CurrentSkillLevel, Ctx);
        if (SpecHandle.IsValid())
        {
            FGameplayTagContainer GrantedTags;
            SpecHandle.Data->GetAllGrantedTags(GrantedTags);

            // ⏱️ [1] 데이터 에셋(DA)의 Buff.BuffDurations에 레벨별 시간이 설정되어 있다면 최우선 적용! (예: 10초, 12초, 14초)
            float BaseDuration = 0.f;
            if (CachedRow->Buff.BuffDurations.IsValidIndex(CurrentSkillLevel - 1))
            {
                BaseDuration = CachedRow->Buff.BuffDurations[CurrentSkillLevel - 1];
            }
            else
            {
                BaseDuration = SpecHandle.Data->GetDuration();
                if (BaseDuration <= 0.f) BaseDuration = 15.0f; // 기본 fallback
            }

            // ⏱️ [2] 범용 데이터 주도 지속시간 시스템 (단, State.Rage는 기본 분노 전용이므로 액티브 버프에서는 제외)
            float ExtraDuration = 0.f;
            if (SkillMgr)
            {
                static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
                for (const FGameplayTag& Tag : GrantedTags)
                {
                    if (Tag == RageStateTag) continue;
                    ExtraDuration += SkillMgr->GetDurationBonusForTag(Tag);
                }
            }

            const float FinalBuffDuration = BaseDuration + ExtraDuration;
            if (FinalBuffDuration > 0.f)
            {
                // 🔥 bLockDuration = true 로 잠금을 걸어야 엔진이 블루프린트 기본값으로 덮어쓰지 않고 10/12/14초가 완벽하게 적용됨!
                SpecHandle.Data->SetDuration(FinalBuffDuration, /*bLockDuration=*/true);
            }

            // 1) 시전자 본인에게 버프 적용
            ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());

            // 🌟 [HUD 연동] 시전자 화면의 버프 바에 버프 아이콘 및 지속시간 실시간 표시!
            if (UInGameHUD* HUD = GetHUDFor_SkillBase(ActorInfo))
            {
                UTexture2D* BuffIcon = CachedRow->Icon.LoadSynchronous();
                HUD->AddOrUpdateBuff(SkillId, CachedRow->DisplayName, BuffIcon, FinalBuffDuration);
            }

            // 🔥 액티브 스킬(예: GE_Berserk)로 켜지는 분노 상태는 원래 분노 시간(기본 15초 + 패시브 5/10초)으로 꽉 채워 새로고침!
            static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
            if (GrantedTags.HasTag(RageStateTag))
            {
                if (SkillMgr)
                {
                    SkillMgr->ActivateRageState();
                }
            }

            // 2) 광역 반경(BuffRadius > 0) 설정 시 주변 아군/파티원(ANonCharacterBase)에게도 버프 적용
            if (CachedRow->Buff.BuffRadius > 0.f && GetWorld() && ActorInfo->AvatarActor.IsValid())
            {
                const FVector Origin = ActorInfo->AvatarActor->GetActorLocation();
                TArray<FOverlapResult> Overlaps;
                FCollisionQueryParams QParams;
                QParams.AddIgnoredActor(ActorInfo->AvatarActor.Get());

                GetWorld()->OverlapMultiByChannel(Overlaps, Origin, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(CachedRow->Buff.BuffRadius), QParams);
                for (const FOverlapResult& Overlap : Overlaps)
                {
                    if (ANonCharacterBase* AllyChar = Cast<ANonCharacterBase>(Overlap.GetActor()))
                    {
                        if (UAbilitySystemComponent* AllyASC = AllyChar->GetAbilitySystemComponent())
                        {
                            if (CachedRow->Buff.AllyBuffEffect)
                            {
                                FGameplayEffectSpecHandle AllySpec = ASC->MakeOutgoingSpec(CachedRow->Buff.AllyBuffEffect, CurrentSkillLevel, Ctx);
                                if (AllySpec.IsValid())
                                {
                                    AllySpec.Data->SetDuration(FinalBuffDuration, /*bLockDuration=*/true);
                                    AllyASC->ApplyGameplayEffectSpecToSelf(*AllySpec.Data.Get());
                                }
                            }
                            else
                            {
                                AllyASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
                            }

                            // 아군 화면 HUD에도 버프 표시
                            if (UNonUIManagerComponent* AllyUIMgr = AllyChar->FindComponentByClass<UNonUIManagerComponent>())
                            {
                                if (UInGameHUD* AllyHUD = AllyUIMgr->GetInGameHUD())
                                {
                                    AllyHUD->AddOrUpdateBuff(SkillId, CachedRow->DisplayName, CachedRow->Icon.LoadSynchronous(), FinalBuffDuration);
                                }
                            }
                        }
                    }
                }
            }
        }
    }



    // ── 도발: 반경 안의 몬스터가 시전자를 노림 (서버, 설계서 6장) ──
    if (CachedRow->Taunt.bIsTaunt && OwnerActor->HasAuthority())
    {
        if (ANonCharacterBase* Taunter = Cast<ANonCharacterBase>(ActorInfo->AvatarActor.Get()))
        {
            const float Duration = CachedRow->Taunt.Durations.IsValidIndex(CurrentSkillLevel - 1)
                ? CachedRow->Taunt.Durations[CurrentSkillLevel - 1] : 5.f;
            for (TActorIterator<AEnemyCharacter> It(GetWorld()); It; ++It)
            {
                AEnemyCharacter* Enemy = *It;
                if (Enemy->IsDead()
                    || FVector::Dist2D(Enemy->GetActorLocation(), Taunter->GetActorLocation()) > CachedRow->Taunt.Radius)
                {
                    continue;
                }
                // 싸우고 있지 않은 몬스터는 벽 너머면 제외 (다른 방의 무리까지 끌어오지 않게)
                if (!Enemy->GetAggroTarget())
                {
                    if (IsWallBetween(Taunter, Enemy))
                    {
                        continue;
                    }
                }
                Enemy->OnTaunted(Taunter, Duration);
            }
        }
    }

    OnSkillCommitted();

    if (CachedRow->Casting.CastTime > 0.f && CachedRow->Casting.CastingMontage)
    {
        StartCastingPhase();
    }
    else
    {
        PlayShootMontage();
    }
}

void UGA_SkillBase::EndAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    bool bReplicateEndAbility,
    bool bWasCancelled)
{
    ClearCastingState();

    // 내가 풀바디를 요청했던 경우에만 안전하게 해제
    if (bHasRequestedFullBody)
    {
        if (ActorInfo && ActorInfo->AvatarActor.IsValid())
        {
            if (ANonCharacterBase* Non = Cast<ANonCharacterBase>(ActorInfo->AvatarActor.Get()))
            {
                Non->SetForceFullBody(false);
            }
        }
        bHasRequestedFullBody = false;
    }

    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UGA_SkillBase::OnMontageFinished()
{
    if (IsActive())
    {
        EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
    }
}

void UGA_SkillBase::OnMontageCancelled()
{
    if (IsActive())
    {
        EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
    }
}

void UGA_SkillBase::PlayShootMontage()
{
    if (!CachedRow || !CurrentActorInfo || !CurrentActorInfo->AvatarActor.IsValid())
    {
        EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
        return;
    }

    if (CachedRow->Combat.Montage)
    {
        UAbilityTask_PlayMontageAndWait* Task =
            UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
                this,
                NAME_None,
                CachedRow->Combat.Montage,
                1.f
            );

        if (Task)
        {
            Task->OnCompleted.AddDynamic(this, &UGA_SkillBase::OnMontageFinished);
            Task->OnBlendOut.AddDynamic(this, &UGA_SkillBase::OnMontageFinished);
            Task->OnCancelled.AddDynamic(this, &UGA_SkillBase::OnMontageCancelled);
            Task->OnInterrupted.AddDynamic(this, &UGA_SkillBase::OnMontageCancelled);

            Task->ReadyForActivation();
            return;
        }
    }

    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
}

void UGA_SkillBase::StartCastingPhase()
{
    RegisterHitCancelListener();

    const float CastTime = CachedRow ? CachedRow->Casting.CastTime : 2.f;
    UAnimMontage* CastMontage = CachedRow ? CachedRow->Casting.CastingMontage.Get() : nullptr;
    const bool bCanMoveWhileCasting = CachedRow && CachedRow->Casting.bCanMoveWhileCasting;

    // 설계서 4장: Combat.Casting 및 bCanMoveWhileCasting에 따른 Movement.CastWalk / Movement.Root 분기
    if (CurrentActorInfo)
    {
        if (UAbilitySystemComponent* ASC = CurrentActorInfo->AbilitySystemComponent.Get())
        {
            static const FGameplayTag Tag_Casting = NonTags::Combat_Casting.GetTag();
            static const FGameplayTag Tag_CastWalk = NonTags::Movement_CastWalk.GetTag();
            static const FGameplayTag Tag_Root = NonTags::Movement_Root.GetTag();

            if (Tag_Casting.IsValid()) ASC->AddLooseGameplayTag(Tag_Casting);
            if (bCanMoveWhileCasting)
            {
                if (Tag_CastWalk.IsValid()) ASC->AddLooseGameplayTag(Tag_CastWalk);
            }
            else
            {
                if (Tag_Root.IsValid()) ASC->AddLooseGameplayTag(Tag_Root);
            }
        }

        if (bCanMoveWhileCasting && CurrentActorInfo->AvatarActor.IsValid())
        {
            if (ACharacter* Char = Cast<ACharacter>(CurrentActorInfo->AvatarActor.Get()))
            {
                if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
                {
                    if (!bAppliedCastWalkSpeed)
                    {
                        SavedBeforeCastWalkSpeed = Move->MaxWalkSpeed;
                        const float Scale = FMath::Clamp(CachedRow->Casting.CastWalkSpeedScale, 0.1f, 1.0f);
                        Move->MaxWalkSpeed = SavedBeforeCastWalkSpeed * Scale;
                        bAppliedCastWalkSpeed = true;
                    }
                }
            }
        }
    }

    if (CastMontage)
    {
        CastingTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
            this, FName("CastingMontageTask"), CastMontage, 1.f);
        if (CastingTask)
            CastingTask->ReadyForActivation();
    }

    GetWorld()->GetTimerManager().SetTimer(
        CastingTickHandle, this, &UGA_SkillBase::CastingTick, 0.05f, true);

    if (UInGameHUD* HUD = GetHUDFor_SkillBase(CurrentActorInfo))
    {
        HUD->StartCasting(CastTime);
    }

    if (CastTime <= 0.f)
        OnCastingTimerExpired();
    else
        GetWorld()->GetTimerManager().SetTimer(
            CastTimerHandle, this, &UGA_SkillBase::OnCastingTimerExpired,
            CastTime, false);
}

void UGA_SkillBase::ClearCastingState()
{
    if (!CurrentActorInfo)
        return;

    if (UAbilitySystemComponent* ASC = CurrentActorInfo->AbilitySystemComponent.Get())
    {
        static const FGameplayTag Tag_Casting = NonTags::Combat_Casting.GetTag();
        static const FGameplayTag Tag_CastWalk = NonTags::Movement_CastWalk.GetTag();
        static const FGameplayTag Tag_Root = NonTags::Movement_Root.GetTag();

        if (Tag_Casting.IsValid()) ASC->RemoveLooseGameplayTag(Tag_Casting);
        if (Tag_CastWalk.IsValid()) ASC->RemoveLooseGameplayTag(Tag_CastWalk);
        if (Tag_Root.IsValid()) ASC->RemoveLooseGameplayTag(Tag_Root);
    }

    if (bAppliedCastWalkSpeed && CurrentActorInfo->AvatarActor.IsValid())
    {
        if (ACharacter* Char = Cast<ACharacter>(CurrentActorInfo->AvatarActor.Get()))
        {
            if (UCharacterMovementComponent* Move = Char->GetCharacterMovement())
            {
                Move->MaxWalkSpeed = (SavedBeforeCastWalkSpeed > 0.f) ? SavedBeforeCastWalkSpeed : 600.f;
            }
        }
        bAppliedCastWalkSpeed = false;
    }
}

void UGA_SkillBase::OnCastingTimerExpired()
{
    GetWorld()->GetTimerManager().ClearTimer(CastingTickHandle);
    UnregisterHitCancelListener();
    ClearCastingState();

    if (UInGameHUD* HUD = GetHUDFor_SkillBase(CurrentActorInfo))
    {
        HUD->StopCasting();
    }

    // 캐스팅 태스크가 돌고 있다면 안전하게 종료시킵니다.
    if (CastingTask)
    {
        CastingTask->EndTask();
        CastingTask = nullptr;
    }

    PlayShootMontage();
}

void UGA_SkillBase::CastingTick()
{
    // 설계서 4장: 이동 가능형 캐스팅(bCanMoveWhileCasting)이면 이동해도 캐스팅을 취소하지 않음
    if (CachedRow && CachedRow->Casting.bCanMoveWhileCasting)
        return;

    if (!CurrentActorInfo || !CurrentActorInfo->AvatarActor.IsValid())
        return;
    APawn* Pawn = Cast<APawn>(CurrentActorInfo->AvatarActor.Get());
    if (Pawn && Pawn->GetVelocity().SizeSquared2D() > 100.f * 100.f)
        OnCancelCasting();
}

void UGA_SkillBase::RegisterHitCancelListener()
{
    UAbilitySystemComponent* ASC =
        CurrentActorInfo ? CurrentActorInfo->AbilitySystemComponent.Get() : nullptr;
    if (!ASC)
        return;
    const FGameplayTag Tag = NonTags::State_HitReacting.GetTag();
    HitTagEventHandle =
        ASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved)
            .AddUObject(this, &UGA_SkillBase::OnHitTagChanged);
}

void UGA_SkillBase::UnregisterHitCancelListener()
{
    UAbilitySystemComponent* ASC =
        CurrentActorInfo ? CurrentActorInfo->AbilitySystemComponent.Get() : nullptr;
    if (!ASC)
        return;
    const FGameplayTag Tag = NonTags::State_HitReacting.GetTag();
    ASC->UnregisterGameplayTagEvent(HitTagEventHandle, Tag, EGameplayTagEventType::NewOrRemoved);
}

void UGA_SkillBase::OnHitTagChanged(const FGameplayTag Tag, int32 NewCount)
{
    if (NewCount > 0 && IsActive())
        OnCancelCasting();
}

bool UGA_SkillBase::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                       const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
                                       FGameplayTagContainer* OptionalRelevantTags) const
{
    if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
    {
        return false;
    }

    const AActor* OwnerActor = (ActorInfo && ActorInfo->OwnerActor.IsValid()) ? ActorInfo->OwnerActor.Get() : nullptr;
    const USkillManagerComponent* SkillMgr = OwnerActor ? OwnerActor->FindComponentByClass<USkillManagerComponent>() : nullptr;
    if (!SkillMgr)
    {
        return false;
    }

    // 이 등록(핸들)이 어떤 스킬인지 -> 서버에서도 같은 조건으로 다시 검사 (클라이언트가 조작한 요청 차단)
    const FName SkillId = SkillMgr->FindSkillIdBySpecHandle(Handle);
    if (SkillId.IsNone())
    {
        return false;
    }
    if (!SkillMgr->CheckSkillUsable(SkillId, false))
    {
        return false;
    }
    if (SkillMgr->IsBlockedByActiveSkill(SkillId, Handle))
    {
        return false;
    }
    return true;
}

void UGA_SkillBase::CancelCastingForWeaponChange()
{
    // 시전 시간 타이머가 돌고 있을 때만 = 캐스팅 중
    if (!IsActive() || !GetWorld() || !GetWorld()->GetTimerManager().IsTimerActive(CastTimerHandle))
        return;
    OnCancelCasting();
}

void UGA_SkillBase::OnCancelCasting()
{
    GetWorld()->GetTimerManager().ClearTimer(CastTimerHandle);
    GetWorld()->GetTimerManager().ClearTimer(CastingTickHandle);
    UnregisterHitCancelListener();

    if (UInGameHUD* HUD = GetHUDFor_SkillBase(CurrentActorInfo))
    {
        HUD->StopCasting();
    }

    if (CastingTask)
    {
        CastingTask->EndTask();
        CastingTask = nullptr;
    }

    if (CurrentActorInfo && CurrentActorInfo->AvatarActor.IsValid())
    {
        if (ACharacter* Char = Cast<ACharacter>(CurrentActorInfo->AvatarActor.Get()))
        {
            if (CachedRow && CachedRow->Casting.CastingMontage)
            {
                Char->StopAnimMontage(CachedRow->Casting.CastingMontage);
            }
        }
    }

    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

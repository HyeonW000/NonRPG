#include "AI/BTService_UpdateTarget.h"
#include "Core/NonGameplayTags.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Kismet/GameplayStatics.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "Character/EnemyCharacter.h"
#include "Character/BossCharacter.h"
#include "GameFramework/Pawn.h"
#include "Character/NonCharacterBase.h"
#include "Combat/CombatSlotComponent.h"
#include "Combat/NonThreatComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AbilitySystemComponent.h"
#include "Engine/Engine.h"

UBTService_UpdateTarget::UBTService_UpdateTarget()
{
    bNotifyTick = true;
    Interval = 0.20f;     // 감지 주기 (0.1~0.3 추천)
    RandomDeviation = 0.f;
    NodeName = TEXT("Update Target (C++)");

    TargetActorKey.SelectedKeyName = TEXT("TargetActor");
    DistanceKey.SelectedKeyName = TEXT("DistanceToTarget");
    AngleKey.SelectedKeyName = TEXT("TargetAngle");
}

namespace
{
    // 공격·회전·경직·그로기처럼 중간에 대상을 바꾸면 안 되는 상태
    bool IsBusyForTargetSwitch(const AEnemyCharacter* Self)
    {
        if (const ABossCharacter* Boss = Cast<ABossCharacter>(Self))
        {
            if (Boss->bIsGroggy || Boss->bIsTransitioningPhase || Boss->bIsPlayingPartBreak)
            {
                return true;
            }
        }
        const UAbilitySystemComponent* ASC = Self->GetAbilitySystemComponent();
        return ASC && (ASC->HasMatchingGameplayTag(NonTags::State_Attacking.GetTag())
            || ASC->HasMatchingGameplayTag(NonTags::State_Turn.GetTag())
            || ASC->HasMatchingGameplayTag(NonTags::State_Stunned.GetTag())
            || ASC->HasMatchingGameplayTag(NonTags::State_HitReacting.GetTag()));
    }
}

void UBTService_UpdateTarget::SwitchTarget(AEnemyCharacter* Self, UBlackboardComponent* BB, FName TargetKey,
                                           AActor* OldTarget, AActor* NewTarget) const
{
    if (OldTarget)
    {
        if (UCombatSlotComponent* SlotComp = OldTarget->FindComponentByClass<UCombatSlotComponent>())
        {
            SlotComp->ReleaseSlot(Self);
        }
    }
    BB->SetValueAsObject(TargetKey, NewTarget);
    BB->SetValueAsObject(TEXT("TargetActor"), NewTarget);
    Self->GetThreatComponent()->LastSwitchTime = Self->GetWorld()->GetTimeSeconds();
    UE_LOG(LogTemp, Verbose, TEXT("[Threat] %s: %s -> %s"), *GetNameSafe(Self), *GetNameSafe(OldTarget), *GetNameSafe(NewTarget));
}

void UBTService_UpdateTarget::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
    Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

    AAIController* AIC = OwnerComp.GetAIOwner();
    UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
    if (!AIC || !BB) return;

    AEnemyCharacter* Self = Cast<AEnemyCharacter>(AIC->GetPawn());
    if (!Self) return;

    if (Self->IsSpawnFading())
    {
        return;
    }

    UWorld* World = AIC->GetWorld();
    if (!World) return;
    const float Now = World->GetTimeSeconds();
    UNonThreatComponent* Threat = Self->GetThreatComponent();
    // 마지막으로 대상을 잡거나 바꾼 시각. 노드는 같은 BT를 쓰는 몬스터가 함께 쓰므로 몬스터 쪽에 저장
    float& LastSwitchTime = Threat->LastSwitchTime;

    // 안전한 블랙보드 키 해석 (에디터 디테일 패널에서 미선택 시에도 기본 이름으로 완벽 폴백)
    const FName ActualTargetKey = (!TargetActorKey.IsNone() && TargetActorKey.SelectedKeyName != NAME_None)
        ? TargetActorKey.SelectedKeyName
        : FName(TEXT("TargetActor"));

    AActor* Curr = Cast<AActor>(BB->GetValueAsObject(ActualTargetKey));
    if (!Curr)
    {
        Curr = Cast<AActor>(BB->GetValueAsObject(TEXT("TargetActor")));
    }

    const bool bReactiveMode =
        bRespectAggroStyle ? (Self->AggroStyle == EAggroStyle::Reactive) : false;

    // ── 1) 기존 타겟 유지/해제 검사 ───────────────────────
    if (Curr)
    {
        bool bLoseTarget = false;
        bool bResetThreat = false; // 전투가 끝난 경우 (복귀, 어그로 만료): 점수표를 지움
        FString LoseReason;
        float DistToCurr = FVector::Dist2D(Self->GetActorLocation(), Curr->GetActorLocation());

        // 0) 플레이어가 죽었는지 검사
        if (ANonCharacterBase* TargetChar = Cast<ANonCharacterBase>(Curr)) {
            if (TargetChar->IsDead()) {
                bLoseTarget = true;
                LoseReason = TEXT("플레이어 사망");
                Threat->RemovePlayer(TargetChar);
            }
        }

        // 1) 플레이어가 ExitRadius 밖으로 나감 + 최소 유지시간
        if (DistToCurr > ExitRadius && (Now - LastSwitchTime) >= MinHoldTimeOnExit)
        {
            bLoseTarget = true;
            LoseReason = FString::Printf(TEXT("이탈거리 초과(%.1f > %.1f)"), DistToCurr, ExitRadius);
        }

        // 2) Reactive 모드: 맞아서 생긴 어그로가 만료되었는지
        if (bReactiveMode)
        {
            const bool bAggroFlag = Self->IsAggroByHit();
            const float TimeSinceHit = Now - Self->GetLastAggroByHitTime();
            const bool bAggroExpired = (!bAggroFlag) || (TimeSinceHit > Self->GetAggroByHitHoldTime());

            if (bAggroExpired)
            {
                bLoseTarget = true;
                bResetThreat = true;
                LoseReason = TEXT("피격 어그로 만료");
            }
        }

        // 3) 홈 리쉬: 스폰 지점에서 너무 멀어졌는지
        if (bUseHomeLeash)
        {
            const float DistFromHome = FVector::Dist2D(Self->GetActorLocation(), Self->SpawnLocation);
            const float EffectiveHomeLeash = (Self->CombatStyle == EEnemyCombatStyle::Ranged) ? FMath::Max(HomeLeashRadius, 4500.0f) : HomeLeashRadius;
            if (DistFromHome > EffectiveHomeLeash)
            {
                bLoseTarget = true;
                bResetThreat = true;
                Self->bIsLeashingHome = true; // ★ 스폰 지점 복귀 모드 돌입!
                LoseReason = FString::Printf(TEXT("홈리쉬 초과(스폰거리 %.1f > %.1f)"), DistFromHome, EffectiveHomeLeash);
            }
        }

        // 4) 전투 무반응 타임아웃: 서로 아무 피해도 주고받지 못한 시간이 지속될 경우 (기본 8초, 원거리는 최소 20초)
        const float EffectiveTimeout = (Self->CombatStyle == EEnemyCombatStyle::Ranged) ? FMath::Max(CombatInactivityTimeout, 20.0f) : CombatInactivityTimeout;
        if (!bLoseTarget && EffectiveTimeout > 0.0f && Self->LastCombatActionTime > 0.0f)
        {
            // 플레이어가 여전히 교전 사정거리 이내에 대치 중이라면 전투 시간 자동 연장!
            const float MaxEngageDist = (Self->CombatStyle == EEnemyCombatStyle::Ranged) ? Self->RangeAttackRange : (Self->AttackRange + 150.0f);
            if (DistToCurr <= MaxEngageDist)
            {
                Self->UpdateCombatActionTime();
            }
            else
            {
                const float InactiveDuration = Now - Self->LastCombatActionTime;
                if (InactiveDuration >= EffectiveTimeout)
                {
                    bLoseTarget = true;
                    bResetThreat = true;
                    Self->bIsLeashingHome = true;
                    LoseReason = FString::Printf(TEXT("전투 무반응 타임아웃(%.1f초 동안 전투 중단)"), InactiveDuration);
                }
            }
        }

        if (bResetThreat)
        {
            Threat->ClearThreat();
        }

        // 대상이 죽거나 멀어짐: 점수가 있는 다음 사람으로 바로 넘어감
        // 아직 쫓고 있음: 다른 사람의 점수가 충분히 높거나 도발당했으면 바꿈 (공격·회전 중에는 바꾸지 않음)
        ANonCharacterBase* CurrPlayer = Cast<ANonCharacterBase>(Curr);
        AActor* NextTarget = nullptr;
        if (bLoseTarget && !bResetThreat)
        {
            NextTarget = Threat->FindNextTarget(Curr, ExitRadius);
        }
        else if (!bLoseTarget && CurrPlayer && !IsBusyForTargetSwitch(Self))
        {
            ANonCharacterBase* Wanted = Threat->EvaluateTarget(CurrPlayer, ExitRadius);
            NextTarget = (Wanted != CurrPlayer) ? Wanted : nullptr;
        }
        if (NextTarget)
        {
            SwitchTarget(Self, BB, ActualTargetKey, Curr, NextTarget);
            Curr = NextTarget;
            DistToCurr = FVector::Dist2D(Self->GetActorLocation(), Curr->GetActorLocation());
            bLoseTarget = false;
        }

        if (bLoseTarget)
        {
            // 타겟을 잃었을 때 기존 타겟의 포위 슬롯 반환
            if (Curr)
            {
                if (UCombatSlotComponent* SlotComp = Curr->FindComponentByClass<UCombatSlotComponent>())
                {
                    SlotComp->ReleaseSlot(Self);
                }
            }

            BB->ClearValue(ActualTargetKey);
            BB->ClearValue(TEXT("TargetActor"));
            BB->ClearValue(TEXT("TargetLocation"));
            BB->ClearValue(TEXT("DistanceToTarget"));
            BB->ClearValue(TEXT("Distance"));
            BB->ClearValue(TEXT("TargetAngle"));
            BB->ClearValue(TEXT("Angle"));
            Self->SetAggro(false);
            Self->SetAggroTarget(nullptr);
            if (ABossCharacter* Boss = Cast<ABossCharacter>(Self))
            {
                Boss->CurrentTargetActor = nullptr;
            }
            LastSwitchTime = Now;
            Curr = nullptr; // 신규 타겟을 즉시 찾도록 비움
        }
        else
        {
            if (ABossCharacter* Boss = Cast<ABossCharacter>(Self))
            {
                Boss->CurrentTargetActor = Curr;
            }

            // 추적 대상 복제 (블랙보드가 다른 경로로 바뀌어도 여기서 맞춰짐)
            Self->SetAggroTarget(Curr);

            // 몬스터가 이 플레이어를 타깃으로 추적 중인 동안 플레이어 교전 상태(State.InCombat) 유지
            if (ANonCharacterBase* TargetPlayer = Cast<ANonCharacterBase>(Curr))
            {
                TargetPlayer->EnterCombatState();
            }

            // 포위 슬롯 예약 및 실시간 슬롯 위치 갱신
            if (UCombatSlotComponent* SlotComp = Curr->FindComponentByClass<UCombatSlotComponent>())
            {
                SlotComp->ReserveSlot(Self);
                const FVector SlotPos = SlotComp->GetSlotLocation(Self);
                BB->SetValueAsVector(TEXT("TargetLocation"), SlotPos);
            }

            // ★ [핵심: 공격 중 / 회전 중 BT 데코레이터 강제 중단(Observer Aborts) 원천 차단]
            // BT_Boss의 Sequence_TurnInPlace(TargetAngle > 30)나 Sequence_BackAttack에 Observer Aborts(Lower Priority)가 켜져 있을 때,
            // 보스가 공격 모션을 재생하는 도중 블랙보드의 TargetAngle이 바뀌면 BT가 공격 태스크(AbortTask)를 강제로 끊고 회전으로 넘어가버립니다!
            // 따라서 State.Attacking 또는 State.Turn 태그가 유지되는 동안에는 블랙보드 각도/거리 갱신을 잠그고,
            // 공격이나 회전 몽타주가 끝나는 즉시(OnBossMontageEnded / OnTaskFinished) 최신 각도를 갱신하도록 보호합니다.
            bool bIsBusyWithAttackOrTurn = false;
            if (UAbilitySystemComponent* ASC = Self->GetAbilitySystemComponent())
            {
                static const FGameplayTag AttackingTag = NonTags::State_Attacking.GetTag();
                static const FGameplayTag TurnTag = NonTags::State_Turn.GetTag();
                if ((AttackingTag.IsValid() && ASC->HasMatchingGameplayTag(AttackingTag)) ||
                    (TurnTag.IsValid() && ASC->HasMatchingGameplayTag(TurnTag)))
                {
                    bIsBusyWithAttackOrTurn = true;
                }
            }

            if (!bIsBusyWithAttackOrTurn)
            {
                // 실시간 거리/각도 기록
                if (!DistanceKey.IsNone())
                {
                    BB->SetValueAsFloat(DistanceKey.SelectedKeyName, DistToCurr);
                }
                if (!AngleKey.IsNone())
                {
                    float AbsAngle = FMath::Abs(Self->GetAngleToTarget(Curr));
                    BB->SetValueAsFloat(AngleKey.SelectedKeyName, AbsAngle);
                }

                // 일반적인 블랙보드 키 이름들에 자동 동기화 (블랙보드 데코레이터가 항상 올바른 값을 읽도록 보장)
                BB->SetValueAsFloat(TEXT("DistanceToTarget"), DistToCurr);
                BB->SetValueAsFloat(TEXT("Distance"), DistToCurr);
                const float AbsAngle = FMath::Abs(Self->GetAngleToTarget(Curr));
                BB->SetValueAsFloat(TEXT("TargetAngle"), AbsAngle);
                BB->SetValueAsFloat(TEXT("Angle"), AbsAngle);
            }

            // 타겟을 정상 유지하고 있으면 달리기 속도 유지 후 종료
            if (UCharacterMovementComponent* MoveComp = Self->GetCharacterMovement())
            {
                MoveComp->MaxWalkSpeed = (Self->CombatRunSpeed > 0.0f) ? Self->CombatRunSpeed : CombatRunSpeed;
            }
            return;
        }
    }

    // ── 2) 멀티플레이 신규 타겟 획득 (가장 가까운 살아있는 플레이어 탐색) ─────────
    if (!Curr && (Now - LastSwitchTime) >= MinHoldTimeOnEnter)
    {
        // ★ [핵심: MMORPG형 2단계 스캔 복귀 파이프라인]
        // 1단계: 스폰 위치 기준 1300cm 이내 진입 시 ➔ 1차 스캔 (뒤따라온 플레이어가 있으면 복귀 즉시 취소 후 유턴)
        // 2단계: 스폰 위치 도착 완료(150cm 이내) 시 ➔ 2차 스캔 (가만히 서 있는 플레이어 확실한 즉시 감지)
        if (Self->bIsLeashingHome)
        {
            const float DistFromHome = FVector::Dist2D(Self->GetActorLocation(), Self->SpawnLocation);
            const float EffectiveHomeLeash = (Self->CombatStyle == EEnemyCombatStyle::Ranged) ? FMath::Max(HomeLeashRadius, 4500.0f) : HomeLeashRadius;
            const float SafeReleaseRadius = FMath::Min(HomeLeashReleaseRadius, EffectiveHomeLeash - 600.0f);

            const bool bReachedHomeZone = (DistFromHome <= SafeReleaseRadius); // 홈 세이프 구역 진입
            const bool bFullyArrivedHome = (DistFromHome <= 200.0f);           // 스폰 완전 도착
            const bool bHitByPlayer = Self->IsAggroByHit();

            // ★ [핵심 버그 수정] 홈리쉬 경계선 무한 진동 루프 원천 차단:
            // 스폰 거리 초과(DistFromHome >= EffectiveHomeLeash) 상태에서는 단순 근접(bPlayerNearby)만으로 복귀를 취소할 수 없음!
            // 최소한 스폰 반경 안쪽(DistFromHome < EffectiveHomeLeash - 500cm)으로 되돌아온 상태에서만 근접 재감지 허용!
            bool bPlayerNearby = false;
            const bool bInsideLeashBuffer = (DistFromHome < (EffectiveHomeLeash - 500.0f));

            // 영역 안으로 돌아온 뒤에는 도발에도 반응 (영역 밖에서 반응하면 바로 다시 돌아가서 왔다 갔다 함)
            if (bInsideLeashBuffer && Threat->GetActiveTaunter(ExitRadius))
            {
                bPlayerNearby = true;
            }

            if (bInsideLeashBuffer)
            {
                for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
                {
                    if (APlayerController* PC = It->Get())
                    {
                        if (APawn* TargetPawn = PC->GetPawn())
                        {
                            if (ANonCharacterBase* PlayerChar = Cast<ANonCharacterBase>(TargetPawn))
                            {
                                if (!PlayerChar->IsDead())
                                {
                                    float PDist = FVector::Dist2D(Self->GetActorLocation(), PlayerChar->GetActorLocation());
                                    if (PDist <= 650.0f)
                                    {
                                        bPlayerNearby = true;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }

            if (bReachedHomeZone || bFullyArrivedHome || bHitByPlayer || bPlayerNearby)
            {
                Self->bIsLeashingHome = false;
            }
            else
            {
                // 아직 홈 구역 밖이고 주변에 플레이어가 없으면 스폰 위치로 복귀 이동 유지
                // (보스는 순찰 분기가 없어서 여기서 이동 명령을 내리지 않으면 그 자리에 멈춰 있게 됨)
                if (AIC->GetMoveStatus() != EPathFollowingStatus::Moving)
                {
                    AIC->ClearFocus(EAIFocusPriority::Gameplay);
                    if (UCharacterMovementComponent* MoveComp = Self->GetCharacterMovement())
                    {
                        MoveComp->bOrientRotationToMovement = true;
                    }
                    AIC->MoveToLocation(Self->SpawnLocation, 100.f, false);
                }
                return;
            }
        }

        AActor* BestTarget = nullptr;
        float BestDist = EnterRadius;

        // 접속한 모든 플레이어 컨트롤러를 순회하여 가장 가까운 플레이어를 탐색!
        for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
        {
            if (APlayerController* PC = It->Get())
            {
                if (APawn* TargetPawn = PC->GetPawn())
                {
                    if (ANonCharacterBase* PlayerChar = Cast<ANonCharacterBase>(TargetPawn))
                    {
                        if (!PlayerChar->IsDead())
                        {
                            const float Dist = FVector::Dist2D(Self->GetActorLocation(), PlayerChar->GetActorLocation());
                            if (Dist < BestDist)
                            {
                                BestDist = Dist;
                                BestTarget = PlayerChar;
                            }
                        }
                    }
                }
            }
        }

        // 점수가 남아 있는 사람이 있으면 가까운 사람보다 먼저
        if (ANonCharacterBase* ThreatTarget = Threat->FindNextTarget(nullptr, ExitRadius))
        {
            BestTarget = ThreatTarget;
            BestDist = FVector::Dist2D(Self->GetActorLocation(), ThreatTarget->GetActorLocation());
        }

        if (BestTarget)
        {
            bool bCanAggro = true;

            if (bReactiveMode)
            {
                const bool bAggroFlag = Self->IsAggroByHit();
                const float TimeSinceHit = Now - Self->GetLastAggroByHitTime();
                const bool bWithinHold = (TimeSinceHit <= Self->GetAggroByHitHoldTime());
                bCanAggro = (bAggroFlag && bWithinHold);
            }

            if (bCanAggro)
            {
                // ★ [순서 제어] 선공(Preemptive) 일반 몬스터이고 아직 어그로가 끌리지 않은 상태라면 0.8초 경계 반응 수행
                // (단, 보스는 패트롤 루프 간섭 없이 처음 서 있던 방향 그대로에서 즉시 플레이어를 향해 턴/전투를 시작하도록 경계 딜레이 생략!)
                const bool bTaunted = Threat->GetActiveTaunter(ExitRadius) != nullptr; // 도발당했으면 경계 없이 바로
                if (!Self->IsBoss() && Self->AggroStyle == EAggroStyle::Preemptive && !Self->IsAggro() && !bTaunted)
                {
                    const bool bCanAlert = ((Now - Self->LastAlertTime) >= 12.0f);
                    if (bCanAlert)
                    {
                        if (!Self->bIsAlerting)
                        {
                            Self->TriggerAlertReaction(BestTarget);
                        }
                        // 반응 텀이 끝날 때까지는 비헤이비어 트리가 플레이어에게 접근(MoveTo)하지 않도록 대기
                        return;
                    }
                }

                // 경계 텀 진행 중이면 여전히 접근 대기
                if (!Self->IsBoss() && Self->bIsAlerting)
                {
                    return;
                }

                // ★ [3단계: 플레이어 접근] 반응 텀이 종료되었으므로 비로소 TargetActor를 채우고 본격 추격 돌입!
                BB->SetValueAsObject(ActualTargetKey, BestTarget);
                BB->SetValueAsObject(TEXT("TargetActor"), BestTarget);
                if (ABossCharacter* Boss = Cast<ABossCharacter>(Self))
                {
                    Boss->CurrentTargetActor = BestTarget;
                }

                // 신규 타겟 포위 슬롯 예약 및 위치 초기화
                if (UCombatSlotComponent* SlotComp = BestTarget->FindComponentByClass<UCombatSlotComponent>())
                {
                    SlotComp->ReserveSlot(Self);
                    const FVector SlotPos = SlotComp->GetSlotLocation(Self);
                    BB->SetValueAsVector(TEXT("TargetLocation"), SlotPos);
                }

                LastSwitchTime = Now;

                // 어그로 시작 플래그
                Self->SetAggro(true);
                Self->SetAggroTarget(BestTarget);

                // 사정거리 진입 시각 기록 (웜업용)
                Self->MarkEnteredAttackRange();

                if (!DistanceKey.IsNone())
                {
                    BB->SetValueAsFloat(DistanceKey.SelectedKeyName, BestDist);
                }
                if (!AngleKey.IsNone())
                {
                    float AbsAngle = FMath::Abs(Self->GetAngleToTarget(BestTarget));
                    BB->SetValueAsFloat(AngleKey.SelectedKeyName, AbsAngle);
                }

                BB->SetValueAsFloat(TEXT("DistanceToTarget"), BestDist);
                BB->SetValueAsFloat(TEXT("Distance"), BestDist);
                const float AbsAngle = FMath::Abs(Self->GetAngleToTarget(BestTarget));
                BB->SetValueAsFloat(TEXT("TargetAngle"), AbsAngle);
                BB->SetValueAsFloat(TEXT("Angle"), AbsAngle);

                if (ANonCharacterBase* PlayerChar = Cast<ANonCharacterBase>(BestTarget))
                {
                    PlayerChar->EnterCombatState();
                }
            }
        }
    }

    // ── 3) 어그로/복귀 유무에 따른 보스/몬스터 개별 이동 속도(Walk vs Run) 자동 조절 ─────────
    if (UCharacterMovementComponent* MoveComp = Self->GetCharacterMovement())
    {
        // 몬스터 개별 캐릭터 블루프린트에 지정된 속도가 있으면 최우선 반영!
        float ActualRunSpeed = (Self->CombatRunSpeed > 0.0f) ? Self->CombatRunSpeed : CombatRunSpeed;
        float ActualWalkSpeed = (Self->PatrolWalkSpeed > 0.0f) ? Self->PatrolWalkSpeed : PatrolWalkSpeed;

        AActor* FinalTarget = Cast<AActor>(BB->GetValueAsObject(ActualTargetKey));
        if (!FinalTarget)
        {
            FinalTarget = Cast<AActor>(BB->GetValueAsObject(TEXT("TargetActor")));
        }
        if (FinalTarget)
        {
            if (Self->bIsAlerting)
            {
                // 경계 텀 동안에는 플레이어를 응시하며 제자리 정지
                MoveComp->MaxWalkSpeed = 0.0f;
            }
            else
            {
                // 어그로 잡힘 ➔ 해당 몬스터 고유 달리기 속도 적용
                MoveComp->MaxWalkSpeed = ActualRunSpeed;
            }
        }
        else
        {
            // 타겟 없음: 이전에 어그로가 끌렸다가 스폰 지역으로 리셋 복귀 중이면 달리기(Run), 스폰 구역 근처나 평상시 순찰 시에는 걷기(Walk)
            float DistFromHome = FVector::Dist2D(Self->GetActorLocation(), Self->SpawnLocation);
            if (Self->IsAggro() && DistFromHome > 300.0f)
            {
                MoveComp->MaxWalkSpeed = ActualRunSpeed; // 리셋 빠른 복귀
            }
            else
            {
                MoveComp->MaxWalkSpeed = ActualWalkSpeed; // 평상시 순찰 걷기 (Patrol)
            }
        }
    }
}


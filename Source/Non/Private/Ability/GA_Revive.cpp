#include "Ability/GA_Revive.h"
#include "Core/NonGameplayTags.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Character.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Character/NonCharacterBase.h"

UGA_Revive::UGA_Revive()
{
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
    ReplicationPolicy = EGameplayAbilityReplicationPolicy::ReplicateYes;
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}

void UGA_Revive::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
    if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }

    ACharacter* Char = Cast<ACharacter>(ActorInfo->AvatarActor.Get());
    if (!Char)
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }

    // 1.0f 면 제자리 부활, 그 외(0.0f)면 근처 부활
    const bool bInPlace = (TriggerEventData && TriggerEventData->EventMagnitude > 0.5f);
    UAnimMontage* SelectedMontage = bInPlace ? InPlaceReviveMontage : NearReviveMontage;

    // ✨ [Fix] 무기 스탠스별 부활 몽타주(StanceReviveMontages) 우선 탐색 후 없으면 기본 ReviveMontage 사용!
    if (ANonCharacterBase* NonChar = Cast<ANonCharacterBase>(Char))
    {
        if (UAnimMontage* StanceMontage = NonChar->GetReviveMontage())
        {
            SelectedMontage = StanceMontage;
        }
    }

    if (SelectedMontage)
    {
        UAbilityTask_PlayMontageAndWait* Task = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
            this,
            NAME_None,
            SelectedMontage,
            1.0f,
            NAME_None,
            false,
            1.0f
        );

        if (Task)
        {
            Task->OnBlendOut.AddDynamic(this, &UGA_Revive::OnMontageEnded);
            Task->OnCompleted.AddDynamic(this, &UGA_Revive::OnMontageEnded);
            Task->OnInterrupted.AddDynamic(this, &UGA_Revive::OnMontageEnded);
            Task->OnCancelled.AddDynamic(this, &UGA_Revive::OnMontageEnded);
            Task->ReadyForActivation();
        }
    }
    else
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
    }
}

void UGA_Revive::OnMontageEnded()
{
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UGA_Revive::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
    // [New] 몽타주 종료 후(부활 연출 끝난 후) 3초 동안 무적 유지 후 해제
    if (UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get())
    {
        if (ASC->HasMatchingGameplayTag(NonTags::State_Invincible.GetTag()))
        {
            FTimerHandle TimerHandle;
            if (UWorld* World = GetWorld())
            {
                // 타이머는 맵이 바뀌어도 남으므로 ASC가 사라지면 실행되지 않게 WeakLambda로
                World->GetTimerManager().SetTimer(TimerHandle, FTimerDelegate::CreateWeakLambda(ASC, [ASC]()
                {
                    ASC->RemoveLooseGameplayTag(NonTags::State_Invincible.GetTag());
                }), 3.0f, false);
            }
        }
    }

    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

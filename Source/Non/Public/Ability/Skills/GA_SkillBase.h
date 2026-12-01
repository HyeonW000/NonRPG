// GA_SkillBase.h

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_SkillBase.generated.h"

UCLASS()
class NON_API UGA_SkillBase : public UGameplayAbility
{
    GENERATED_BODY()

public:
    UGA_SkillBase();

    // BP에서 가져다 쓸 수 있게 Getter
    UFUNCTION(BlueprintPure, Category = "Skill")
    float GetCurrentDamageScale() const { return CurrentDamageScale; }

    UFUNCTION(BlueprintPure, Category = "Skill")
    int32 GetCurrentSkillLevel() const { return CurrentSkillLevel; }

    // 설계서: 주무기·보조무기(방패) 슬롯이 바뀌면 진행 중인 캐스팅을 즉시 취소 (이미 발동된 스킬은 유지)
    virtual void CancelCastingForWeaponChange();

    // 서버 검증 포함: 이 등록(핸들)의 스킬이 지금 쓸 수 있는지 (습득, 쿨타임, 연계, 분노, 자원, 중복 시전)
    virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                    const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
                                    FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

protected:
    // 스킬 실행
    virtual void ActivateAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        const FGameplayEventData* TriggerEventData) override;

    // 스킬 종료(몽타주 끝/취소 포함)
    virtual void EndAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        bool bReplicateEndAbility,
        bool bWasCancelled) override;

    /** 비용·쿨타임이 확정된 직후, 몽타주 재생 전 (서버와 본인 화면 양쪽). 스킬마다 다른 효과를 여기에 */
    virtual void OnSkillCommitted() {}

    /** 몽타주 정상 종료 델리게이트 */
    UFUNCTION()
    void OnMontageFinished();

    /** 몽타주 취소/인터럽트 델리게이트 */
    UFUNCTION()
    void OnMontageCancelled();

    // 현재 실행 중인 스킬의 레벨/계수 캐시
    UPROPERTY()
    int32 CurrentSkillLevel = 1;

    UPROPERTY()
    float CurrentDamageScale = 1.f;

    // === [New] 캐스팅 시전 시스템 ===
    UPROPERTY()
    TObjectPtr<class UAbilityTask_PlayMontageAndWait> CastingTask;

    FTimerHandle CastTimerHandle;
    FTimerHandle CastingTickHandle;
    FDelegateHandle HitTagEventHandle;
    const struct FSkillRow* CachedRow = nullptr;

    void StartCastingPhase();
    void OnCastingTimerExpired();
    void CastingTick();
    void ClearCastingState();
    void RegisterHitCancelListener();
    void UnregisterHitCancelListener();
    void OnHitTagChanged(const struct FGameplayTag Tag, int32 NewCount);
    void PlayShootMontage();
    void OnCancelCasting();

    /** 내가 풀바디를 요청했었는지 여부 */
    bool bHasRequestedFullBody = false;

    /** 캐스팅 중 이동속도 감소 적용 여부 및 원래 속도 */
    bool bAppliedCastWalkSpeed = false;
    float SavedBeforeCastWalkSpeed = 0.f;
};

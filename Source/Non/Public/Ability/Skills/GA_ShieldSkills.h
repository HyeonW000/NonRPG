#pragma once

#include "CoreMinimal.h"
#include "Ability/Skills/GA_SkillBase.h"
#include "GA_ShieldSkills.generated.h"

class ANonCharacterBase;

/** 검방패 스킬 공통 (GA_Defender_Skill 블루프린트와 같은 태그 조건) */
UCLASS(Abstract)
class NON_API UGA_ShieldSkill : public UGA_SkillBase
{
    GENERATED_BODY()

public:
    UGA_ShieldSkill();
};

/**
 * 가로채기 (Def_A_Intercept): 가장 가까운 아군에게 달려가 그 피해의 일부를 대신 받고, 그 아군을 노리던 적을 도발한다.
 * 데이터: Combat.LevelScalars = 대신 받는 비율, Buff.BuffDurations = 시간
 */
UCLASS()
class NON_API UGA_Intercept : public UGA_ShieldSkill
{
    GENERATED_BODY()

public:
    virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                    const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
                                    FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

protected:
    virtual void OnSkillCommitted() override;

    /** 가로챌 수 있는 거리 (cm) */
    UPROPERTY(EditDefaultsOnly, Category = "Intercept")
    float Range = 1200.f;

    /** 달려가는 시간 (초) */
    UPROPERTY(EditDefaultsOnly, Category = "Intercept")
    float DashTime = 0.25f;

private:
    ANonCharacterBase* FindAlly(const AActor* Caster) const;
};

/**
 * 방패 장벽 전개 (Def_CB_ShieldBastion, 긴급 회피기): 넘어지거나 경직 중에도 사용. 즉시 일어나 주변을 밀쳐 내고,
 * 버프 시간 동안 앞에서 오는 공격을 모두 막는다 (Buff.BuffEffect = GE_Bastion).
 */
UCLASS()
class NON_API UGA_ShieldBastion : public UGA_ShieldSkill
{
    GENERATED_BODY()

public:
    UGA_ShieldBastion();

protected:
    virtual void OnSkillCommitted() override;

    /** 밀쳐 내는 반경 (cm) */
    UPROPERTY(EditDefaultsOnly, Category = "Bastion")
    float KnockbackRadius = 400.f;

    /** 시전 순간 무적 (초) */
    UPROPERTY(EditDefaultsOnly, Category = "Bastion")
    float InvincibleTime = 0.5f;
};

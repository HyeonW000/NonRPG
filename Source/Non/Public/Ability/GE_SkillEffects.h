#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GE_SkillEffects.generated.h"

/**
 * 스킬 쿨타임/비용 공용 GameplayEffect (C++ 정의, 에셋 없음)
 * - 쿨타임: 지속 시간은 SetByCaller(SkillCooldown)로 매번 전달, 스킬별 쿨타임 태그는 Spec의 DynamicGrantedTags로 부여
 * - 비용: 차감량은 SetByCaller(SkillCost)로 매번 전달 (음수로 넣음)
 */
namespace NonSkillEffects
{
    // SetByCaller 이름 (태그가 아니라 이름을 써서 태그 등록 순서와 무관하게 동작)
    inline const FName CooldownDataName(TEXT("SkillCooldown"));
    inline const FName CostDataName(TEXT("SkillCost"));
}

/** 스킬 쿨타임 (HasDuration, 시간 = SetByCaller SkillCooldown) */
UCLASS()
class NON_API UGE_SkillCooldown : public UGameplayEffect
{
    GENERATED_BODY()

public:
    UGE_SkillCooldown();
};

/** 스킬 비용 공통 (Instant, 대상 속성 += SetByCaller SkillCost) */
UCLASS(Abstract)
class NON_API UGE_SkillCostBase : public UGameplayEffect
{
    GENERATED_BODY()

protected:
    void InitCostModifier(const FGameplayAttribute& Attribute);
};

/** SP 소모 */
UCLASS()
class NON_API UGE_SkillCost_SP : public UGE_SkillCostBase
{
    GENERATED_BODY()

public:
    UGE_SkillCost_SP();
};

/** MP 소모 */
UCLASS()
class NON_API UGE_SkillCost_MP : public UGE_SkillCostBase
{
    GENERATED_BODY()

public:
    UGE_SkillCost_MP();
};

/** 아이템 세트 효과 (Infinite, 능력치마다 SetByCaller NonItemSet::GetDataName).
 *  기본 능력치를 직접 고치지 않으므로 레벨업이 Max 수치를 다시 정해도 보너스가 유지된다 */
UCLASS()
class NON_API UGE_ItemSetBonus : public UGameplayEffect
{
    GENERATED_BODY()

public:
    UGE_ItemSetBonus();
};

/** 패시브: 최대 체력 배율 (Infinite, SetByCaller Data.SkillValue = 1.02면 +2%). 방패 숙련 등 */
UCLASS()
class NON_API UGE_Passive_MaxHP : public UGameplayEffect
{
    GENERATED_BODY()

public:
    UGE_Passive_MaxHP();
};

/** 태그 하나만 붙이는 시간제 버프 공통 (시간은 스킬 데이터의 BuffDurations). 효과는 ANonCharacterBase::ModifyIncomingDamage 등에서 태그로 판단 */
UCLASS(Abstract)
class NON_API UGE_TagBuffBase : public UGameplayEffect
{
    GENERATED_BODY()

protected:
    void InitTagBuff(const FGameplayTag& Tag, float DefaultDuration);
};

/** 거대 수호의 방패: 등 뒤 아군이 받는 피해 감소, 제자리 고정 */
UCLASS()
class NON_API UGE_GiantShield : public UGE_TagBuffBase
{
    GENERATED_BODY()

public:
    UGE_GiantShield();
};

/** 방패 장벽 전개: 앞에서 오는 공격을 모두 막음 */
UCLASS()
class NON_API UGE_Bastion : public UGE_TagBuffBase
{
    GENERATED_BODY()

public:
    UGE_Bastion();
};

/** 불퇴 (시전자): 받는 피해 감소 */
UCLASS()
class NON_API UGE_LastStand : public UGE_TagBuffBase
{
    GENERATED_BODY()

public:
    UGE_LastStand();
};

/** 불퇴 (아군) */
UCLASS()
class NON_API UGE_LastStandAlly : public UGE_TagBuffBase
{
    GENERATED_BODY()

public:
    UGE_LastStandAlly();
};

/** 짧은 무적 (State.Invincible) */
UCLASS()
class NON_API UGE_BriefInvincible : public UGE_TagBuffBase
{
    GENERATED_BODY()

public:
    UGE_BriefInvincible();
};

/** 철벽 자세 버프 (HasDuration, 시간은 스킬 데이터의 BuffDurations). State.Buff.IronStance 태그만 붙임 — 회복은 ANonCharacterBase::ApplyDamageAt에서 */
UCLASS()
class NON_API UGE_IronStance : public UGameplayEffect
{
    GENERATED_BODY()

public:
    UGE_IronStance();
};

/** HP 소모 (HP 1 미만으로 내리지 않는 처리는 적용하는 쪽에서 차감량을 조절) */
UCLASS()
class NON_API UGE_SkillCost_HP : public UGE_SkillCostBase
{
    GENERATED_BODY()

public:
    UGE_SkillCost_HP();
};

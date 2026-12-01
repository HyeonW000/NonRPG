#include "Ability/GE_SkillEffects.h"
#include "Ability/NonAttributeSet.h"
#include "Data/ItemSetData.h"
#include "Core/NonGameplayTags.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"

UGE_SkillCooldown::UGE_SkillCooldown()
{
    DurationPolicy = EGameplayEffectDurationType::HasDuration;

    FSetByCallerFloat SetByCaller;
    SetByCaller.DataName = NonSkillEffects::CooldownDataName;
    DurationMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
}

void UGE_SkillCostBase::InitCostModifier(const FGameplayAttribute& Attribute)
{
    DurationPolicy = EGameplayEffectDurationType::Instant;

    FSetByCallerFloat SetByCaller;
    SetByCaller.DataName = NonSkillEffects::CostDataName;

    FGameplayModifierInfo Modifier;
    Modifier.Attribute = Attribute;
    Modifier.ModifierOp = EGameplayModOp::AddBase;
    Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
    Modifiers.Add(Modifier);
}

UGE_ItemSetBonus::UGE_ItemSetBonus()
{
    DurationPolicy = EGameplayEffectDurationType::Infinite;

    for (const EItemSetStat Stat : NonItemSet::AllStats())
    {
        FSetByCallerFloat SetByCaller;
        SetByCaller.DataName = NonItemSet::GetDataName(Stat);

        FGameplayModifierInfo Modifier;
        Modifier.Attribute = NonItemSet::GetAttribute(Stat);
        Modifier.ModifierOp = EGameplayModOp::AddBase;
        Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
        Modifiers.Add(Modifier);
    }
}

UGE_Passive_MaxHP::UGE_Passive_MaxHP()
{
    DurationPolicy = EGameplayEffectDurationType::Infinite;

    FSetByCallerFloat SetByCaller;
    SetByCaller.DataName = FName(TEXT("Data.SkillValue")); // FSkillPassiveInfo::SetByCallerKey 기본값

    FGameplayModifierInfo Modifier;
    Modifier.Attribute = UNonAttributeSet::GetMaxHPAttribute();
    Modifier.ModifierOp = EGameplayModOp::MultiplyAdditive;
    Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
    Modifiers.Add(Modifier);
}

void UGE_TagBuffBase::InitTagBuff(const FGameplayTag& Tag, float DefaultDuration)
{
    DurationPolicy = EGameplayEffectDurationType::HasDuration;
    DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(DefaultDuration));

    FInheritedTagContainer Tags;
    Tags.Added.AddTag(Tag);
    UTargetTagsGameplayEffectComponent* TagComponent = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("TargetTags"));
    TagComponent->SetAndApplyTargetTagChanges(Tags);
    GEComponents.Add(TagComponent);
}

UGE_GiantShield::UGE_GiantShield()
{
    InitTagBuff(NonTags::State_Buff_GiantShield.GetTag(), 4.f);
}

UGE_Bastion::UGE_Bastion()
{
    InitTagBuff(NonTags::State_Buff_Bastion.GetTag(), 3.f);
}

UGE_LastStand::UGE_LastStand()
{
    InitTagBuff(NonTags::State_Buff_LastStand.GetTag(), 8.f);
}

UGE_LastStandAlly::UGE_LastStandAlly()
{
    InitTagBuff(NonTags::State_Buff_LastStandAlly.GetTag(), 8.f);
}

UGE_BriefInvincible::UGE_BriefInvincible()
{
    InitTagBuff(NonTags::State_Invincible.GetTag(), 0.5f);
}

UGE_IronStance::UGE_IronStance()
{
    DurationPolicy = EGameplayEffectDurationType::HasDuration;
    DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(6.f));

    FInheritedTagContainer Tags;
    Tags.Added.AddTag(NonTags::State_Buff_IronStance.GetTag());
    UTargetTagsGameplayEffectComponent* TagComponent = CreateDefaultSubobject<UTargetTagsGameplayEffectComponent>(TEXT("TargetTags"));
    TagComponent->SetAndApplyTargetTagChanges(Tags);
    GEComponents.Add(TagComponent);
}

UGE_SkillCost_SP::UGE_SkillCost_SP()
{
    InitCostModifier(UNonAttributeSet::GetSPAttribute());
}

UGE_SkillCost_MP::UGE_SkillCost_MP()
{
    InitCostModifier(UNonAttributeSet::GetMPAttribute());
}

UGE_SkillCost_HP::UGE_SkillCost_HP()
{
    InitCostModifier(UNonAttributeSet::GetHPAttribute());
}

#include "Data/ItemSetData.h"
#include "Ability/NonAttributeSet.h"

const TArray<EItemSetStat>& NonItemSet::AllStats()
{
    static const TArray<EItemSetStat> Stats = {
        EItemSetStat::MaxHP, EItemSetStat::MaxMP,
        EItemSetStat::AttackPower, EItemSetStat::MagicPower,
        EItemSetStat::Defense, EItemSetStat::MagicResist,
        EItemSetStat::CriticalRate, EItemSetStat::CriticalDamage,
        EItemSetStat::MoveSpeed, EItemSetStat::CooldownReduction,
    };
    return Stats;
}

FGameplayAttribute NonItemSet::GetAttribute(EItemSetStat Stat)
{
    switch (Stat)
    {
    case EItemSetStat::MaxHP:             return UNonAttributeSet::GetMaxHPAttribute();
    case EItemSetStat::MaxMP:             return UNonAttributeSet::GetMaxMPAttribute();
    case EItemSetStat::AttackPower:       return UNonAttributeSet::GetAttackPowerAttribute();
    case EItemSetStat::MagicPower:        return UNonAttributeSet::GetMagicPowerAttribute();
    case EItemSetStat::Defense:           return UNonAttributeSet::GetDefenseAttribute();
    case EItemSetStat::MagicResist:       return UNonAttributeSet::GetMagicResistAttribute();
    case EItemSetStat::CriticalRate:      return UNonAttributeSet::GetCriticalRateAttribute();
    case EItemSetStat::CriticalDamage:    return UNonAttributeSet::GetCriticalDamageAttribute();
    case EItemSetStat::MoveSpeed:         return UNonAttributeSet::GetMoveSpeedAttribute();
    case EItemSetStat::CooldownReduction: return UNonAttributeSet::GetCooldownReductionAttribute();
    }
    return FGameplayAttribute();
}

FName NonItemSet::GetDataName(EItemSetStat Stat)
{
    return FName(*FString::Printf(TEXT("ItemSet_%d"), static_cast<int32>(Stat)));
}

FString NonItemSet::FormatBonus(const FItemSetBonus& Bonus)
{
    const TCHAR* Label = TEXT("");
    bool bPercent = false;
    switch (Bonus.Stat)
    {
    case EItemSetStat::MaxHP:             Label = TEXT("최대 체력"); break;
    case EItemSetStat::MaxMP:             Label = TEXT("최대 법력"); break;
    case EItemSetStat::AttackPower:       Label = TEXT("공격력"); break;
    case EItemSetStat::MagicPower:        Label = TEXT("주문력"); break;
    case EItemSetStat::Defense:           Label = TEXT("방어력"); break;
    case EItemSetStat::MagicResist:       Label = TEXT("마법 저항력"); break;
    case EItemSetStat::CriticalRate:      Label = TEXT("치명타 확률"); bPercent = true; break;
    case EItemSetStat::CriticalDamage:    Label = TEXT("치명타 피해"); bPercent = true; break;
    case EItemSetStat::MoveSpeed:         Label = TEXT("이동 속도"); break;
    case EItemSetStat::CooldownReduction: Label = TEXT("쿨다운 감소"); bPercent = true; break;
    }
    return FString::Printf(TEXT("%s %+g%s"), Label, Bonus.Value, bPercent ? TEXT("%") : TEXT(""));
}

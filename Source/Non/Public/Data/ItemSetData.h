#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "Engine/DataTable.h"
#include "ItemSetData.generated.h"

/** 세트 효과로 오르는 능력치 */
UENUM(BlueprintType)
enum class EItemSetStat : uint8
{
    MaxHP             UMETA(DisplayName = "최대 체력"),
    MaxMP             UMETA(DisplayName = "최대 도력"),
    AttackPower       UMETA(DisplayName = "공격력"),
    MagicPower        UMETA(DisplayName = "주문력"),
    Defense           UMETA(DisplayName = "방어력"),
    MagicResist       UMETA(DisplayName = "마법 저항력"),
    CriticalRate      UMETA(DisplayName = "치명타 확률 (%)"),
    CriticalDamage    UMETA(DisplayName = "치명타 피해 (%)"),
    MoveSpeed         UMETA(DisplayName = "이동 속도"),
    CooldownReduction UMETA(DisplayName = "쿨다운 감소 (%)")
};

/** 세트 효과 한 줄: PiecesRequired개 이상 장착하면 Stat += Value. 단계별 효과는 누적된다 */
USTRUCT(BlueprintType)
struct NON_API FItemSetBonus
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "2"))
    int32 PiecesRequired = 2;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    EItemSetStat Stat = EItemSetStat::MaxHP;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    float Value = 0.f;
};

/** DT_SetData 행. 행 이름 = DT_ItemData의 SetId (이름 규칙: Naming_Conventions.md 4장 "세트 ID") */
USTRUCT(BlueprintType)
struct NON_API FItemSetRow : public FTableRowBase
{
    GENERATED_BODY()

    /** 화면에 보이는 세트 이름 */
    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    FText DisplayName;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    TArray<FItemSetBonus> Bonuses;
};

namespace NonItemSet
{
    /** 모든 세트 능력치 (GE 수정자와 SetByCaller를 같은 목록으로 채움) */
    NON_API const TArray<EItemSetStat>& AllStats();

    NON_API FGameplayAttribute GetAttribute(EItemSetStat Stat);

    /** UGE_ItemSetBonus의 SetByCaller 이름 */
    NON_API FName GetDataName(EItemSetStat Stat);

    /** 툴팁용: "방어력 +10", "치명타 확률 +5%" */
    NON_API FString FormatBonus(const FItemSetBonus& Bonus);
}

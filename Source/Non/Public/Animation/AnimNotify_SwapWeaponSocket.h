#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Inventory/ItemEnums.h"
#include "GameplayTagContainer.h"
#include "AnimNotify_SwapWeaponSocket.generated.h"

UENUM(BlueprintType)
enum class EEquipAttachMode : uint8
{
    ToHand  UMETA(DisplayName = "To Hand Socket"),
    ToHome  UMETA(DisplayName = "To Home Socket"),
    ToNamed UMETA(DisplayName = "To Named Socket")
};

/** 한손검+방패 세트에서 어느 쪽을 옮길지 */
UENUM(BlueprintType)
enum class EWeaponAttachPart : uint8
{
    MainAndOffhand UMETA(DisplayName = "Main + Offhand"),   // 칼과 방패를 같이 (기본값, 기존 몽타주 그대로 동작)
    MainOnly       UMETA(DisplayName = "Main Only"),        // 칼만
    OffhandOnly    UMETA(DisplayName = "Offhand Only")      // 방패만 (등에서 방패 뽑는 타이밍에 따로 넣을 때)
};

UCLASS(DisplayName = "Swap Weapon Socket")
class NON_API UAnimNotify_SwapWeaponSocket : public UAnimNotify
{
    GENERATED_BODY()
public:
    UAnimNotify_SwapWeaponSocket();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Attach")
    EEquipAttachMode Mode = EEquipAttachMode::ToHand;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Attach", meta = (EditCondition = "Mode==EEquipAttachMode::ToNamed"))
    FName NamedSocket;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Attach")
    EEquipmentSlot Slot = EEquipmentSlot::WeaponMain;

    /** 주무기 슬롯일 때 칼/방패 중 무엇을 옮길지. 방패만 옮기는 노티파이는 무장 상태를 바꾸지 않음 */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Attach", meta = (EditCondition = "Slot==EEquipmentSlot::WeaponMain"))
    EWeaponAttachPart Part = EWeaponAttachPart::MainAndOffhand;

    virtual FString GetNotifyName_Implementation() const override;
    virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};

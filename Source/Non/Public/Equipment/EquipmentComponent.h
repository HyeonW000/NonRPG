#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "ActiveGameplayEffectHandle.h"
#include "Data/ItemSetData.h"
#include "Data/ItemTypes.h" // FItemData (Row) 구조
#include "GameFramework/Actor.h"
#include "GameplayAbilitySpec.h"
#include "Inventory/InventoryItem.h"
#include "Inventory/ItemEnums.h"
#include "EquipmentComponent.generated.h"

class UInventoryComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEquipped, EEquipmentSlot, Slot,
                                             UInventoryItem *, Item);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnUnequipped, EEquipmentSlot,
                                            Slot);

USTRUCT(BlueprintType)
struct FGrantedAbilityHandles {
  GENERATED_BODY()

  UPROPERTY()
  TArray<FGameplayAbilitySpecHandle> Handles;
};

USTRUCT(BlueprintType)
struct FWeaponDefaultAbilities {
  GENERATED_BODY()

  UPROPERTY(EditAnywhere, BlueprintReadOnly)
  TArray<TSubclassOf<class UGameplayAbility>> Abilities;
};

USTRUCT(BlueprintType)
struct FEquipmentVisual {
  GENERATED_BODY()

  // 기본적으로 아이템 Row(=FItemData)의 AttachSocket을 쓰되, 슬롯별로 덮어쓸 수
  // 있게 함
  UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Socket = NAME_None;

  // 소켓 기준 오프셋(상하/좌우/전후 및 회전/스케일)
  UPROPERTY(EditAnywhere, BlueprintReadOnly)
  FTransform Relative = FTransform::Identity;

  // 장착 시 가시성/충돌 옵션
  UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bOwnerNoCollision = true;
};

// [Multiplayer] 리플리케이션용 구조체
USTRUCT(BlueprintType)
struct FReplicatedEquipmentItem {
  GENERATED_BODY()

  UPROPERTY() EEquipmentSlot Slot = EEquipmentSlot::None;
  UPROPERTY() FName ItemId = NAME_None;

  // 개별 아이템 값 (클라이언트도 저장할 수 있도록 복제)
  UPROPERTY() FGuid InstanceId;
  UPROPERTY() int32 EnhancementLevel = 0;
  UPROPERTY() float EnhanceGauge = 0.f;

  bool operator==(const FReplicatedEquipmentItem &Other) const {
    return Slot == Other.Slot && ItemId == Other.ItemId && InstanceId == Other.InstanceId &&
           EnhancementLevel == Other.EnhancementLevel && EnhanceGauge == Other.EnhanceGauge;
  }
};

/**
 * 인벤토리 아이템을 장비로 장착/해제하고,
 * 실제 캐릭터 메시에 메시 컴포넌트를 붙여 비주얼을 보여주는 컴포넌트
 */
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class NON_API UEquipmentComponent : public UActorComponent {
  GENERATED_BODY()

public:
  UEquipmentComponent();

  UFUNCTION(BlueprintPure, Category = "Equip")
  bool IsMainHandOccupyingBothHands() const; // 메인핸드가 양손(또는 스태프)인지

  UFUNCTION(BlueprintPure, Category = "Equip")
  bool IsTwoHandedLike(const UInventoryItem *Item) const; // GreatSword + Staff

  // 전투 중 주무기 잠금 (NON-DIS-14): 같은 종류의 무기로만 바꿀 수 있고 빼는 것도 안 됨. NewMain = 새 주무기 (빼기는 nullptr)
  bool IsMainWeaponLocked(const UInventoryItem *NewMain) const;
  // 잠겨서 못 바꿨다고 본인에게 알림 (서버)
  void NotifyMainWeaponLocked() const;

  // 인벤토리에서 SlotIndex 아이템을 꺼내 장비 슬롯에 장착 (OptionalTarget이
  // None이면 아이템의 Row.EquipSlot 사용)
  UFUNCTION(BlueprintCallable, Category = "Equipment")
  bool EquipFromInventory(UInventoryComponent *Inv, int32 FromIndex,
                          EEquipmentSlot OptionalTarget = EEquipmentSlot::None);

  UFUNCTION(BlueprintCallable, Category = "Equipment")
  bool Unequip(EEquipmentSlot Slot);

  UFUNCTION(BlueprintCallable, Category = "Equipment")
  UInventoryItem *GetEquippedItemBySlot(EEquipmentSlot Slot) const;

  UFUNCTION(BlueprintCallable, Category = "Equipment")
  bool UnequipToInventory(EEquipmentSlot Slot, int32 &OutInventoryIndex);

  // 드래그 드롭 등에서 아이템만 받아 장착하고 싶을 때
  UFUNCTION(BlueprintCallable, Category = "Equipment")
  bool EquipItem(UInventoryItem *Item,
                 EEquipmentSlot OptionalTarget = EEquipmentSlot::None);

  // 장착/해제 브로드캐스트 (UI 반영용)
  UPROPERTY(BlueprintAssignable) FOnEquipped OnEquipped;
  UPROPERTY(BlueprintAssignable) FOnUnequipped OnUnequipped;

  // [Multiplayer] 서버 장착 RPC
  UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Equipment|Network")
  void ServerEquipFromInventory(
      int32 InvSlotIndex, EEquipmentSlot OptionalTarget = EEquipmentSlot::None);

  // [Multiplayer] 서버 해제 RPC
  UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Equipment|Network")
  void ServerUnequip(EEquipmentSlot Slot);

  // 슬롯 → 장착된 아이템
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Equipment")
  TMap<EEquipmentSlot, TObjectPtr<UInventoryItem>> Equipped;

  // 슬롯 → 비주얼 세팅 (에디터에서 슬롯별 소켓/오프셋 지정 가능)
  UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Visual")
  TMap<EEquipmentSlot, FEquipmentVisual> VisualSlots;

  /** 현재 생성된 비주얼(메시 컴포넌트)을 다른 소켓으로 재부착 */
  UFUNCTION(BlueprintCallable, Category = "Equipment|Visual",
            meta = (AutoCreateRefTerm = "Relative"))
  bool ReattachSlotToSocket(EEquipmentSlot Slot, FName NewSocket,
                            const FTransform &Relative);

  /** 트레이스 등에 쓰기 위해, 슬롯의 실제 UMeshComponent를 가져온다(없으면
   * nullptr) */
  UFUNCTION(BlueprintPure, Category = "Equipment|Visual")
  UMeshComponent *GetVisualComponent(EEquipmentSlot Slot) const;

  // [New] 슬롯에 액터 기반 스폰을 한 경우 해당 액터를 반환
  UFUNCTION(BlueprintPure, Category = "Equipment|Visual")
  AActor *GetEquippedActor(EEquipmentSlot Slot) const;

  USceneComponent *GetVisualForSlot(EEquipmentSlot Slot) const;

  // (1) 기본 시스(등/허리) 소켓 — BP에서 바꿔도 됨
  UPROPERTY(EditDefaultsOnly, Category = "Equipment|Defaults")
  FName DefaultSheathSocket1H = TEXT("sheath_hip_r");

  UPROPERTY(EditDefaultsOnly, Category = "Equipment|Defaults")
  FName DefaultSheathSocket2H = TEXT("sheath_back");

  // 왼손 장비(세트 무기의 방패) 납도 위치 기본값. 전용 소켓을 만들면 아이템 OffhandAttachSocket이나 여기에 지정
  UPROPERTY(EditDefaultsOnly, Category = "Equipment|Defaults")
  FName DefaultOffhandSheathSocket = TEXT("ShieldOff_Socket");

  // 왼손 장비 발도 위치
  UPROPERTY(EditDefaultsOnly, Category = "Equipment|Defaults")
  FName OffhandHandSocket = TEXT("lowerarm_l_Socket");

  /** 주무기의 왼손 장비 액터 (세트 무기의 방패). 없으면 nullptr */
  UFUNCTION(BlueprintPure, Category = "Equipment|Visual")
  AActor *GetOffhandActor() const { return OffhandActor; }

  /** 왼손 장비를 손(발도) 또는 납도 위치로 옮긴다 */
  UFUNCTION(BlueprintCallable, Category = "Equipment|Visual")
  void ReattachOffhand(bool bToHand);

  /** 왼손 장비를 지정 소켓으로 옮긴다 */
  void ReattachOffhandToSocket(FName Socket);

  /** 방패를 들고 있는지 (세트 무기 또는 옛 보조 슬롯 방패). 패링 조건 */
  UFUNCTION(BlueprintPure, Category = "Equipment")
  bool HasShield() const;

  /** 세트 표(DT_SetData)의 행. 없으면 nullptr */
  const FItemSetRow *FindItemSetRow(FName SetId) const;

  /** 장착 중인 같은 세트 아이템 수 */
  int32 CountEquippedSetPieces(FName SetId) const;

  /** 이 무기가 왼손까지 쓰는지 (양손 무기, 지팡이, 한손검+방패 세트) → 보조 슬롯 장착 불가 */
  static bool OccupiesOffhand(const UInventoryItem *Item);

  // (2) 슬롯별 홈소켓(=Unarmed 복귀 목적지) 캐시
  UPROPERTY(Transient)
  TMap<EEquipmentSlot, FName> SlotHomeSocketMap;

  UPROPERTY(EditDefaultsOnly, Category = "Equipment|Defaults")
  TMap<EWeaponType, FWeaponDefaultAbilities> WeaponTypeDefaultAbilities;

  // [New] 무기 타입별 무장 태그 (예: GreatSword -> State.Armed.GreatSword)
  // 노티파이 대신 시스템이 자동으로 붙였다 뗐다 합니다.
  UPROPERTY(EditDefaultsOnly, Category = "Equipment|Defaults")
  TMap<EWeaponType, FGameplayTagContainer> WeaponTypeArmedTags;

  // 무장 상태(bArmed)에 따라 태그 갱신
  UFUNCTION(BlueprintCallable, Category = "Equipment")
  void UpdateWeaponTags(bool bIsArmed);

  // [Multiplayer] 태그 강제 동기화 (GAS 리플리케이션이 느리거나 안될 때 대비)
  UFUNCTION(Client, Reliable)
  void ClientSyncWeaponTags(const FGameplayTagContainer &TagsToAdd,
                            const FGameplayTagContainer &TagsToRemove);

  // (3) 홈소켓 셋업/조회/재계산 함수
  UFUNCTION(BlueprintCallable, Category = "Equipment")
  void SetHomeSocketForSlot(EEquipmentSlot Slot, FName SocketName);

  UFUNCTION(BlueprintPure, Category = "Equipment")
  FName GetHomeSocketForSlot(EEquipmentSlot Slot) const;

  UFUNCTION(BlueprintCallable, Category = "Equipment")
  void RecomputeHomeSocketFromEquipped(EEquipmentSlot Slot);

  // (선택) 지금 슬롯을 홈소켓으로 재부착
  UFUNCTION(BlueprintCallable, Category = "Equipment")
  void ReattachSlotToHome(EEquipmentSlot Slot);

  // [Multiplayer] 리플리케이션
  UPROPERTY(ReplicatedUsing = OnRep_ReplicatedItems)
  TArray<FReplicatedEquipmentItem> ReplicatedItems;

  UFUNCTION()
  void OnRep_ReplicatedItems();

  virtual void GetLifetimeReplicatedProps(
      TArray<FLifetimeProperty> &OutLifetimeProps) const override;

protected:
  virtual void BeginPlay() override;
  virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

  // 규칙 체크(예: 무기 타입 등). 실패 시 OutFailReason 채움
  bool CanEquip(const UInventoryItem *Item, EEquipmentSlot TargetSlot,
                FText &OutFailReason) const;

  // 내부 장착/해제
  bool EquipInternal(UInventoryItem *Item, EEquipmentSlot TargetSlot,
                     int32 *OutReturnedIndex = nullptr);
  void UnequipInternal(EEquipmentSlot Slot);

  // 충돌 규칙(예: 양손 무기와 보조무기 동시 장착 불가 등) 정리
  void ResolveTwoHandedConflicts();
  void ResolveWeaponSubConflicts();

  // === 비주얼 ===
  // 슬롯에 메시 컴포넌트를 붙임 (기존 있으면 제거 후 재생성)
  void ApplyVisual(EEquipmentSlot Slot, const FItemRow &Row);
  void RemoveVisual(EEquipmentSlot Slot);

  // 장착/해제 시 옵션 훅(원하면 GAS 효과 적용/해제에 사용)
  void ApplyEquipmentEffects(const FItemRow &Row);
  void RemoveEquipmentEffects(const FItemRow &Row);
  void RecomputeSetBonuses();

  // 소유자 메인 메쉬(캐릭터면 GetMesh())
  USkeletalMeshComponent *GetOwnerMesh() const;

private:
  UPROPERTY(Transient)
  TObjectPtr<UInventoryComponent> OwnerInventory = nullptr;

  // 슬롯 → 생성된 메시 컴포넌트 (Skeletal 또는 Static)
  UPROPERTY(Transient)
  TMap<EEquipmentSlot, TObjectPtr<UMeshComponent>> VisualComponents;

  // [New] 슬롯 → 스폰된 무기/장비 액터
  UPROPERTY(Transient)
  TMap<EEquipmentSlot, TObjectPtr<AActor>> SpawnedEquipActors;

  // 주무기의 왼손 장비 액터 (세트 무기의 방패)
  UPROPERTY(Transient)
  TObjectPtr<AActor> OffhandActor;

  // 왼손 장비 납도 위치 (장착한 아이템 기준)
  FName OffhandHomeSocket = NAME_None;

  void ApplyOffhandVisual(const FItemRow &Row);
  void RemoveOffhandVisual();

  /** 무기 타입의 태그·기본 어빌리티 (세트 무기는 맵에 없으면 한손검 + 방패 것을 합침) */
  FGameplayTagContainer GetArmedTagsForWeaponType(EWeaponType Type) const;
  TArray<TSubclassOf<class UGameplayAbility>> GetDefaultAbilitiesForWeaponType(EWeaponType Type) const;

  // 슬롯별로 부여된 어빌리티 핸들 추적
  UPROPERTY(Transient)
  TMap<EEquipmentSlot, FGrantedAbilityHandles> GrantedAbilityHandles;

  // 지금 적용 중인 세트 효과 (서버). 합계가 바뀔 때만 GE를 다시 적용
  FActiveGameplayEffectHandle SetBonusHandle;
  TMap<EItemSetStat, float> ActiveSetBonuses;

public:
  // [SaveSystem]
  TArray<struct FEquipmentSaveData> GetEquippedItemsForSave() const;
  void
  RestoreEquippedItemsFromSave(const TArray<struct FEquipmentSaveData> &InData);
};

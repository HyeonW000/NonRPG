#include "Equipment/EquipmentComponent.h"
#include "Core/NonGameplayTags.h"
#include "Inventory/InventoryComponent.h"

#include "Character/NonCharacterBase.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Character.h"

#include "Equipment/EquipmentComponent.h"
#include "Inventory/InventoryComponent.h"

#include "Character/NonCharacterBase.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Equipment/WeaponBase.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"                             // [Multiplayer]
#include "Ability/NonAttributeSet.h"
#include "Ability/GE_SkillEffects.h"
#include "Core/NonPlayerController.h"
#include "Skill/SkillManagerComponent.h"
#include "Core/NonUIManagerComponent.h"

static FName GetDefaultSocketForSlot(EEquipmentSlot Slot); // Forward decl

void UEquipmentComponent::GetLifetimeReplicatedProps(
    TArray<FLifetimeProperty> &OutLifetimeProps) const {
  Super::GetLifetimeReplicatedProps(OutLifetimeProps);

  DOREPLIFETIME(UEquipmentComponent, ReplicatedItems);
}

static FName GetDefaultSocketForSlot(EEquipmentSlot Slot) {
  switch (Slot) {
  case EEquipmentSlot::WeaponMain:
    return FName(TEXT("hand_r_socket"));
  case EEquipmentSlot::WeaponSub:
    return FName(TEXT("hand_l_socket"));
  case EEquipmentSlot::Head:
    return FName(TEXT("head_socket"));
  case EEquipmentSlot::Chest:
    return FName(TEXT("chest_socket"));
  case EEquipmentSlot::Hands:
    return FName(TEXT("hand_r_socket")); // 필요 시 변경
  case EEquipmentSlot::Feet:
    return FName(TEXT("foot_r_socket")); // 필요 시 변경
  default:
    return NAME_None;
  }
}

UEquipmentComponent::UEquipmentComponent() {
  PrimaryComponentTick.bCanEverTick = false;
  SetIsReplicatedByDefault(
      true); // [Multiplayer] 컴포넌트 리플리케이션 활성화 (필수)
}

void UEquipmentComponent::BeginPlay() {
  Super::BeginPlay();
  OwnerInventory = GetOwner()
                       ? GetOwner()->FindComponentByClass<UInventoryComponent>()
                       : nullptr;
}

void UEquipmentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason) {
  Super::EndPlay(EndPlayReason);

  // 캐릭터(혹은 컴포넌트)가 파괴될 때, 스폰해둔 무기 액터가 공중에 남지 않도록 모두 파괴합니다.
  for (auto &Pair : SpawnedEquipActors) {
    if (AActor *SpawnedActor = Pair.Value) {
      if (IsValid(SpawnedActor)) {
        SpawnedActor->Destroy();
      }
    }
  }
}

USkeletalMeshComponent *UEquipmentComponent::GetOwnerMesh() const {
  if (const ACharacter *C = Cast<ACharacter>(GetOwner())) {
    return C->GetMesh();
  }
  // 캐릭터가 아니면 첫 번째 스켈레탈 메쉬 컴포넌트를 찾아 사용
  return GetOwner() ? GetOwner()->FindComponentByClass<USkeletalMeshComponent>()
                    : nullptr;
}

bool UEquipmentComponent::EquipFromInventory(UInventoryComponent *Inv,
                                             int32 FromIndex,
                                             EEquipmentSlot OptionalTarget) {
  if (!Inv)
    return false;

  // 전투 중에도 장비 교체 가능 (2026-11-26). 단 주무기는 같은 종류끼리만 (CanEquip, NON-DIS-14)

  UInventoryItem *Item = Inv->GetAt(FromIndex);
  if (!Item)
    return false;

  const FItemRow &Row = Item->CachedRow;
  const EEquipmentSlot Target =
      (OptionalTarget != EEquipmentSlot::None) ? OptionalTarget : Row.EquipSlot;

  FText Fail;
  if (!CanEquip(Item, Target, Fail))
    return false;

  // (A) 먼저 한 칸 확보: FromIndex를 비워둔다.
  Inv->RemoveAt(FromIndex, 1);

  // (B) 장착 시도 (교체품은 EquipInternal 내부에서 OwnerInventory->AddItem으로
  // 되돌아감)
  int32 ReturnedIdx = INDEX_NONE;
  const bool bEquipped = EquipInternal(Item, Target, &ReturnedIdx);
  if (!bEquipped) {
    // (C) 장착 실패 → 롤백: 원래 아이템을 FromIndex에 되돌린다.
    int32 PutIdx = INDEX_NONE;
    if (Inv->AddItem(Item->ItemId, Item->Quantity, PutIdx)) {
      Inv->CopyInstanceDataTo(PutIdx, Item);
      if (PutIdx != FromIndex) {
        Inv->Move(PutIdx, FromIndex);
      }
    } else {
    }
    return false;
  }

  // (D) 교체품이 인벤토리 어딘가(PutIdx)에 들어갔다면 → 사용자가 뺀
  // 자리(FromIndex)로 정렬
  if (ReturnedIdx != INDEX_NONE && ReturnedIdx != FromIndex) {
    if (!Inv->Move(ReturnedIdx, FromIndex)) {
      Inv->Swap(ReturnedIdx, FromIndex);
    }
  }

  return true;
}

bool UEquipmentComponent::EquipItem(UInventoryItem *Item,
                                    EEquipmentSlot OptionalTarget) {
  if (!Item)
    return false;
  const FItemRow &Row = Item->CachedRow;
  const EEquipmentSlot Target =
      (OptionalTarget != EEquipmentSlot::None) ? OptionalTarget : Row.EquipSlot;

  FText Fail;
  if (!CanEquip(Item, Target, Fail))
    return false;

  return EquipInternal(Item, Target);
}

bool UEquipmentComponent::IsMainWeaponLocked(const UInventoryItem *NewMain) const {
  const ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner());
  if (!Char || Char->IsDead() || !Char->IsInCombat())
    return false;
  if (!NewMain)
    return true;

  const USkillManagerComponent *Skills = Char->FindComponentByClass<USkillManagerComponent>();
  return Skills && USkillManagerComponent::GetTreeForWeaponType(NewMain->CachedRow.WeaponType) != Skills->GetJobClass();
}

void UEquipmentComponent::NotifyMainWeaponLocked() const {
  const APawn *Pawn = Cast<APawn>(GetOwner());
  ANonPlayerController *PC = (Pawn && Pawn->HasAuthority()) ? Cast<ANonPlayerController>(Pawn->GetController()) : nullptr;
  if (PC)
    PC->Client_AddSystemMessage(TEXT("전투 중에는 같은 종류의 무기로만 바꿀 수 있습니다."));
}

bool UEquipmentComponent::Unequip(EEquipmentSlot Slot) {
  if (!Equipped.Contains(Slot))
    return false;
  if (Slot == EEquipmentSlot::WeaponMain && IsMainWeaponLocked(nullptr)) {
    NotifyMainWeaponLocked();
    return false;
  }

  UnequipInternal(Slot);
  return true;
}

bool UEquipmentComponent::UnequipToInventory(EEquipmentSlot Slot,
                                             int32 &OutInventoryIndex) {
  OutInventoryIndex = INDEX_NONE;

  // 전투 중에도 장비 해제 가능 (2026-11-26). 단 주무기는 뺄 수 없음 (NON-DIS-14)

  UInventoryItem *Cur = GetEquippedItemBySlot(Slot);
  if (!Cur)
    return false;
  if (Slot == EEquipmentSlot::WeaponMain && IsMainWeaponLocked(nullptr)) {
    NotifyMainWeaponLocked();
    return false;
  }

  // 인벤이 없으면 일단 그냥 해제(아이템 유실 방지 목적이면 false를 리턴하는
  // 선택지도 가능)
  if (!OwnerInventory) {
    UnequipInternal(Slot); // OnUnequipped 브로드캐스트 됨
    return true;
  }

  // 먼저 인벤에 자리 확보 시도 (실패하면 해제하지 않음)
  int32 PutIdx = INDEX_NONE;
  const bool bAdded = OwnerInventory->AddItem(
      Cur->ItemId, FMath::Max(1, Cur->Quantity), PutIdx);
  if (!bAdded) {
    // OnAddFailed 은 InventoryComponent 쪽에서 브로드캐스트 되어 토스트가 뜸
    return false;
  }
  OwnerInventory->CopyInstanceDataTo(PutIdx, Cur);

  // 인벤에 정상 추가되었으니 실제 해제
  UnequipInternal(Slot); // 비주얼 제거 + OnUnequipped 브로드캐스트

  OutInventoryIndex = PutIdx;
  return true;
}

UInventoryItem *
UEquipmentComponent::GetEquippedItemBySlot(EEquipmentSlot Slot) const {
  if (const TObjectPtr<UInventoryItem> *Found = Equipped.Find(Slot)) {
    return Found->Get();
  }
  return nullptr;
}

bool UEquipmentComponent::ReattachSlotToSocket(EEquipmentSlot Slot,
                                               FName NewSocket,
                                               const FTransform &Relative) {
  USkeletalMeshComponent *OwnerMesh = GetOwnerMesh();
  if (!OwnerMesh)
    return false;

  bool bAttachedSomething = false;

  // [New] 1. 스폰된 액터가 있는 경우
  if (TObjectPtr<AActor> *FoundActor = SpawnedEquipActors.Find(Slot)) {
    if (AActor *SpawnedActor = FoundActor->Get()) {
      SpawnedActor->AttachToComponent(
          OwnerMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale,
          NewSocket);
      SpawnedActor->SetActorRelativeTransform(Relative);
      bAttachedSomething = true;
    }
  }

  // 2. 메시 컴포넌트가 있는 경우
  TObjectPtr<UMeshComponent> *Found = VisualComponents.Find(Slot);
  if (Found) {
    if (UMeshComponent *MC = Found->Get()) {
      MC->AttachToComponent(
          OwnerMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale,
          NewSocket);
      MC->SetRelativeTransform(Relative);
      bAttachedSomething = true;
    }
  }

  if (bAttachedSomething) {

    if (FEquipmentVisual *VS = VisualSlots.Find(Slot)) {
      VS->Socket = NewSocket;
      VS->Relative = Relative;
    } else {
      FEquipmentVisual NewVS;
      NewVS.Socket = NewSocket;
      NewVS.Relative = Relative;
      VisualSlots.Add(Slot, NewVS);
    }
    return true;
  }
  return false;
}

UMeshComponent *
UEquipmentComponent::GetVisualComponent(EEquipmentSlot Slot) const {
  if (const TObjectPtr<UMeshComponent> *Found = VisualComponents.Find(Slot)) {
    return Found->Get();
  }
  return nullptr;
}

// ==================== 규칙 검사 ====================

bool UEquipmentComponent::CanEquip(const UInventoryItem *Item,
                                   EEquipmentSlot TargetSlot,
                                   FText &OutFailReason) const {
  OutFailReason = FText::GetEmpty();
  if (!Item) {
    OutFailReason = FText::FromString(TEXT("Invalid item"));
    return false;
  }

  const FItemRow &Row = Item->CachedRow;

  // 반드시 장비 타입이어야 함
  if (Row.ItemType != EItemType::Equipment) {
    OutFailReason = FText::FromString(TEXT("Not equipment"));
    return false;
  }

  // 슬롯 호환
  if (TargetSlot == EEquipmentSlot::None) {
    OutFailReason = FText::FromString(TEXT("No target slot"));
    return false;
  }

  // 전투 중에는 무기 종류를 바꿀 수 없음
  bool bLocked = false;
  if (TargetSlot == EEquipmentSlot::WeaponMain) {
    bLocked = IsMainWeaponLocked(Item);
  } else if (TargetSlot == EEquipmentSlot::WeaponSub) {
    // 보조 무기를 끼면 양손 무기가 빠지므로 같은 규칙
    const UInventoryItem *Main = GetEquippedItemBySlot(EEquipmentSlot::WeaponMain);
    bLocked = Main && OccupiesOffhand(Main) && IsMainWeaponLocked(nullptr);
  }
  if (bLocked) {
    OutFailReason = FText::FromString(TEXT("전투 중에는 같은 종류의 무기로만 바꿀 수 있습니다."));
    NotifyMainWeaponLocked();
    return false;
  }

  // 추가로 직업 제한/레벨 제한 등 규칙이 있다면 여기서 검사
  // (예: if (PlayerLevel < Row.RequiredLevel) return false;)

  return true;
}

// ==================== 내부 장착/해제 ====================

bool UEquipmentComponent::EquipInternal(UInventoryItem *Item,
                                        EEquipmentSlot TargetSlot,
                                        int32 *OutReturnedIndex /*=nullptr*/) {
  UInventoryItem *Replaced = nullptr;

  // '장착 이전에 메인무기가 있었나?' 스냅샷
  const bool bHadMainBefore =
      (TargetSlot == EEquipmentSlot::WeaponMain) &&
      (GetEquippedItemBySlot(EEquipmentSlot::WeaponMain) != nullptr);

  // 기존 동일 슬롯에 뭔가 있으면 효과/비주얼 제거
  if (TObjectPtr<UInventoryItem> *FoundPtr = Equipped.Find(TargetSlot)) {
    Replaced = FoundPtr->Get();
    if (Replaced) {
      RemoveEquipmentEffects(Replaced->CachedRow);
    }
    RemoveVisual(TargetSlot);

    // [New] 어빌리티 회수 (교체 시에도 수행해야 함)
    if (FGrantedAbilityHandles *HandleEntry =
            GrantedAbilityHandles.Find(TargetSlot)) {
      if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
        if (UAbilitySystemComponent *ASC = Char->GetAbilitySystemComponent()) {

          for (const FGameplayAbilitySpecHandle &Handle :
               HandleEntry->Handles) {
            ASC->ClearAbility(Handle);
          }
        }
      }
      GrantedAbilityHandles.Remove(TargetSlot);
    }
  }

  // 새 아이템 등록
  Equipped.Add(TargetSlot, Item);

  // [Multiplayer] 서버에서 장착 시 리플리케이션 배열도 갱신
  if (GetOwner()->HasAuthority()) {
    // 기존에 해당 슬롯에 대한 정보가 있다면 제거 (중복 방지)
    ReplicatedItems.RemoveAll(
        [TargetSlot](const FReplicatedEquipmentItem &Entry) {
          return Entry.Slot == TargetSlot;
        });

    FReplicatedEquipmentItem NewEntry;
    NewEntry.Slot = TargetSlot;
    NewEntry.ItemId = Item->ItemId;
    NewEntry.InstanceId = Item->InstanceId;
    NewEntry.EnhancementLevel = Item->EnhancementLevel;
    NewEntry.EnhanceGauge = Item->EnhanceGauge;

    ReplicatedItems.Add(NewEntry);
  }

  // === "지금 장착한 쪽"을 우선으로 상호배타 정리 (2H/Staff ↔ WeaponSub) [Multiplayer Fixed]
  // 클라이언트에서 UnequipToInventory를 호출하면 클라이언트가 ServerAddItem을 또 날려 복제되므로 반드시 서버 권한 체크!
  if (GetOwner() && GetOwner()->HasAuthority()) {
    auto IsTwoHandOrStaff = [](const UInventoryItem *It) -> bool {
      return UEquipmentComponent::OccupiesOffhand(It); // 양손·지팡이·한손검+방패 세트
    };

    if (TargetSlot == EEquipmentSlot::WeaponSub) {
      // 서브(방패) 장착 시도 → 메인에 2H/Staff 있으면 메인을 해제하여 "서브 장착을 우선"
      if (UInventoryItem *Main =
              GetEquippedItemBySlot(EEquipmentSlot::WeaponMain)) {
        if (IsTwoHandOrStaff(Main)) {
          int32 DummyIdx = INDEX_NONE;
          if (!UnequipToInventory(EEquipmentSlot::WeaponMain, DummyIdx)) {
            UnequipInternal(EEquipmentSlot::WeaponMain); // 규칙 강제
          }
        }
      }
    } else if (TargetSlot == EEquipmentSlot::WeaponMain) {
      // 메인 장착 시도 → 새 메인이 2H/Staff라면 서브(방패)를 해제하여 "메인 장착을 우선"
      if (IsTwoHandOrStaff(Item)) {
        if (GetEquippedItemBySlot(EEquipmentSlot::WeaponSub)) {
          int32 DummyIdx = INDEX_NONE;
          if (!UnequipToInventory(EEquipmentSlot::WeaponSub, DummyIdx)) {
            UnequipInternal(EEquipmentSlot::WeaponSub);
          }
        }
      }
    }
  }
  // =====================================================================================================

  // Row.AttachSocket이 1순위가 되도록 비주얼 오버라이드 캐시 삭제
  VisualSlots.Remove(TargetSlot);

  // 충돌 정리로 인해 방금 등록한 아이템이 제거되었는지 안전 체크
  const bool bStillEquippedHere = (GetEquippedItemBySlot(TargetSlot) == Item);
  if (bStillEquippedHere) {
    // 비주얼 생성/부착
    ApplyVisual(TargetSlot, Item->CachedRow);

    // 효과 적용/세트 보너스 갱신
    ApplyEquipmentEffects(Item->CachedRow);
    RecomputeSetBonuses();

    // 홈소켓 캐시 재계산
    RecomputeHomeSocketFromEquipped(TargetSlot);

    // [New] 어빌리티 부여 (GrantedAbilities)
    // [New] 어빌리티 부여 (GrantedAbilities) - 서버에서만 수행 (GAS
    // 리플리케이션)
    if (GetOwner()->HasAuthority()) {
      if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
        if (UAbilitySystemComponent *ASC = Char->GetAbilitySystemComponent()) {
          // 1) 개별 아이템 지정 (GrantedAbilities)
          if (Item->CachedRow.GrantedAbilities.Num() > 0) {
            FGrantedAbilityHandles &HandleEntry =
                GrantedAbilityHandles.FindOrAdd(TargetSlot);

            for (const TSubclassOf<UGameplayAbility> &AbilityClass :
                 Item->CachedRow.GrantedAbilities) {
              if (AbilityClass) {
                FGameplayAbilitySpec Spec(AbilityClass, 1, INDEX_NONE, Char);
                FGameplayAbilitySpecHandle Handle = ASC->GiveAbility(Spec);
                HandleEntry.Handles.Add(Handle);
              }
            }
          }

          // 2) [New] 무기 타입별 자동 지정 (WeaponTypeDefaultAbilities)
          {
            for (const TSubclassOf<UGameplayAbility> &AbilityClass :
                 GetDefaultAbilitiesForWeaponType(Item->CachedRow.WeaponType)) {
              if (AbilityClass) {
                FGrantedAbilityHandles &HandleEntry =
                    GrantedAbilityHandles.FindOrAdd(TargetSlot);
                FGameplayAbilitySpec Spec(AbilityClass, 1, INDEX_NONE, Char);
                FGameplayAbilitySpecHandle Handle = ASC->GiveAbility(Spec);
                HandleEntry.Handles.Add(Handle);
              }
            }
          }
        }
      }
    }

    // 손 재부착/스탠스 갱신은 '메인 슬롯 장착' && '이전에 메인무기 있었음' &&
    // '지금도 Armed' 일 때만 손 재부착/스탠스 갱신은 '메인 슬롯 장착' &&
    // '이전에 메인무기 있었음' && '지금도 Armed' 일 때만 [수정] 방패(Sub) 장착
    // 시에도 즉시 Armed 처리 및 스탠스 갱신 (토글 없음)
    if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
      if (TargetSlot == EEquipmentSlot::WeaponMain) {
        const FName HandSocket = Char->GetHandSocketForItem(Item);
        if (bHadMainBefore && Char->IsArmed() && HandSocket != NAME_None) {
          ReattachSlotToSocket(TargetSlot, HandSocket, FTransform::Identity);
          ReattachOffhand(true);
        }

        // 메인 교체 시: 이미 Armed 상태였다면 스탠스 갱신
        if (bHadMainBefore && Char->IsArmed()) {
          Char->RefreshWeaponStance();
        }
      }
      // else if (TargetSlot == EEquipmentSlot::WeaponSub)
      // {
      //    // [Legacy] 방패 장착 시 Shield 스탠스 때문에 강제 Armed 했던 코드
      //    -> 삭제
      //    // Char->SetArmed(true);
      // }
    }

    // [New] 장비 교체 시 태그 갱신 (메인/서브 상관없이)
    if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
      UpdateWeaponTags(Char->IsArmed());
    }
  } else {
  }

  // 이벤트 브로드캐스트(최종 슬롯 상태 기준)
  OnEquipped.Broadcast(TargetSlot, GetEquippedItemBySlot(TargetSlot));

  // 교체품이 있었다면 인벤토리로 되돌리기 [Multiplayer Fixed]
  // 클라이언트(OnRep)에서 AddItem을 호출하면 클라이언트가 ServerAddItem RPC를 서버에 쏴서
  // 기존 무기가 인벤토리에 2개로 복제(Duplication)되는 치명적 버그가 발생하므로,
  // 오직 서버 권한(HasAuthority)이 있을 때만 인벤토리에 반환합니다!
  if (GetOwner() && GetOwner()->HasAuthority()) {
    if (Replaced) {
      if (OwnerInventory) {
        int32 ReturnedIdx = INDEX_NONE;
        const FName ReplacedId = Replaced->ItemId;
        const int32 ReplacedQty = FMath::Max(1, Replaced->Quantity);

        const bool bReturned =
            OwnerInventory->AddItem(ReplacedId, ReplacedQty, ReturnedIdx);
        if (bReturned) {
          OwnerInventory->CopyInstanceDataTo(ReturnedIdx, Replaced);
        }
        if (!bReturned) {
          // 되돌리기 실패 → 전체 롤백
          if (bStillEquippedHere) {
            RemoveEquipmentEffects(Item->CachedRow);
            RemoveVisual(TargetSlot);
          }

          // 예전 아이템 복원
          Equipped.Add(TargetSlot, Replaced);
          ApplyVisual(TargetSlot, Replaced->CachedRow);
          ApplyEquipmentEffects(Replaced->CachedRow);
          RecomputeSetBonuses();
          if (OutReturnedIndex) {
            *OutReturnedIndex = INDEX_NONE;
          }
          return false;
        }

        if (OutReturnedIndex) {
          *OutReturnedIndex = ReturnedIdx;
        }
      } else {
        if (OutReturnedIndex) {
          *OutReturnedIndex = INDEX_NONE;
        }
      }
    } else {
      if (OutReturnedIndex) {
        *OutReturnedIndex = INDEX_NONE;
      }
    }
  } else {
    // 클라이언트: 장착 비주얼 및 로컬 Equipped 맵 갱신만 수행하고 인벤토리는 서버 동기화에 위임
    if (OutReturnedIndex) {
      *OutReturnedIndex = INDEX_NONE;
    }
  }

  return true;
}

void UEquipmentComponent::UnequipInternal(EEquipmentSlot Slot) {
  if (UInventoryItem *Item = GetEquippedItemBySlot(Slot)) {
    RemoveEquipmentEffects(Item->CachedRow);
  }

  RemoveVisual(Slot);

  VisualSlots.Remove(Slot);
  SlotHomeSocketMap.Remove(Slot);

  Equipped.Remove(Slot);

  // [Multiplayer] 리플리케이션 배열에서도 제거
  if (GetOwner()->HasAuthority()) {
    ReplicatedItems.RemoveAll([Slot](const FReplicatedEquipmentItem &Entry) {
      return Entry.Slot == Slot;
    });
  }

  RecomputeSetBonuses();

  // [New] 어빌리티 회수
  if (FGrantedAbilityHandles *HandleEntry = GrantedAbilityHandles.Find(Slot)) {
    if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
      if (UAbilitySystemComponent *ASC = Char->GetAbilitySystemComponent()) {

        for (const FGameplayAbilitySpecHandle &Handle : HandleEntry->Handles) {
          // 즉시 제거 (혹은 SetRemoveAbilityOnEnd 등 상황에 맞춰 조정)
          ASC->ClearAbility(Handle);
        }
      }
    }
    GrantedAbilityHandles.Remove(Slot);
  }

  OnUnequipped.Broadcast(Slot);

  if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
    // 메인 무기 해제되면 Armed을 false로
    if (Slot == EEquipmentSlot::WeaponMain && Char->IsArmed()) {
      Char->SetArmed(false);
    }

    // 최종 스탠스/회전 동기화
    Char->RefreshWeaponStance();
  }
}

void UEquipmentComponent::ResolveTwoHandedConflicts() {
  // 메인 무기가 2H 또는 Staff면 보조(방패 포함) 사용 불가
  if (UInventoryItem *Main =
          GetEquippedItemBySlot(EEquipmentSlot::WeaponMain)) {
    const bool bTwoHandOrStaff = OccupiesOffhand(Main);

    if (bTwoHandOrStaff) {
      if (GetEquippedItemBySlot(EEquipmentSlot::WeaponSub)) {
        int32 Dummy = INDEX_NONE;
        if (!UnequipToInventory(EEquipmentSlot::WeaponSub, Dummy)) {
          // 인벤 꽉 찼으면 규칙 강제 적용(경고 로그만 남기고 해제)
          UnequipInternal(EEquipmentSlot::WeaponSub);
        }
      }
    }
  }
}

void UEquipmentComponent::ResolveWeaponSubConflicts() {
  // 보조가 방패면 메인에 2H/Staff 금지
  if (UInventoryItem *Sub = GetEquippedItemBySlot(EEquipmentSlot::WeaponSub)) {
    const bool bWeaponSub =
        (Sub->CachedRow.WeaponType == EWeaponType::Shield);
    if (!bWeaponSub)
      return;

    if (UInventoryItem *Main =
            GetEquippedItemBySlot(EEquipmentSlot::WeaponMain)) {
      const bool bTwoHandOrStaff = OccupiesOffhand(Main);

      if (bTwoHandOrStaff) {
        int32 Dummy = INDEX_NONE;
        if (!UnequipToInventory(EEquipmentSlot::WeaponMain, Dummy)) {
          UnequipInternal(EEquipmentSlot::WeaponMain);
        }
      }
    }
  }
}

// ==================== 비주얼 ====================

void UEquipmentComponent::ApplyVisual(EEquipmentSlot Slot,
                                      const FItemRow &Row) //  FItemRow
{
  RemoveVisual(Slot);

  USkeletalMeshComponent *OwnerMesh = GetOwnerMesh();
  if (!OwnerMesh)
    return;

  // 1) VisualSlots 덮어쓰기 → 2) Row.AttachSocket → 3) 기본 소켓
  FName SocketToUse = NAME_None;
  FTransform Relative = FTransform::Identity;

  // 1) VisualSlots 우선
  if (const FEquipmentVisual *VS = VisualSlots.Find(Slot)) {
    if (VS->Socket != NAME_None)
      SocketToUse = VS->Socket;
    Relative = VS->Relative;
  }

  // 2) Row.AttachSocket
  if (SocketToUse == NAME_None && Row.AttachSocket != NAME_None) {
    SocketToUse = Row.AttachSocket;
  }

  // 3) 슬롯별 기본
  if (SocketToUse == NAME_None) {
    SocketToUse = GetDefaultSocketForSlot(Slot);
  }

  // 메시나 지정된 액터가 없으면 종료
  // 장착할 액터 클래스나 껍데기 메쉬가 아예 없으면 종료
  if (Row.EquipActorClass == nullptr && Row.SkeletalMesh.IsNull() && Row.StaticMesh.IsNull()) {
    return;
  }

  UMeshComponent *NewVisual = nullptr;
  bool bSpawnedActor = false;

  if (Row.EquipActorClass) {
    FActorSpawnParameters SpawnParams;
    SpawnParams.Owner = GetOwner();
    SpawnParams.SpawnCollisionHandlingOverride =
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AActor *SpawnedWeapon =
            GetWorld()->SpawnActor<AActor>(Row.EquipActorClass, SpawnParams)) {
      SpawnedWeapon->AttachToComponent(
          OwnerMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale,
          SocketToUse);
      SpawnedWeapon->SetActorRelativeTransform(Relative);

      // 데이터 주도 메쉬 스왑: BP 1개로 모든 무기 외형 커버
      if (AWeaponBase *WeaponActor = Cast<AWeaponBase>(SpawnedWeapon)) {
        if (!Row.SkeletalMesh.IsNull() && WeaponActor->WeaponSkeletalMesh) {
          if (USkeletalMesh *SK = Row.SkeletalMesh.LoadSynchronous()) {
            WeaponActor->WeaponSkeletalMesh->SetSkeletalMesh(SK);
          }
        }
        else if (!Row.StaticMesh.IsNull() && WeaponActor->WeaponStaticMesh) {
          if (UStaticMesh *SM = Row.StaticMesh.LoadSynchronous()) {
            WeaponActor->WeaponStaticMesh->SetStaticMesh(SM);
          }
        }
      }

      SpawnedEquipActors.Add(Slot, SpawnedWeapon);
      bSpawnedActor = true;
    }
  }

  // [복구 완료] 무기처럼 액터가 아닌 순수 방어구(헬름, 갑옷 등) 메쉬 껍데기만 있는 경우
  if (!bSpawnedActor) {
    if (!Row.SkeletalMesh.IsNull()) {
      if (USkeletalMesh *SK = Row.SkeletalMesh.LoadSynchronous()) {
        USkeletalMeshComponent *SKC = NewObject<USkeletalMeshComponent>(GetOwner());
        SKC->SetSkeletalMesh(SK);

        // 머리 장갑, 상의, 하의 등 바디를 공유하는 파츠는 LeaderPose 사용
        if (Slot == EEquipmentSlot::Head || Slot == EEquipmentSlot::Chest ||
            Slot == EEquipmentSlot::Hands || Slot == EEquipmentSlot::Feet) {
          SKC->SetupAttachment(OwnerMesh); 
          SKC->SetLeaderPoseComponent(OwnerMesh);
        } else {
          SKC->SetupAttachment(OwnerMesh, SocketToUse);
          SKC->SetRelativeTransform(Relative);
        }

        SKC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        SKC->SetGenerateOverlapEvents(false);
        SKC->SetCastShadow(true);
        SKC->SetReceivesDecals(false); 
        SKC->RegisterComponent();
        NewVisual = SKC;
      }
    } else if (!Row.StaticMesh.IsNull()) {
      if (UStaticMesh *SM = Row.StaticMesh.LoadSynchronous()) {
        UStaticMeshComponent *SMC = NewObject<UStaticMeshComponent>(GetOwner());
        SMC->SetStaticMesh(SM);
        SMC->SetupAttachment(OwnerMesh, SocketToUse);
        SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        SMC->SetGenerateOverlapEvents(false);
        SMC->SetCastShadow(true);
        SMC->SetReceivesDecals(false); 
        SMC->RegisterComponent();
        SMC->SetRelativeTransform(Relative);
        NewVisual = SMC;
      }
    }
  } // end of if(!bSpawnedActor)

  if (NewVisual) {
    VisualComponents.Add(Slot, NewVisual);
  }

  // 한손검+방패 세트: 방패 액터를 따로 만들어 납도 위치에 붙임
  if (Slot == EEquipmentSlot::WeaponMain) {
    ApplyOffhandVisual(Row);
  }

  if (NewVisual != nullptr || bSpawnedActor) {
    // [New] 머리 장비(투구) 장착 시 기본 머리카락/눈썹 숨기기
    if (Slot == EEquipmentSlot::Head) {
      if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
        if (Char->HairMesh) {
          Char->HairMesh->SetHiddenInGame(true);
        }
        if (Char->EyebrowsMesh) {
          Char->EyebrowsMesh->SetHiddenInGame(true);
        }
      }
    }
  }
}
void UEquipmentComponent::RemoveVisual(EEquipmentSlot Slot) {
  if (Slot == EEquipmentSlot::WeaponMain) {
    RemoveOffhandVisual();
  }

  if (TObjectPtr<UMeshComponent> *Found = VisualComponents.Find(Slot)) {
    if (UMeshComponent *MC = Found->Get()) {
      MC->DestroyComponent();
    }
    VisualComponents.Remove(Slot);
  }

  if (TObjectPtr<AActor> *FoundActor = SpawnedEquipActors.Find(Slot)) {
    if (AActor *SpawnedActor = FoundActor->Get()) {
      SpawnedActor->Destroy();
    }
    SpawnedEquipActors.Remove(Slot);
  }

  // [New] 머리 장비 해제 시 기본 머리카락/눈썹 다시 보이기
  if (Slot == EEquipmentSlot::Head) {
    if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
      if (Char->HairMesh) {
        Char->HairMesh->SetHiddenInGame(false);
      }
      if (Char->EyebrowsMesh) {
        Char->EyebrowsMesh->SetHiddenInGame(false);
      }
    }
  }
}

// ==================== 효과(확장용) ====================

void UEquipmentComponent::ApplyEquipmentEffects(const FItemRow & Row) {
  if (!GetOwner() || !GetOwner()->HasAuthority()) return;

  ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwner());
  if (!Char) return;

  UNonAttributeSet* AS = const_cast<UNonAttributeSet*>(Char->GetAttributeSet());
  UAbilitySystemComponent* ASC = Char->GetAbilitySystemComponent();
  if (!ASC) return;

  // 물리 및 마법 공격력 가산 (GAS BaseValue 기준 가산 -> 패시브/버프 곱연산 Aggregator가 자동으로 실시간 반영)
  const float ItemAtk = Row.StatBlock.AttackPower;
  if (ItemAtk > 0.f)
  {
      const float CurBase = ASC->GetNumericAttributeBase(UNonAttributeSet::GetAttackPowerAttribute());
      ASC->SetNumericAttributeBase(UNonAttributeSet::GetAttackPowerAttribute(), CurBase + ItemAtk);
  }

  const float ItemMag = Row.StatBlock.MagicPower;
  if (ItemMag > 0.f)
  {
      const float CurBase = ASC->GetNumericAttributeBase(UNonAttributeSet::GetMagicPowerAttribute());
      ASC->SetNumericAttributeBase(UNonAttributeSet::GetMagicPowerAttribute(), CurBase + ItemMag);
  }

  // 방어력 및 기타 능력치 가산
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetDefenseAttribute(), ASC->GetNumericAttributeBase(UNonAttributeSet::GetDefenseAttribute()) + Row.StatBlock.DefensePower);
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetMagicResistAttribute(), ASC->GetNumericAttributeBase(UNonAttributeSet::GetMagicResistAttribute()) + Row.StatBlock.MagicResist);
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetMoveSpeedAttribute(), ASC->GetNumericAttributeBase(UNonAttributeSet::GetMoveSpeedAttribute()) + Row.StatBlock.MoveSpeedBonus);
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetCriticalRateAttribute(), ASC->GetNumericAttributeBase(UNonAttributeSet::GetCriticalRateAttribute()) + Row.StatBlock.CritChance);
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetCriticalDamageAttribute(), ASC->GetNumericAttributeBase(UNonAttributeSet::GetCriticalDamageAttribute()) + Row.StatBlock.CritDamage);
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetCooldownReductionAttribute(), ASC->GetNumericAttributeBase(UNonAttributeSet::GetCooldownReductionAttribute()) + Row.StatBlock.CooldownReduction);

  // 캐릭터 정보창 UI 및 어트리뷰트 수치 실시간 갱신
  if (APlayerController* PC = Cast<APlayerController>(Char->GetController()))
  {
    if (UNonUIManagerComponent* UI = PC->FindComponentByClass<UNonUIManagerComponent>())
    {
      UI->RefreshCharacterEquipmentUI();
    }
  }
}

void UEquipmentComponent::RemoveEquipmentEffects(const FItemRow & Row) {
  if (!GetOwner() || !GetOwner()->HasAuthority()) return;

  ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwner());
  if (!Char) return;

  UAbilitySystemComponent* ASC = Char->GetAbilitySystemComponent();
  if (!ASC) return;

  // 물리 및 마법 공격력 안전 차감 (BaseValue 기준 안전 차감)
  const float ItemAtk = Row.StatBlock.AttackPower;
  if (ItemAtk > 0.f)
  {
      const float CurBase = ASC->GetNumericAttributeBase(UNonAttributeSet::GetAttackPowerAttribute());
      ASC->SetNumericAttributeBase(UNonAttributeSet::GetAttackPowerAttribute(), FMath::Max(0.f, CurBase - ItemAtk));
  }

  const float ItemMag = Row.StatBlock.MagicPower;
  if (ItemMag > 0.f)
  {
      const float CurBase = ASC->GetNumericAttributeBase(UNonAttributeSet::GetMagicPowerAttribute());
      ASC->SetNumericAttributeBase(UNonAttributeSet::GetMagicPowerAttribute(), FMath::Max(0.f, CurBase - ItemMag));
  }

  // 방어력 및 기타 능력치 차감
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetDefenseAttribute(), FMath::Max(0.f, ASC->GetNumericAttributeBase(UNonAttributeSet::GetDefenseAttribute()) - Row.StatBlock.DefensePower));
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetMagicResistAttribute(), FMath::Max(0.f, ASC->GetNumericAttributeBase(UNonAttributeSet::GetMagicResistAttribute()) - Row.StatBlock.MagicResist));
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetMoveSpeedAttribute(), FMath::Max(0.f, ASC->GetNumericAttributeBase(UNonAttributeSet::GetMoveSpeedAttribute()) - Row.StatBlock.MoveSpeedBonus));
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetCriticalRateAttribute(), FMath::Max(0.f, ASC->GetNumericAttributeBase(UNonAttributeSet::GetCriticalRateAttribute()) - Row.StatBlock.CritChance));
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetCriticalDamageAttribute(), FMath::Max(0.f, ASC->GetNumericAttributeBase(UNonAttributeSet::GetCriticalDamageAttribute()) - Row.StatBlock.CritDamage));
  ASC->SetNumericAttributeBase(UNonAttributeSet::GetCooldownReductionAttribute(), FMath::Max(0.f, ASC->GetNumericAttributeBase(UNonAttributeSet::GetCooldownReductionAttribute()) - Row.StatBlock.CooldownReduction));

  // 캐릭터 정보창 UI 및 어트리뷰트 수치 실시간 갱신
  if (APlayerController* PC = Cast<APlayerController>(Char->GetController()))
  {
    if (UNonUIManagerComponent* UI = PC->FindComponentByClass<UNonUIManagerComponent>())
    {
      UI->RefreshCharacterEquipmentUI();
    }
  }
}

const FItemSetRow *UEquipmentComponent::FindItemSetRow(FName SetId) const {
  const ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner());
  if (!Char || !Char->DefaultItemSetTable || SetId.IsNone())
    return nullptr;
  return Char->DefaultItemSetTable->FindRow<FItemSetRow>(SetId, TEXT("FindItemSetRow"), false);
}

int32 UEquipmentComponent::CountEquippedSetPieces(FName SetId) const {
  int32 Count = 0;
  for (const auto &Pair : Equipped) {
    const UInventoryItem *Item = Pair.Value;
    if (Item && Item->CachedRow.bIsSetItem && Item->CachedRow.SetId == SetId) {
      ++Count;
    }
  }
  return Count;
}

void UEquipmentComponent::RecomputeSetBonuses() {
  if (!GetOwner() || !GetOwner()->HasAuthority()) return;

  ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwner());
  if (!Char) return;

  UAbilitySystemComponent* ASC = Char->GetAbilitySystemComponent();
  if (!ASC) return;

  // 1. 장착 중인 세트의 효과 합계
  TSet<FName> SetIds;
  for (const auto& Pair : Equipped)
  {
      const UInventoryItem* Item = Pair.Value;
      if (Item && Item->CachedRow.bIsSetItem && !Item->CachedRow.SetId.IsNone())
      {
          SetIds.Add(Item->CachedRow.SetId);
      }
  }

  TMap<EItemSetStat, float> NewBonuses;
  for (const FName& SetId : SetIds)
  {
      const FItemSetRow* Row = FindItemSetRow(SetId);
      if (!Row)
      {
          UE_LOG(LogTemp, Warning, TEXT("[ItemSet] DT_SetData에 %s 행이 없음 (또는 캐릭터 BP의 DefaultItemSetTable 미지정)"), *SetId.ToString());
          continue;
      }
      const int32 Count = CountEquippedSetPieces(SetId);
      for (const FItemSetBonus& Bonus : Row->Bonuses)
      {
          if (Count >= Bonus.PiecesRequired)
          {
              NewBonuses.FindOrAdd(Bonus.Stat) += Bonus.Value;
          }
      }
  }

  // 2. 합계가 바뀌었을 때만 GE를 다시 적용.
  //    새 효과를 먼저 걸고 옛 효과를 지워서, 교체 중에 최대 체력이 잠깐 줄어 체력이 깎이는 일을 막는다
  if (!NewBonuses.OrderIndependentCompareEqual(ActiveSetBonuses))
  {
      const FActiveGameplayEffectHandle OldHandle = SetBonusHandle;
      SetBonusHandle = FActiveGameplayEffectHandle();

      if (NewBonuses.Num() > 0)
      {
          FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UGE_ItemSetBonus::StaticClass(), 1.f, ASC->MakeEffectContext());
          if (Spec.IsValid())
          {
              for (const EItemSetStat Stat : NonItemSet::AllStats())
              {
                  Spec.Data->SetSetByCallerMagnitude(NonItemSet::GetDataName(Stat), NewBonuses.FindRef(Stat));
              }
              SetBonusHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
          }
      }
      if (OldHandle.IsValid())
      {
          ASC->RemoveActiveGameplayEffect(OldHandle);
      }
      ActiveSetBonuses = MoveTemp(NewBonuses);

      // 최대치가 줄었으면 현재 HP·MP를 맞춤
      const float MaxHP = ASC->GetNumericAttribute(UNonAttributeSet::GetMaxHPAttribute());
      const float MaxMP = ASC->GetNumericAttribute(UNonAttributeSet::GetMaxMPAttribute());
      if (MaxHP > 0.f && ASC->GetNumericAttribute(UNonAttributeSet::GetHPAttribute()) > MaxHP)
      {
          ASC->SetNumericAttributeBase(UNonAttributeSet::GetHPAttribute(), MaxHP);
      }
      if (ASC->GetNumericAttribute(UNonAttributeSet::GetMPAttribute()) > MaxMP)
      {
          ASC->SetNumericAttributeBase(UNonAttributeSet::GetMPAttribute(), MaxMP);
      }
  }

  // 3. 캐릭터 정보창 UI 갱신
  if (APlayerController* PC = Cast<APlayerController>(Char->GetController()))
  {
    if (UNonUIManagerComponent* UI = PC->FindComponentByClass<UNonUIManagerComponent>())
    {
      UI->RefreshCharacterEquipmentUI();
    }
  }
}

// ========= 소켓 관련=======
void UEquipmentComponent::SetHomeSocketForSlot(EEquipmentSlot Slot,
                                               FName SocketName) {
  SlotHomeSocketMap.Add(Slot, SocketName);
}

FName UEquipmentComponent::GetHomeSocketForSlot(EEquipmentSlot Slot) const {
  if (const FName *Found = SlotHomeSocketMap.Find(Slot)) {
    return *Found;
  }
  // 폴백: 슬롯이 무기인지에 따라 적당한 기본값
  if (Slot == EEquipmentSlot::WeaponMain || Slot == EEquipmentSlot::WeaponSub) {
    return DefaultSheathSocket1H; // 최소 폴백
  }
  return NAME_None;
}

void UEquipmentComponent::RecomputeHomeSocketFromEquipped(EEquipmentSlot Slot) {
  UInventoryItem *Item = GetEquippedItemBySlot(Slot);
  FName DtSocket = NAME_None;
  bool bTwoHand = false;

  if (Item) {
    DtSocket = Item->GetAttachSocket(); // 데이터테이블의 AttachSocket
    bTwoHand = Item->IsTwoHandedWeapon();
  }

  const FName Fallback =
      bTwoHand ? DefaultSheathSocket2H : DefaultSheathSocket1H;
  const FName Home = (DtSocket != NAME_None) ? DtSocket : Fallback;

  SetHomeSocketForSlot(Slot, Home);
}

void UEquipmentComponent::ReattachSlotToHome(EEquipmentSlot Slot) {
  const FName Home = GetHomeSocketForSlot(Slot);
  if (Home != NAME_None) {
    // Relative 오프셋이 있다면 여기에 적용(현재는 Identity)
    ReattachSlotToSocket(Slot, Home, FTransform::Identity);
  }
  if (Slot == EEquipmentSlot::WeaponMain) {
    ReattachOffhand(false);
  }
}

// ==================== 왼손 장비 (한손검+방패 세트의 방패) ====================

bool UEquipmentComponent::OccupiesOffhand(const UInventoryItem *Item) {
  if (!Item)
    return false;
  const EWeaponType WT = Item->CachedRow.WeaponType;
  return Item->IsTwoHandedWeapon() || WT == EWeaponType::Staff || WT == EWeaponType::SwordShield;
}

bool UEquipmentComponent::HasShield() const {
  if (const UInventoryItem *Main = GetEquippedItemBySlot(EEquipmentSlot::WeaponMain)) {
    if (Main->CachedRow.WeaponType == EWeaponType::SwordShield) {
      return true;
    }
  }
  const UInventoryItem *Sub = GetEquippedItemBySlot(EEquipmentSlot::WeaponSub);
  return Sub && Sub->CachedRow.WeaponType == EWeaponType::Shield;
}

void UEquipmentComponent::ApplyOffhandVisual(const FItemRow &Row) {
  RemoveOffhandVisual();
  if (!Row.HasOffhand() || !Row.EquipActorClass) {
    return;
  }
  USkeletalMeshComponent *OwnerMesh = GetOwnerMesh();
  if (!OwnerMesh || !GetWorld()) {
    return;
  }

  OffhandHomeSocket = (Row.OffhandAttachSocket != NAME_None) ? Row.OffhandAttachSocket : DefaultOffhandSheathSocket;

  FActorSpawnParameters SpawnParams;
  SpawnParams.Owner = GetOwner();
  SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  AActor *Spawned = GetWorld()->SpawnActor<AActor>(Row.EquipActorClass, SpawnParams);
  if (!Spawned) {
    return;
  }

  if (AWeaponBase *WeaponActor = Cast<AWeaponBase>(Spawned)) {
    if (!Row.OffhandSkeletalMesh.IsNull() && WeaponActor->WeaponSkeletalMesh) {
      if (USkeletalMesh *SK = Row.OffhandSkeletalMesh.LoadSynchronous()) {
        WeaponActor->WeaponSkeletalMesh->SetSkeletalMesh(SK);
      }
    } else if (!Row.OffhandStaticMesh.IsNull() && WeaponActor->WeaponStaticMesh) {
      if (UStaticMesh *SM = Row.OffhandStaticMesh.LoadSynchronous()) {
        WeaponActor->WeaponStaticMesh->SetStaticMesh(SM);
      }
    }
  }

  OffhandActor = Spawned;

  // 발도 상태면 손, 아니면 납도 위치
  const ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner());
  ReattachOffhand(Char && Char->IsArmed());
}

void UEquipmentComponent::RemoveOffhandVisual() {
  if (OffhandActor) {
    OffhandActor->Destroy();
  }
  OffhandActor = nullptr;
  OffhandHomeSocket = NAME_None;
}

void UEquipmentComponent::ReattachOffhand(bool bToHand) {
  ReattachOffhandToSocket(bToHand ? OffhandHandSocket
                                  : (OffhandHomeSocket != NAME_None ? OffhandHomeSocket : DefaultOffhandSheathSocket));
}

void UEquipmentComponent::ReattachOffhandToSocket(FName Socket) {
  USkeletalMeshComponent *OwnerMesh = GetOwnerMesh();
  if (!OffhandActor || !OwnerMesh || Socket == NAME_None) {
    return;
  }
  if (OffhandActor->GetAttachParentSocketName() == Socket && OffhandActor->GetAttachParentActor() == GetOwner()) {
    return;
  }
  OffhandActor->AttachToComponent(OwnerMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Socket);
  OffhandActor->SetActorRelativeTransform(FTransform::Identity);
}

FGameplayTagContainer UEquipmentComponent::GetArmedTagsForWeaponType(EWeaponType Type) const {
  if (const FGameplayTagContainer *Found = WeaponTypeArmedTags.Find(Type)) {
    return *Found;
  }
  FGameplayTagContainer Out;
  if (Type == EWeaponType::SwordShield) {
    // 맵에 따로 안 넣었으면 한손검 + 방패 태그를 합쳐서 사용
    if (const FGameplayTagContainer *SwordTags = WeaponTypeArmedTags.Find(EWeaponType::Sword)) {
      Out.AppendTags(*SwordTags);
    }
    if (const FGameplayTagContainer *ShieldTags = WeaponTypeArmedTags.Find(EWeaponType::Shield)) {
      Out.AppendTags(*ShieldTags);
    }
    Out.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Weapon.Type.Sword"), false));
    Out.AddTag(FGameplayTag::RequestGameplayTag(TEXT("Weapon.Type.Shield"), false));
  }
  return Out;
}

TArray<TSubclassOf<UGameplayAbility>> UEquipmentComponent::GetDefaultAbilitiesForWeaponType(EWeaponType Type) const {
  if (const FWeaponDefaultAbilities *Found = WeaponTypeDefaultAbilities.Find(Type)) {
    return Found->Abilities;
  }
  TArray<TSubclassOf<UGameplayAbility>> Out;
  if (Type == EWeaponType::SwordShield) {
    for (EWeaponType Part : {EWeaponType::Sword, EWeaponType::Shield}) {
      if (const FWeaponDefaultAbilities *PartSet = WeaponTypeDefaultAbilities.Find(Part)) {
        for (const TSubclassOf<UGameplayAbility> &Ability : PartSet->Abilities) {
          Out.AddUnique(Ability);
        }
      }
    }
  }
  return Out;
}

USceneComponent *
UEquipmentComponent::GetVisualForSlot(EEquipmentSlot Slot) const {
  if (const TObjectPtr<UMeshComponent> *Found = VisualComponents.Find(Slot)) {
    return Found->Get(); // UMeshComponent 는 USceneComponent 파생
  }
  return nullptr;
}

bool UEquipmentComponent::IsTwoHandedLike(const UInventoryItem *Item) const {
  if (!Item)
    return false;

  const EWeaponType WT = Item->CachedRow.WeaponType;
  switch (WT) {
  case EWeaponType::GreatSword:
  case EWeaponType::Staff: //  스태프를 양손처럼 취급
  case EWeaponType::SwordShield: // 한손검+방패 세트는 왼손도 차지
    return true;
  default:
    return false;
  }
}

bool UEquipmentComponent::IsMainHandOccupyingBothHands() const {
  const UInventoryItem *Main =
      GetEquippedItemBySlot(EEquipmentSlot::WeaponMain);
  return IsTwoHandedLike(Main);
}
#include "System/NonSaveGame.h"

TArray<FEquipmentSaveData>
UEquipmentComponent::GetEquippedItemsForSave() const {
  TArray<FEquipmentSaveData> OutData;
  for (const auto &Pair : Equipped) {
    if (const UInventoryItem *Item = Pair.Value) {
      FEquipmentSaveData Data;
      Data.Slot = Pair.Key;
      Data.ItemId = Item->ItemId;
      Data.Quantity = Item->Quantity;
      Data.InstanceId = Item->InstanceId;
      Data.EnhancementLevel = Item->EnhancementLevel;
      Data.EnhanceGauge = Item->EnhanceGauge;
      OutData.Add(Data);
    }
  }
  return OutData;
}

void UEquipmentComponent::RestoreEquippedItemsFromSave(
    const TArray<FEquipmentSaveData> &InData) {
  // 기존 장비 해제
  TArray<EEquipmentSlot> SlotsToRemove;
  Equipped.GetKeys(SlotsToRemove);
  for (EEquipmentSlot Slot : SlotsToRemove) {
    UnequipInternal(Slot);
  }

  UInventoryComponent *InvComp = OwnerInventory;
  if (!InvComp)
    InvComp = GetOwner()
                  ? GetOwner()->FindComponentByClass<UInventoryComponent>()
                  : nullptr;
  if (!InvComp) {
    return;
  }

  // 아이템 데이터(Row)를 채우는 로직을 재사용하려고 인벤토리에 잠깐 넣었다가 바로 장착한다
  for (const FEquipmentSaveData &Data : InData) {
    if (Data.ItemId.IsNone())
      continue;

    int32 AddedIdx = INDEX_NONE;
    if (InvComp->AddItem(Data.ItemId, Data.Quantity, AddedIdx)) {
      if (UInventoryItem *Added = InvComp->GetItemAt(AddedIdx)) {
        Added->ApplyInstanceData(Data.InstanceId, Data.EnhancementLevel, Data.EnhanceGauge);
      }
      EquipFromInventory(InvComp, AddedIdx, Data.Slot);
    }
  }
}

void UEquipmentComponent::UpdateWeaponTags(bool bIsArmed) {
  ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner());
  if (!Char)
    return;

  UAbilitySystemComponent *ASC = Char->GetAbilitySystemComponent();
  if (!ASC)
    return;

  // 1) 등록된 모든 무기 태그 후보 수집 및 기존 중첩 카운트를 0으로 완전 초기화!
  // (SetLooseGameplayTagCount는 멱등성이 보장되므로 서버와 클라이언트 양쪽에서 즉시 실행해도 절대 (2)로 중첩되지 않음)
  FGameplayTagContainer AllWeaponTags;
  for (const auto &Pair : WeaponTypeArmedTags) {
    AllWeaponTags.AppendTags(Pair.Value);
  }
  AllWeaponTags.AppendTags(GetArmedTagsForWeaponType(EWeaponType::SwordShield));
  static const FGameplayTag Tag_WeaponEquipped =
      NonTags::State_Weapon_Equipped.GetTag();
  static const FGameplayTag Tag_WeaponDrawn =
      NonTags::State_Weapon_Drawn.GetTag();
  if (Tag_WeaponEquipped.IsValid()) AllWeaponTags.AddTag(Tag_WeaponEquipped);
  if (Tag_WeaponDrawn.IsValid()) AllWeaponTags.AddTag(Tag_WeaponDrawn);

  for (const FGameplayTag &Tag : AllWeaponTags) {
    if (Tag.IsValid() && ASC->GetTagCount(Tag) > 0) {
      ASC->SetLooseGameplayTagCount(Tag, 0);
    }
  }

  FGameplayTagContainer TagsToAdd;

  // 설계서 3.7 & 4장: 주무기 또는 보조무기가 장착되어 있으면 State.Weapon.Equipped 부여
  UInventoryItem *Main = GetEquippedItemBySlot(EEquipmentSlot::WeaponMain);
  UInventoryItem *Sub = GetEquippedItemBySlot(EEquipmentSlot::WeaponSub);
  if ((Main || Sub) && Tag_WeaponEquipped.IsValid()) {
    TagsToAdd.AddTag(Tag_WeaponEquipped);
  }
  if (bIsArmed && (Main || Sub) && Tag_WeaponDrawn.IsValid()) {
    TagsToAdd.AddTag(Tag_WeaponDrawn);
  }

  // 2) 서브 무기 (방패 등) - 장착 중이면 항상 태그 부여
  if (Sub) {
    TagsToAdd.AppendTags(GetArmedTagsForWeaponType(Sub->CachedRow.WeaponType));
  }

  // 3) 현재 장착된 메인 무기 - 무장 상태(bIsArmed == true)일 때만 부여
  if (bIsArmed) {
    if (Main) {
      TagsToAdd.AppendTags(GetArmedTagsForWeaponType(Main->CachedRow.WeaponType));
    }
  }

  // 4) 최종 보유해야 할 무기 태그들을 중첩 없이 정확히 카운트 (1)로 설정!
  for (const FGameplayTag &Tag : TagsToAdd) {
    if (Tag.IsValid()) {
      ASC->SetLooseGameplayTagCount(Tag, 1);
    }
  }

  // 5) [Multiplayer] 서버일 경우 클라이언트에게도 동일하게 태그 초기화 및 (1) 설정 동기화 보장
  if (Char->HasAuthority()) {
    ClientSyncWeaponTags(TagsToAdd, AllWeaponTags);
  }
}

void UEquipmentComponent::ClientSyncWeaponTags_Implementation(
    const FGameplayTagContainer &TagsToAdd,
    const FGameplayTagContainer &TagsToRemove) {
  if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
    // 서버(Standalone / Listen Server 호스트)는 이미 UpdateWeaponTags에서 처리했으므로 중복 실행 방지!
    if (Char->HasAuthority()) {
      return;
    }

    if (UAbilitySystemComponent *ASC = Char->GetAbilitySystemComponent()) {
      for (const FGameplayTag &Tag : TagsToRemove) {
        if (Tag.IsValid() && ASC->GetTagCount(Tag) > 0) {
          ASC->SetLooseGameplayTagCount(Tag, 0);
        }
      }
      for (const FGameplayTag &Tag : TagsToAdd) {
        if (Tag.IsValid()) {
          ASC->SetLooseGameplayTagCount(Tag, 1);
        }
      }
    }
  }
}

void UEquipmentComponent::OnRep_ReplicatedItems() {
  // 1. 현재 로컬 장착 상태(Equipped)와 서버 상태(ReplicatedItems)를 비교 동기화

  // (A) 서버에 없는 건 로컬에서 제거
  TArray<EEquipmentSlot> LocalSlots;
  Equipped.GetKeys(LocalSlots);

  for (EEquipmentSlot Slot : LocalSlots) {
    const bool bServerHas = ReplicatedItems.ContainsByPredicate(
        [Slot](const FReplicatedEquipmentItem &Entry) {
          return Entry.Slot == Slot;
        });

    if (!bServerHas) {
      // 서버에 없으면 해제 (비주얼 제거 등)
      UnequipInternal(Slot);
    }
  }

  // (B) 서버에 있는 건 로컬에 추가/갱신
  UInventoryComponent *InvComp =
      GetOwner() ? GetOwner()->FindComponentByClass<UInventoryComponent>()
                 : nullptr;
  if (!InvComp) {
    // 인벤토리 컴포넌트가 없으면 ItemDataTable 접근 불가 -> 비주얼 생성 불가
    // (Proxy 캐릭터에도 InventoryComponent가 있어야 함)
    return;
  }
  UDataTable *DT = InvComp->ItemDataTable;
  if (!DT)
    return;

  for (const FReplicatedEquipmentItem &Entry : ReplicatedItems) {
    UInventoryItem *Existing = GetEquippedItemBySlot(Entry.Slot);

    // 이미 같은 아이템이면 개별 값(강화 등)만 갱신하고 패스
    if (Existing && Existing->ItemId == Entry.ItemId) {
      Existing->ApplyInstanceData(Entry.InstanceId, Entry.EnhancementLevel, Entry.EnhanceGauge);
      continue;
    }

    // 다르다면 (또는 없다면) -> 생성 후 장착
    // Transient Item 생성
    UInventoryItem *NewItem = NewObject<UInventoryItem>(GetOwner());
    NewItem->Init(Entry.ItemId, 1, DT);
    NewItem->ApplyInstanceData(Entry.InstanceId, Entry.EnhancementLevel, Entry.EnhanceGauge);

    // 로컬 장착 처리 (비주얼 생성)
    // EquipInternal을 쓰되, [서버] 로직인 ReplicatedItems.Add는 막아야 함 ->
    // Authority 체크가 있으니 OK
    EquipInternal(NewItem, Entry.Slot);
  }

  // 다른 플레이어 화면: 장비 복제가 무장 상태(bArmed) 복제보다 늦게 도착하면 주무기가 등/허리(납도 위치)에 붙음.
  // (나중에 접속한 플레이어가 이미 발도한 캐릭터를 볼 때) 무장 상태에 맞는 소켓으로 다시 옮김
  if (ANonCharacterBase *Char = Cast<ANonCharacterBase>(GetOwner())) {
    if (!Char->IsLocallyControlled()) {
      Char->ReattachMainWeaponForArmedState(Char->IsArmed());
      Char->RefreshWeaponStance();
    }
  }
}

void UEquipmentComponent::ServerEquipFromInventory_Implementation(
    int32 InvSlotIndex, EEquipmentSlot OptionalTarget) {
  if (!OwnerInventory)
    OwnerInventory =
        GetOwner() ? GetOwner()->FindComponentByClass<UInventoryComponent>()
                   : nullptr;

  if (OwnerInventory) {
    EquipFromInventory(OwnerInventory, InvSlotIndex, OptionalTarget);
  }
}

void UEquipmentComponent::ServerUnequip_Implementation(EEquipmentSlot Slot) {
  int32 Dummy;
  UnequipToInventory(Slot, Dummy);
}

AActor *UEquipmentComponent::GetEquippedActor(EEquipmentSlot Slot) const {
  if (const TObjectPtr<AActor> *FoundActor = SpawnedEquipActors.Find(Slot)) {
    return FoundActor->Get();
  }
  return nullptr;
}

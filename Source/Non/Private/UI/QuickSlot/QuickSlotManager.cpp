#include "UI/QuickSlot/QuickSlotManager.h"
#include "Inventory/InventoryComponent.h"
#include "Inventory/InventoryItem.h"
#include "Inventory/ItemUseLibrary.h"
#include "UObject/UnrealType.h"
#include "Skill/SkillManagerComponent.h"
#include "Equipment/EquipmentComponent.h"

UQuickSlotManager::UQuickSlotManager()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UQuickSlotManager::BeginPlay()
{
    Super::BeginPlay();

    Slots.SetNum(NumSlots);
    for (int32 i = 0; i < NumSlots; ++i)
    {
        Slots[i].SlotIndex = i;
    }

    // 스킬 ID 배열도 슬롯 수에 맞춰 초기화
    SkillIdsPerSlot.SetNum(NumSlots);
    for (int32 i = 0; i < NumSlots; ++i)
    {
        SkillIdsPerSlot[i] = NAME_None;
    }

    if (USkillManagerComponent* SkillMgr = GetSkillManager())
    {
        SkillMgr->OnJobChanged.AddUniqueDynamic(this, &UQuickSlotManager::OnTreeChanged);
    }
}

USkillManagerComponent* UQuickSlotManager::GetSkillManager() const
{
    return GetOwner() ? GetOwner()->FindComponentByClass<USkillManagerComponent>() : nullptr;
}

UQuickSlotManager::FQuickSlotSet UQuickSlotManager::MakeEmptySet() const
{
    FQuickSlotSet Set;
    Set.Slots.SetNum(NumSlots);
    Set.SkillIds.Init(NAME_None, NumSlots);
    for (int32 i = 0; i < NumSlots; ++i)
    {
        Set.Slots[i].SlotIndex = i;
    }
    return Set;
}

void UQuickSlotManager::OnTreeChanged(EJobClass NewTree)
{
    SwitchToTree(NewTree);
}

void UQuickSlotManager::SwitchToTree(EJobClass NewTree)
{
    if (NewTree == EJobClass::None || NewTree == CurrentTree || Slots.Num() != NumSlots)
    {
        return;
    }
    if (CurrentTree == EJobClass::None)
    {
        CurrentTree = NewTree; // 처음: 지금 내용이 곧 이 무기의 퀵슬롯
        return;
    }

    FQuickSlotSet Old;
    Old.Slots = Slots;
    Old.SkillIds = SkillIdsPerSlot;

    if (const FQuickSlotSet* Found = StoredSets.Find(NewTree))
    {
        Slots = Found->Slots;
        SkillIdsPerSlot = Found->SkillIds;
        StoredSets.Remove(NewTree);
    }
    else
    {
        // 처음 드는 무기: 물약 자리만 그대로 복사
        SkillIdsPerSlot.Init(NAME_None, NumSlots);
    }
    StoredSets.Add(CurrentTree, MoveTemp(Old));
    CurrentTree = NewTree;
    BroadcastAll();
}

void UQuickSlotManager::BroadcastAll()
{
    // 보관해 둔 동안 사라진 아이템은 같은 종류로 다시 잇고, 화면을 갱신
    OnInventorySlotUpdated(INDEX_NONE, nullptr);
    for (int32 i = 0; i < NumSlots; ++i)
    {
        OnQuickSlotChanged.Broadcast(i, ResolveItem(i));
    }
}

bool UQuickSlotManager::AssignFromInventory(int32 QuickIndex, UInventoryComponent* SourceInv, int32 SourceIdx)
{
    if (!SourceInv || !SourceInv->IsValidIndex_Public(SourceIdx)) return false;
    if (QuickIndex < 0 || QuickIndex >= NumSlots) return false;

    UInventoryItem* Item = SourceInv->GetItemAt(SourceIdx);
    if (!Item) return false;

    // 여기서 ‘장비 등’ 허용 여부를 최종 판단 (소모/퀘스트/스킬만 허용)
    if (!IsAllowedForQuickslot(Item))
    {
        return false;
    }
    // 동일 ItemId 중복 등록 제거
    for (int32 i = 0; i < Slots.Num(); ++i)
    {
        if (i == QuickIndex) continue;
        if (Slots[i].ItemId == Item->ItemId)
        {
            Slots[i].Inventory = nullptr;
            Slots[i].ItemInstanceId.Invalidate();
            Slots[i].ItemId = NAME_None;
            OnQuickSlotChanged.Broadcast(i, nullptr);
        }
    }

    FQuickSlotEntry& E = Slots[QuickIndex];
    E.Inventory = SourceInv;
    E.ItemInstanceId = Item->InstanceId;
    E.ItemId = Item->ItemId;        //  타입 기억

    // 다른 무기의 퀵슬롯에도 같은 칸이 비어 있으면 넣어 줌 (물약을 무기마다 다시 넣지 않게)
    for (TPair<EJobClass, FQuickSlotSet>& Pair : StoredSets)
    {
        FQuickSlotSet& Set = Pair.Value;
        const bool bAlreadyThere = Set.Slots.ContainsByPredicate([&E](const FQuickSlotEntry& S) { return S.ItemId == E.ItemId; });
        if (!bAlreadyThere && Set.SkillIds[QuickIndex].IsNone() && Set.Slots[QuickIndex].ItemId.IsNone())
        {
            Set.Slots[QuickIndex] = E;
            Set.Slots[QuickIndex].SlotIndex = QuickIndex;
        }
    }

    EnsureInventoryObserved(SourceInv);     //  변경 감지 바인딩
    OnQuickSlotChanged.Broadcast(QuickIndex, Item);
    return true;
}



bool UQuickSlotManager::ClearSlot(int32 QuickIndex)
{
    if (QuickIndex < 0 || QuickIndex >= NumSlots) return false;
    FQuickSlotEntry& E = Slots[QuickIndex];
    E.Inventory = nullptr;
    E.ItemInstanceId.Invalidate();
    E.ItemId = NAME_None;              // 초기화

    OnQuickSlotChanged.Broadcast(QuickIndex, nullptr);
    return true;
}

UInventoryItem* UQuickSlotManager::FindItemByInstance(UInventoryComponent* Inv, const FGuid& InstanceId) const
{
    if (!Inv || !InstanceId.IsValid()) return nullptr;
    const int32 Count = Inv->GetSlotCount();
    for (int32 i = 0; i < Count; ++i)
    {
        if (UInventoryItem* It = Inv->GetItemAt(i))
        {
            if (It->InstanceId == InstanceId) return It;
        }
    }
    return nullptr;
}

UInventoryItem* UQuickSlotManager::ResolveItem(int32 QuickIndex) const
{
    if (QuickIndex < 0 || QuickIndex >= NumSlots) return nullptr;
    const FQuickSlotEntry& E = Slots[QuickIndex];
    return FindItemByInstance(E.Inventory.Get(), E.ItemInstanceId);
}

// 총 수량 계산 (ItemId 기준, 없으면 ResolveItem로 보강)
int32 UQuickSlotManager::GetTotalCountForSlot(int32 QuickIndex) const
{
    if (QuickIndex < 0 || QuickIndex >= NumSlots) return 0;
    const FQuickSlotEntry& E = Slots[QuickIndex];
    if (E.ItemId.IsNone() || !E.Inventory.IsValid()) return 0;

    UInventoryComponent* Inv = E.Inventory.Get();
    int32 Total = 0;
    const int32 Count = Inv->GetSlotCount();
    for (int32 i = 0; i < Count; ++i)
    {
        if (UInventoryItem* It = Inv->GetItemAt(i))
        {
            if (It->ItemId == E.ItemId) Total += It->Quantity;
        }
    }
    return Total;
}


void UQuickSlotManager::EnsureInventoryObserved(UInventoryComponent* Inv)
{
    if (!Inv) return;
    if (Observed.Contains(Inv)) return;

    Observed.Add(Inv);
    Inv->OnSlotUpdated.AddDynamic(this, &UQuickSlotManager::OnInventorySlotUpdated);
    Inv->OnInventoryRefreshed.AddDynamic(this, &UQuickSlotManager::OnInventoryRefreshed);
}

void UQuickSlotManager::OnInventorySlotUpdated(int32 /*UpdatedIndex*/, UInventoryItem* /*UpdatedItem*/)
{
    // 관찰 중인 인벤토리를 참조하는 슬롯들을 갱신/재바인딩
    for (int32 i = 0; i < Slots.Num(); ++i)
    {
        FQuickSlotEntry& E = Slots[i];
        if (!E.Inventory.IsValid()) continue;

        // 원래 인스턴스가 스택 합치기 등으로 사라졌다면 같은 ItemId의 다른 인스턴스로 보정
        if (E.ItemId.IsNone()) { OnQuickSlotChanged.Broadcast(i, nullptr); continue; }

        if (!FindItemByInstance(E.Inventory.Get(), E.ItemInstanceId))
        {
            const int32 Count = E.Inventory->GetSlotCount();
            for (int32 s = 0; s < Count; ++s)
            {
                if (UInventoryItem* It = E.Inventory->GetItemAt(s))
                {
                    if (It->ItemId == E.ItemId) { E.ItemInstanceId = It->InstanceId; break; }
                }
            }
        }

        OnQuickSlotChanged.Broadcast(i, ResolveItem(i)); // 위젯이 총수량/아이콘 갱신
    }
}


void UQuickSlotManager::OnInventoryRefreshed()
{
    OnInventorySlotUpdated(-1, nullptr);
}

bool UQuickSlotManager::UseQuickSlot(int32 QuickIndex)
{
    if (QuickIndex < 0 || QuickIndex >= NumSlots) return false;

    // 이 슬롯에 스킬이 들어 있는지 확인
    if (SkillIdsPerSlot.IsValidIndex(QuickIndex))
    {
        const FName SkillId = SkillIdsPerSlot[QuickIndex];

        if (!SkillId.IsNone())
        {
            // === SkillManager 찾기: Owner / Pawn / Controller 모두 시도 ===
            USkillManagerComponent* SkillMgr = nullptr;
            AActor* OwnerActor = GetOwner();

            if (OwnerActor)
            {
                // (1) Owner 자기 자신에서 먼저 찾기
                SkillMgr = OwnerActor->FindComponentByClass<USkillManagerComponent>();

                // (2) Owner 가 Controller 면 → Pawn 에서 찾기
                if (!SkillMgr)
                {
                    if (AController* Ctrl = Cast<AController>(OwnerActor))
                    {
                        if (APawn* Pawn = Ctrl->GetPawn())
                        {
                            SkillMgr = Pawn->FindComponentByClass<USkillManagerComponent>();
                        }
                    }
                    // (3) Owner 가 Pawn 면 → Controller 에서도 한 번 더 시도(혹시 거기에 붙어있으면)
                    else if (APawn* Pawn = Cast<APawn>(OwnerActor))
                    {
                        if (AController* PawnCtrl = Pawn->GetController())
                        {
                            SkillMgr = PawnCtrl->FindComponentByClass<USkillManagerComponent>();
                        }
                    }
                }
            }

            if (!SkillMgr)
            {
                // 스킬이 배정된 슬롯인데 매니저만 없으면,
                // 아이콘은 유지하고 그냥 실패로 리턴 (아이템 로직 타지 않음)
                return false;
            }

            // ── [New] 연계 스킬 스위칭 필터링 ──
            FName ActiveSkillId = SkillId;
            FName ComboSkillId = SkillMgr->GetActiveComboSkillId(SkillId);
            bool bIsCombo = (ComboSkillId != SkillId);
            
            if (bIsCombo)
            {
                ActiveSkillId = ComboSkillId;
            }

            const bool bSkillOk = SkillMgr->TryActivateSkill(ActiveSkillId);
            return bSkillOk;
        }
    }

    // 아이템 소비 로직
    FQuickSlotEntry& E = Slots[QuickIndex];
    UInventoryComponent* Inv = E.Inventory.Get();
    UInventoryItem* Item = ResolveItem(QuickIndex);

    // 없으면 고스트 유지(슬롯/ItemId는 남겨둠)
    if (!Inv || !Item)
    {
        OnQuickSlotChanged.Broadcast(QuickIndex, nullptr); // 아이콘 회색/수량 0 갱신
        return false;
    }

    const int32 MaxSlots = Inv->GetSlotCount();
    for (int32 i = 0; i < MaxSlots; ++i)
    {
        if (UInventoryItem* It = Inv->GetItemAt(i))
        {
            if (It->InstanceId == E.ItemInstanceId)
            {
                const bool bUsed = UItemUseLibrary::UseConsumable(GetOwner(), Inv, i);
                if (bUsed)
                {
                    OnQuickSlotChanged.Broadcast(QuickIndex, ResolveItem(QuickIndex));
                }
                return bUsed;
            }
        }
    }

    // 인스턴스 못 찾으면 고스트 유지
    OnQuickSlotChanged.Broadcast(QuickIndex, nullptr);
    return false;
}

bool UQuickSlotManager::SwapSlots(int32 A, int32 B)
{
    if (A == B) return false;
    if (A < 0 || B < 0 || A >= NumSlots || B >= NumSlots)
    {
        return false;
    }

    // 1) 인벤토리 참조/ItemId 스왑
    FQuickSlotEntry& EA = Slots[A];
    FQuickSlotEntry& EB = Slots[B];
    Swap(EA, EB);

    // SlotIndex 갱신(사용 중이면)
    EA.SlotIndex = A;
    EB.SlotIndex = B;

    // 2) 스킬 ID 스왑 (둘 다 유효 인덱스일 때만)
    if (SkillIdsPerSlot.IsValidIndex(A) && SkillIdsPerSlot.IsValidIndex(B))
    {
        Swap(SkillIdsPerSlot[A], SkillIdsPerSlot[B]);
    }

    // 3) UI 갱신
    OnQuickSlotChanged.Broadcast(A, ResolveItem(A));
    OnQuickSlotChanged.Broadcast(B, ResolveItem(B));
    return true;
}

// 문자열/네임 소문자 비교
static bool EqualsIgnoreCase(const FString& A, const FString& B)
{
    return A.Equals(B, ESearchCase::IgnoreCase);
}

// Enum/Name/String 기반 "카테고리" 일치 확인 (PropName은 "ItemType" / "Type" / "Category" 순으로 시도)
static bool MatchEnumLikeCategory(const UObject* Obj, const TCHAR* PropName, const TArray<FName>& AllowedNames)
{
    if (!Obj) return false;
    if (FProperty* P = Obj->GetClass()->FindPropertyByName(PropName))
    {
        // 1) 진짜 enum 프로퍼티
        if (FEnumProperty* EP = CastField<FEnumProperty>(P))
        {
            const void* ValuePtr = EP->ContainerPtrToValuePtr<void>(Obj);
            const int64 Raw = EP->GetUnderlyingProperty()->GetSignedIntPropertyValue(ValuePtr);
            const UEnum* En = EP->GetEnum();
            const FString EnumStr = En ? En->GetNameStringByValue(Raw) : FString();
            for (const FName& N : AllowedNames)
            {
                if (EqualsIgnoreCase(EnumStr, N.ToString())) return true; // "Consumable", "Quest", "Skill"
            }
        }
        // 2) byte enum (옛 API)
        else if (FByteProperty* BP = CastField<FByteProperty>(P))
        {
            const uint8* ValuePtr = BP->ContainerPtrToValuePtr<uint8>(Obj);
            const UEnum* En = BP->Enum;
            const FString EnumStr = En ? En->GetNameStringByValue(*ValuePtr) : FString();
            for (const FName& N : AllowedNames)
            {
                if (EqualsIgnoreCase(EnumStr, N.ToString())) return true;
            }
        }
        // 3) FName / FString로 카테고리를 들고있는 경우
        else if (FNameProperty* NP = CastField<FNameProperty>(P))
        {
            const FName Val = NP->GetPropertyValue_InContainer(Obj);
            for (const FName& N : AllowedNames)
            {
                if (Val.IsEqual(N, ENameCase::IgnoreCase)) return true;
            }
        }
        else if (FStrProperty* SP = CastField<FStrProperty>(P))
        {
            const FString Val = SP->GetPropertyValue_InContainer(Obj);
            for (const FName& N : AllowedNames)
            {
                if (EqualsIgnoreCase(Val, N.ToString())) return true;
            }
        }
    }
    return false;
}

// 불리언 플래그(bIsConsumable / bConsumable / bQuestItem / bIsSkill ...) 탐색
static bool MatchAnyBoolFlags(const UObject* Obj, const TArray<const TCHAR*>& Names)
{
    if (!Obj) return false;
    for (const TCHAR* PropName : Names)
    {
        if (FProperty* P = Obj->GetClass()->FindPropertyByName(PropName))
        {
            if (FBoolProperty* BP = CastField<FBoolProperty>(P))
            {
                if (BP->GetPropertyValue_InContainer(Obj)) return true;
            }
        }
    }
    return false;
}

bool UQuickSlotManager::IsAllowedForQuickslot(const UInventoryItem* Item) const
{
    if (!Item) return false;

    // 허용 목록을 "문자열 이름"으로 구성
    TArray<FName> Allowed;
    if (bAllowConsumables) Allowed.Add(TEXT("Consumable"));
    if (bAllowQuestItems)  Allowed.Add(TEXT("Quest"));
    if (bAllowSkills)      Allowed.Add(TEXT("Skill"));

    // 1) Enum/Name/String 기반 분류 시도 (가장 일반적인 케이스)
    for (const TCHAR* Prop : { TEXT("ItemType"), TEXT("Type"), TEXT("Category") })
    {
        if (MatchEnumLikeCategory(Item, Prop, Allowed))
        {
            return true;
        }
    }

    // 2) 불리언 플래그 기반 분류 시도 (bIsConsumable / bConsumable / bQuestItem / bIsQuest / bIsSkill ...)
    if (bAllowConsumables && MatchAnyBoolFlags(Item, { TEXT("bIsConsumable"), TEXT("bConsumable") })) return true;
    if (bAllowQuestItems && MatchAnyBoolFlags(Item, { TEXT("bQuestItem"), TEXT("bIsQuest"), TEXT("bQuest") })) return true;
    if (bAllowSkills && MatchAnyBoolFlags(Item, { TEXT("bIsSkill"), TEXT("bSkill") })) return true;

    // 3) 폴백: 소비 아이템은 보통 스택형 → 스택이면 "소비"로 간주(선택)
    if (bAllowConsumables && Item->IsStackable())
    {
        return true;
    }

    // 전부 실패 → 허용 불가
    return false;
}

int32 UQuickSlotManager::FindSlotByItemId(FName ItemId) const
{
    if (ItemId.IsNone()) return INDEX_NONE;
    for (int32 i = 0; i < Slots.Num(); ++i)
    {
        const FQuickSlotEntry& E = Slots[i];
        if (E.Inventory.IsValid() && E.ItemId == ItemId)
        {
            return i;
        }
    }
    return INDEX_NONE;
}

bool UQuickSlotManager::MoveSlot(int32 SourceIndex, int32 DestIndex)
{
    if (SourceIndex == DestIndex) return true;
    if (SourceIndex < 0 || DestIndex < 0 || SourceIndex >= NumSlots || DestIndex >= NumSlots) return false;

    FQuickSlotEntry& Src = Slots[SourceIndex];
    FQuickSlotEntry& Dst = Slots[DestIndex];

    // 목적지는 비어 있다고 가정(위젯 쪽에서만 호출). 안전장치:
    if (!Src.Inventory.IsValid()) return false;

    Dst = Src;
    Dst.SlotIndex = DestIndex;

    // 소스 비우기
    Src.Inventory = nullptr;
    Src.ItemInstanceId.Invalidate();
    Src.ItemId = NAME_None;

    // UI 갱신
    OnQuickSlotChanged.Broadcast(SourceIndex, ResolveItem(SourceIndex));
    OnQuickSlotChanged.Broadcast(DestIndex, ResolveItem(DestIndex));
    return true;
}

void UQuickSlotManager::AssignSkillToSlot(int32 QuickIndex, FName SkillId)
{
    if (QuickIndex < 0 || QuickIndex >= NumSlots) return;

    // 지금 든 무기의 스킬만 (다른 무기의 스킬은 그 무기를 들고 등록)
    if (const USkillManagerComponent* SkillMgr = GetSkillManager())
    {
        const FSkillRow* Row = SkillMgr->FindSkillRow(SkillId);
        if (Row && Row->AllowedClass != SkillMgr->GetJobClass())
        {
            OnQuickSlotChanged.Broadcast(QuickIndex, ResolveItem(QuickIndex));
            return;
        }
    }

    // 같은 스킬이 다른 슬롯에 있으면 제거
    if (!SkillId.IsNone())
    {
        for (int32 i = 0; i < SkillIdsPerSlot.Num(); ++i)
        {
            if (i == QuickIndex) continue;
            if (SkillIdsPerSlot[i] == SkillId)
            {
                SkillIdsPerSlot[i] = NAME_None;
            }
        }
    }
    SkillIdsPerSlot[QuickIndex] = SkillId;

    // 아이템 데이터 클리어 (상호 배타적이라면)
    FQuickSlotEntry& E = Slots[QuickIndex];
    E.Inventory = nullptr;
    E.ItemInstanceId.Invalidate();
    E.ItemId = NAME_None;

    // UI 갱신 (Item은 null이지만, UI가 GetSkillInSlot을 체크하도록 유도)
    OnQuickSlotChanged.Broadcast(QuickIndex, nullptr);
}

void UQuickSlotManager::ClearSkillFromSlot(int32 QuickIndex)
{
    if (QuickIndex < 0 || QuickIndex >= NumSlots) return;

    SkillIdsPerSlot[QuickIndex] = NAME_None;
    OnQuickSlotChanged.Broadcast(QuickIndex, nullptr);
}

FName UQuickSlotManager::GetSkillInSlot(int32 QuickIndex) const
{
    if (!SkillIdsPerSlot.IsValidIndex(QuickIndex)) return NAME_None;
    return SkillIdsPerSlot[QuickIndex];
}

bool UQuickSlotManager::IsSlotAssigned(int32 QuickIndex) const
{
    return Slots.IsValidIndex(QuickIndex) && !Slots[QuickIndex].ItemId.IsNone();
}



TArray<FQuickSlotSaveData> UQuickSlotManager::GetQuickSlotsForSave() const
{
    TArray<FQuickSlotSaveData> OutData;
    auto AddSet = [this, &OutData](EJobClass Tree, const TArray<FQuickSlotEntry>& InSlots, const TArray<FName>& InSkillIds)
    {
        for (int32 i = 0; i < NumSlots; ++i)
        {
            FQuickSlotSaveData Data;
            Data.SlotIndex = i;
            Data.Tree = Tree;
            // 스킬과 아이템은 한 칸에 하나만
            if (InSkillIds.IsValidIndex(i) && !InSkillIds[i].IsNone())
            {
                Data.SkillId = InSkillIds[i];
                OutData.Add(Data);
            }
            else if (InSlots.IsValidIndex(i) && !InSlots[i].ItemId.IsNone())
            {
                Data.ItemId = InSlots[i].ItemId;
                OutData.Add(Data);
            }
        }
    };

    EJobClass Tree = CurrentTree;
    if (Tree == EJobClass::None)
    {
        if (const USkillManagerComponent* SkillMgr = GetSkillManager())
        {
            Tree = SkillMgr->GetJobClass();
        }
    }
    AddSet(Tree, Slots, SkillIdsPerSlot);

    // 저장 내용이 순서 때문에 달라 보이지 않게 정해진 순서로
    TArray<EJobClass> Trees;
    StoredSets.GetKeys(Trees);
    Trees.Sort();
    for (const EJobClass Stored : Trees)
    {
        AddSet(Stored, StoredSets[Stored].Slots, StoredSets[Stored].SkillIds);
    }
    return OutData;
}

void UQuickSlotManager::RestoreQuickSlotsFromSave(const TArray<FQuickSlotSaveData>& InData, UInventoryComponent* InventoryComp, UEquipmentComponent* EquipComp)
{
    const USkillManagerComponent* SkillMgr = GetSkillManager();
    const EJobClass NowTree = SkillMgr ? SkillMgr->GetJobClass() : EJobClass::Defender;

    auto FillItem = [InventoryComp](FQuickSlotEntry& Entry, FName ItemId)
    {
        if (!InventoryComp) return;
        for (int32 i = 0; i < InventoryComp->GetSlotCount(); ++i)
        {
            const UInventoryItem* It = InventoryComp->GetItemAt(i);
            if (It && It->ItemId == ItemId)
            {
                Entry.Inventory = InventoryComp;
                Entry.ItemInstanceId = It->InstanceId;
                Entry.ItemId = ItemId;
                return;
            }
        }
    };

    TMap<EJobClass, FQuickSlotSet> Sets;
    auto GetSet = [this, &Sets](EJobClass Tree) -> FQuickSlotSet&
    {
        if (!Sets.Contains(Tree))
        {
            Sets.Add(Tree, MakeEmptySet());
        }
        return Sets[Tree];
    };
    GetSet(NowTree);

    const bool bLevelsKnown = SkillMgr && SkillMgr->GetSkillLevelMap().Num() > 0;

    // 1. 스킬 (옛 세이브는 무기 칸이 없으므로 스킬이 속한 무기로)
    for (const FQuickSlotSaveData& Data : InData)
    {
        if (Data.SlotIndex < 0 || Data.SlotIndex >= NumSlots || Data.SkillId.IsNone()) continue;
        EJobClass Tree = Data.Tree;
        if (Tree == EJobClass::None)
        {
            const FSkillRow* Row = SkillMgr ? SkillMgr->FindSkillRow(Data.SkillId) : nullptr;
            Tree = Row ? Row->AllowedClass : NowTree;
        }
        // 초기화된 트리의 스킬은 빼 둠 (레벨이 아직 복제되지 않았으면 목록이 비어 있으므로 그대로 둠)
        if (bLevelsKnown && SkillMgr->GetSkillLevel(Data.SkillId) <= 0) continue;
        GetSet(Tree).SkillIds[Data.SlotIndex] = Data.SkillId;
    }

    // 2. 아이템 (옛 세이브는 모든 무기의 빈 칸에)
    for (const FQuickSlotSaveData& Data : InData)
    {
        if (Data.SlotIndex < 0 || Data.SlotIndex >= NumSlots || Data.ItemId.IsNone()) continue;
        if (Data.Tree != EJobClass::None)
        {
            FillItem(GetSet(Data.Tree).Slots[Data.SlotIndex], Data.ItemId);
            continue;
        }
        for (TPair<EJobClass, FQuickSlotSet>& Pair : Sets)
        {
            if (Pair.Value.SkillIds[Data.SlotIndex].IsNone())
            {
                FillItem(Pair.Value.Slots[Data.SlotIndex], Data.ItemId);
            }
        }
    }

    // 3. 지금 무기의 것을 꺼내고 나머지는 보관
    Slots = Sets[NowTree].Slots;
    SkillIdsPerSlot = Sets[NowTree].SkillIds;
    Sets.Remove(NowTree);
    StoredSets = MoveTemp(Sets);
    CurrentTree = NowTree;
    EnsureInventoryObserved(InventoryComp);
    BroadcastAll();
}

#include "Skill/SkillManagerComponent.h"
#include "Core/NonGameplayTags.h"
#include "AbilitySystemComponent.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "Net/UnrealNetwork.h"
#include "Ability/GE_SkillEffects.h"
#include "Ability/NonAttributeSet.h"
#include "Character/NonCharacterBase.h"
#include "Equipment/EquipmentComponent.h"
#include "Inventory/InventoryItem.h"
#include "Core/NonUIManagerComponent.h"
#include "UI/InGameHUD.h"

namespace
{
    // 대검 트리의 기본 특성 (포인트 없이 1레벨)
    const FName RageTraitId(TEXT("Ber_P_Rage"));
}

void USkillManagerComponent::BeginPlay()
{
    Super::BeginPlay();

    // FastArray 컨테이너 소유자 재설정 (안전용)
    SkillLevels.Owner = this;

    // ASC 가 아직 안 들어왔으면, Owner 기준으로 자동으로 찾아본다.
    if (!ASC)
    {
        if (AActor* Owner = GetOwner())
        {
            // 1) 우선 Owner 자신에서 찾기 (캐릭터에 ASC 붙어있는 경우)
            ASC = Owner->FindComponentByClass<UAbilitySystemComponent>();

            // 2) Owner 가 Controller 인 경우 → Pawn 에서 찾기
            if (!ASC)
            {
                if (AController* Ctrl = Cast<AController>(Owner))
                {
                    if (APawn* Pawn = Ctrl->GetPawn())
                    {
                        ASC = Pawn->FindComponentByClass<UAbilitySystemComponent>();
                    }
                }
                // 3) Owner 가 Pawn 인 경우 → Controller 에서도 한 번 더 시도
                else if (APawn* Pawn = Cast<APawn>(Owner))
                {
                    if (AController* PawnCtrl = Pawn->GetController())
                    {
                        ASC = PawnCtrl->FindComponentByClass<UAbilitySystemComponent>();
                    }
                }
            }
        }
    }
}

// ===== FSkillLevelContainer =====
void FSkillLevelContainer::BroadcastAll()
{
    if (!Owner) return;
    for (const FSkillLevelEntry& E : Items)
    {
        Owner->OnSkillLevelChanged.Broadcast(E.SkillId, E.Level);
    }
    Owner->OnSkillPointsChanged.Broadcast(Owner->GetSkillPoints()); // 포인트는 찍은 레벨로 계산하므로 함께 바뀜
}

// ===== USkillManagerComponent =====
USkillManagerComponent::USkillManagerComponent()
{
    SetIsReplicatedByDefault(true);
    SkillLevels.Owner = this; //  FastArray 컨테이너에 소유자 연결
}

void USkillManagerComponent::GetLifetimeReplicatedProps(
    TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    DOREPLIFETIME(USkillManagerComponent, JobClass);
    DOREPLIFETIME(USkillManagerComponent, BonusSkillPoints);
    DOREPLIFETIME(USkillManagerComponent, SkillLevels);
    DOREPLIFETIME(USkillManagerComponent, bIsRageActive);
    DOREPLIFETIME_CONDITION(USkillManagerComponent, SkillSpecEntries, COND_OwnerOnly);
}

FName USkillManagerComponent::FindSkillIdBySpecHandle(const FGameplayAbilitySpecHandle& Handle) const
{
    for (const FSkillSpecEntry& Entry : SkillSpecEntries)
    {
        if (Entry.Handle == Handle)
        {
            return Entry.SkillId;
        }
    }
    return NAME_None;
}

FGameplayAbilitySpecHandle USkillManagerComponent::FindSpecHandleForSkill(FName SkillId) const
{
    for (const FSkillSpecEntry& Entry : SkillSpecEntries)
    {
        if (Entry.SkillId == SkillId)
        {
            return Entry.Handle;
        }
    }
    return FGameplayAbilitySpecHandle();
}

void USkillManagerComponent::OnRep_JobClass()
{
    UE_LOG(LogTemp, Verbose, TEXT("[JobTrace] %s OnRep_JobClass -> %d (NetMode %d)"),
           *GetNameSafe(GetOwner()), (int32)JobClass, GetOwner() ? (int32)GetOwner()->GetNetMode() : -1);
    // [Fix] 클라이언트에서도 DataAsset을 설정해야 함 (안 그러면 UI가 아무것도 못 그림)
    if (USkillDataAsset* const* Found = DefaultDataAssets.Find(JobClass))
    {
        DataAsset = *Found;
    }
    else
    {
    }

    // 이전 무기 버프 아이콘 정리 (내 화면)
    if (LastSeenTree != JobClass)
    {
        const APawn* OwnerPawn = Cast<APawn>(GetOwner());
        USkillDataAsset* const* OldData = DefaultDataAssets.Find(LastSeenTree);
        if (OwnerPawn && OwnerPawn->IsLocallyControlled() && OldData && *OldData)
        {
            if (UNonUIManagerComponent* UIMgr = GetOwner()->FindComponentByClass<UNonUIManagerComponent>())
            {
                if (UInGameHUD* HUD = UIMgr->GetInGameHUD())
                {
                    for (const FSkillRow& Row : (*OldData)->SkillList)
                    {
                        if (Row.Buff.bHasBuff)
                        {
                            HUD->RemoveBuff(Row.Id);
                        }
                    }
                }
            }
        }
        LastSeenTree = JobClass;
    }

    OnJobChanged.Broadcast(JobClass);
    OnSkillPointsChanged.Broadcast(GetSkillPoints());
}

void USkillManagerComponent::OnRep_BonusSkillPoints()
{
    OnSkillPointsChanged.Broadcast(GetSkillPoints());
}

void USkillManagerComponent::OnCharacterLevelChanged(const FOnAttributeChangeData& Data)
{
    OnSkillPointsChanged.Broadcast(GetSkillPoints());
}

int32 USkillManagerComponent::GetCharacterLevel() const
{
    if (const ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwner()))
    {
        if (const UNonAttributeSet* AS = Char->GetAttributeSet())
        {
            return FMath::Max(1, FMath::RoundToInt(AS->GetLevel()));
        }
    }
    return 1;
}

const FSkillRow* USkillManagerComponent::FindSkillRow(FName SkillId) const
{
    if (SkillId.IsNone())
    {
        return nullptr;
    }
    if (DataAsset)
    {
        if (const FSkillRow* Row = DataAsset->Skills.Find(SkillId))
        {
            return Row;
        }
    }
    for (const TPair<EJobClass, USkillDataAsset*>& Pair : DefaultDataAssets)
    {
        if (Pair.Value && Pair.Value != DataAsset)
        {
            if (const FSkillRow* Row = Pair.Value->Skills.Find(SkillId))
            {
                return Row;
            }
        }
    }
    return nullptr;
}

bool USkillManagerComponent::HasTreeData(EJobClass Tree) const
{
    USkillDataAsset* const* Found = DefaultDataAssets.Find(Tree);
    return Found && *Found && (*Found)->Skills.Num() > 0;
}

int32 USkillManagerComponent::GetSpentPoints(EJobClass Tree) const
{
    int32 Spent = 0;
    for (const FSkillLevelEntry& E : SkillLevels.Items)
    {
        const FSkillRow* Row = FindSkillRow(E.SkillId);
        if (Row && Row->AllowedClass == Tree)
        {
            Spent += (E.SkillId == RageTraitId) ? FMath::Max(0, E.Level - 1) : E.Level;
        }
    }
    return Spent;
}

int32 USkillManagerComponent::GetSkillPointsForTree(EJobClass Tree) const
{
    return FMath::Max(0, GetTotalSkillPointsForLevel(GetCharacterLevel()) + BonusSkillPoints - GetSpentPoints(Tree));
}

EJobClass USkillManagerComponent::GetTreeForWeaponType(EWeaponType Type)
{
    switch (Type)
    {
    case EWeaponType::Sword:
    case EWeaponType::SwordShield: return EJobClass::Defender;
    case EWeaponType::GreatSword:  return EJobClass::Berserker;
    case EWeaponType::Staff:       return EJobClass::Cleric; // 석장. 부적(Talisman)이 생기면 Sorcerer
    default:                       return EJobClass::None;
    }
}

FText USkillManagerComponent::GetTreeDisplayName(EJobClass Tree)
{
    switch (Tree)
    {
    case EJobClass::Defender:  return NSLOCTEXT("SkillTree", "Shield", "방패");
    case EJobClass::Berserker: return NSLOCTEXT("SkillTree", "GreatSword", "대검");
    case EJobClass::Cleric:    return NSLOCTEXT("SkillTree", "Staff", "석장");
    case EJobClass::Sorcerer:  return NSLOCTEXT("SkillTree", "Talisman", "부적");
    default:                   return FText::GetEmpty();
    }
}

void USkillManagerComponent::UpdateTreeFromEquipment()
{
    if (!GetOwner() || !GetOwner()->HasAuthority())
    {
        return;
    }
    const UEquipmentComponent* Equip = GetOwner()->FindComponentByClass<UEquipmentComponent>();
    const UInventoryItem* Main = Equip ? Equip->GetEquippedItemBySlot(EEquipmentSlot::WeaponMain) : nullptr;
    const EJobClass Tree = Main ? GetTreeForWeaponType(Main->CachedRow.WeaponType) : EJobClass::None;
    if (Tree != EJobClass::None)
    {
        SetJobClass(Tree);
    }
}

void USkillManagerComponent::SetJobClass(EJobClass InJob)
{
    UE_LOG(LogTemp, Verbose, TEXT("[JobTrace] %s SetJobClass %d -> %d (NetMode %d)"),
           *GetNameSafe(GetOwner()), (int32)JobClass, (int32)InJob, GetOwner() ? (int32)GetOwner()->GetNetMode() : -1);
    if (JobClass != InJob)
    {
        const bool bAuthority = GetOwner() && GetOwner()->HasAuthority();
        if (bAuthority)
        {
            // 이전 무기 전용 상태 정리 (분노와 그 버프, 연계 대기)
            if (JobClass == EJobClass::Berserker)
            {
                DeactivateRageState();
                CurrentRageHitCount = 0;
            }
            ForceClearAllCombos();

            // 내가 건 이전 무기의 버프 해제 (철벽 자세 등)
            if (ASC)
            {
                if (USkillDataAsset* const* OldData = DefaultDataAssets.Find(JobClass))
                {
                    if (*OldData)
                    {
                        for (const FSkillRow& Row : (*OldData)->SkillList)
                        {
                            if (Row.Buff.bHasBuff && Row.Buff.BuffEffect)
                            {
                                ASC->RemoveActiveGameplayEffectBySourceEffect(Row.Buff.BuffEffect, ASC);
                            }
                        }
                    }
                }
            }
        }

        JobClass = InJob;

        if (bAuthority)
        {
            if (ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwner()))
            {
                Char->DefaultJobClass = InJob; // 파티 아이콘 등에 쓰는 값 (복제)
            }
        }

        // Job 바뀔 때, DataAsset도 기본 매핑 있으면 같이 교체
        if (USkillDataAsset* const* Found = DefaultDataAssets.Find(JobClass))
        {
            DataAsset = *Found;
        }
        
        if (bAuthority)
        {
            RefreshPassives();
        }

        // 서버에서도 델리게이트 발동 (Local Server UI 등)
        OnRep_JobClass();
    }
}

void USkillManagerComponent::ServerSetJobClass_Implementation(EJobClass NewJob)
{
    SetJobClass(NewJob);
}

void USkillManagerComponent::Init(EJobClass InClass, USkillDataAsset* InData, UAbilitySystemComponent* InASC)
{
    UE_LOG(LogTemp, Verbose, TEXT("[JobTrace] %s SkillMgr Init %d -> %d (NetMode %d)"),
           *GetNameSafe(GetOwner()), (int32)JobClass, (int32)InClass, GetOwner() ? (int32)GetOwner()->GetNetMode() : -1);
    JobClass = InClass;
    ASC = InASC;
    SkillLevels.Owner = this;

    if (InData)
    {
        // 캐릭터 쪽에서 직접 DataAsset 넘겨줄 경우
        DataAsset = InData;
    }
    else
    {
        // 안 넘겨줬으면 JobClass 기준으로 DefaultDataAssets에서 자동 선택
        if (USkillDataAsset* const* Found = DefaultDataAssets.Find(JobClass))
        {
            DataAsset = *Found;
        }
    }

    // 대검 트리의 기본 특성 '분노'(Ber_P_Rage)는 누구나 1레벨 (대검을 들었을 때만 작동)
    if (GetOwner() && GetOwner()->HasAuthority())
    {
        SkillLevels.SetLevel(RageTraitId, FMath::Max(1, SkillLevels.GetLevel(RageTraitId)));
    }

    // 레벨이 바뀌면 받은 포인트가 바뀜
    if (ASC && !bLevelDelegateBound)
    {
        bLevelDelegateBound = true;
        ASC->GetGameplayAttributeValueChangeDelegate(UNonAttributeSet::GetLevelAttribute())
            .AddUObject(this, &USkillManagerComponent::OnCharacterLevelChanged);
    }

    // 🌟 [GAS 태그 연동] State.Rage 태그 부여/제거를 실시간 감청하여 HUD 버프창 및 퀵슬롯 동기화
    if (ASC)
    {
        static const FGameplayTag RageTag = NonTags::State_Rage.GetTag();
        ASC->RegisterGameplayTagEvent(RageTag, EGameplayTagEventType::NewOrRemoved)
           .AddUObject(this, &USkillManagerComponent::OnRageTagChanged);
    }
}

void USkillManagerComponent::AddSkillPoints(int32 Delta)
{
    if (!GetOwner() || !GetOwner()->HasAuthority()) return;
    RestoreBonusSkillPoints(BonusSkillPoints + Delta);
}

void USkillManagerComponent::RestoreBonusSkillPoints(int32 InBonus)
{
    if (!GetOwner() || !GetOwner()->HasAuthority()) return;
    BonusSkillPoints = FMath::Clamp(InBonus, 0, MaxBonusSkillPoints);
    OnSkillPointsChanged.Broadcast(GetSkillPoints());
}

void USkillManagerComponent::RefreshPassives()
{
    if (!ASC || !GetOwner() || !GetOwner()->HasAuthority())
    {
        return;
    }
    for (TPair<FName, FActiveGameplayEffectHandle>& Pair : ActivePassiveHandles)
    {
        if (Pair.Value.IsValid())
        {
            ASC->RemoveActiveGameplayEffect(Pair.Value);
        }
    }
    ActivePassiveHandles.Empty();

    for (const FSkillLevelEntry& E : SkillLevels.Items)
    {
        const FSkillRow* Row = FindSkillRow(E.SkillId);
        if (Row && E.Level > 0 && Row->Type == ESkillType::Passive && Row->AllowedClass == JobClass)
        {
            ApplyPassive_ApplyOrStack(E.SkillId, *Row, E.Level);
        }
    }

    // 최대 체력 패시브가 꺼졌으면 HP를 새 최대치로 자름
    const float MaxHP = ASC->GetNumericAttribute(UNonAttributeSet::GetMaxHPAttribute());
    if (MaxHP > 0.f && ASC->GetNumericAttribute(UNonAttributeSet::GetHPAttribute()) > MaxHP)
    {
        ASC->SetNumericAttributeBase(UNonAttributeSet::GetHPAttribute(), MaxHP);
    }
}

int32 USkillManagerComponent::GetSkillLevel(FName SkillId) const
{
    return SkillLevels.GetLevel(SkillId);
}

// 스킬 쿨타임 확인
bool USkillManagerComponent::IsOnCooldown(FName SkillId, float& OutRemaining) const
{
    OutRemaining = 0.f;

    // 1) 쿨타임 태그 (서버가 GameplayEffect로 적용 -> 본인에게 복제). 서버 판정은 이 값을 기준으로 함
    if (ASC && DataAsset)
    {
        if (const FSkillRow* Row = FindSkillRow(SkillId))
        {
            const FGameplayTag CdTag = GetSkillCooldownTag(*Row);
            if (CdTag.IsValid() && ASC->HasMatchingGameplayTag(CdTag))
            {
                const FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyOwningTags(FGameplayTagContainer(CdTag));
                float MaxRemaining = 0.f;
                for (const float R : ASC->GetActiveEffectsTimeRemaining(Query))
                {
                    MaxRemaining = FMath::Max(MaxRemaining, R);
                }
                if (MaxRemaining > 0.f)
                {
                    OutRemaining = MaxRemaining;
                    return true;
                }
            }
        }
    }

    // 2) 로컬 시간표 (클라이언트가 누른 즉시 UI에 쿨타임을 보여 주기 위한 보조)
    const float* EndPtr = CooldownEndTimes.Find(SkillId);
    if (!EndPtr)
        return false;

    const UWorld* World = GetWorld();
    if (!World)
        return false;

    const float Now = World->GetTimeSeconds();
    const float Remaining = *EndPtr - Now;

    if (Remaining <= 0.f)
        return false;

    OutRemaining = Remaining;
    return true;
}

bool USkillManagerComponent::CanLevelUp(FName SkillId, FString& OutWhy) const
{
    bool bResult = false;

    if (!DataAsset) { OutWhy = TEXT("No DataAsset"); }
    else if (const FSkillRow* Row = FindSkillRow(SkillId))
    {
        // 들고 있지 않은 무기의 트리도 찍을 수 있다. 전투 중에는 찍기 금지
        const ANonCharacterBase* OwnerChar = Cast<ANonCharacterBase>(GetOwner());
        if (OwnerChar && OwnerChar->IsInCombat()) { OutWhy = TEXT("전투 중에는 스킬을 찍을 수 없습니다"); }
        else
        {
            // 선행 스킬 체크
            if (!Row->Prerequisite.PrerequisiteSkillId.IsNone())
            {
                const int32 PreLevel = SkillLevels.GetLevel(Row->Prerequisite.PrerequisiteSkillId);
                if (PreLevel < Row->Prerequisite.PrerequisiteSkillLevel)
                {
                    OutWhy = FString::Printf(TEXT("Need %s Lv.%d"), *Row->Prerequisite.PrerequisiteSkillId.ToString(), Row->Prerequisite.PrerequisiteSkillLevel);
                    return false;
                }
            }

            const int32 Cur = SkillLevels.GetLevel(SkillId);
            if (Cur >= Row->MaxLevel) { OutWhy = TEXT("Max level"); }
            else if (GetSkillPointsForTree(Row->AllowedClass) <= 0) { OutWhy = TEXT("No Skill Points"); }
            else
            {
                // 🔒 요구 캐릭터 레벨 검사 (레벨별 요구치 우선)
                const int32 NextLv = Cur + 1;
                const int32 NextLvIdx = NextLv - 1;
                int32 RequiredCharLevel = Row->RequiredCharacterLevel;
                if (Row->RequiredCharacterLevelPerLevel.IsValidIndex(NextLvIdx))
                {
                    RequiredCharLevel = Row->RequiredCharacterLevelPerLevel[NextLvIdx];
                }

                int32 CurrentCharLevel = 1;
                if (ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwner()))
                {
                    if (const UNonAttributeSet* AS = Char->GetAttributeSet())
                    {
                        CurrentCharLevel = FMath::RoundToInt(AS->GetLevel());
                    }
                }

                if (CurrentCharLevel < RequiredCharLevel)
                {
                    OutWhy = FString::Printf(TEXT("Need Character Lv.%d (Current: %d)"), RequiredCharLevel, CurrentCharLevel);
                    return false;
                }

                OutWhy.Reset();
                bResult = true;
            }
        }
    }
    else
    {
        OutWhy = TEXT("No Skill Row");
    }
    return bResult;
}

bool USkillManagerComponent::TryLearnOrLevelUp(FName SkillId)
{
    if (!GetOwner()) return false;

    FString Why;
    if (!CanLevelUp(SkillId, Why))
    {
        UE_LOG(LogTemp, Warning, TEXT("[SkillUpgrade] Can't upgrade skill %s: %s"), *SkillId.ToString(), *Why);
        if (GEngine)
        {
            GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Red, FString::Printf(TEXT("Can't upgrade skill %s: %s"), *SkillId.ToString(), *Why));
        }
        return false;
    }

    if (GetOwner()->HasAuthority())
    {
        // 서버: 바로 처리
        Server_TryLearnOrLevelUp_Implementation(SkillId);
        return true;
    }

    // 클라면 서버 RPC
    Server_TryLearnOrLevelUp(SkillId);
    return true;
}

void USkillManagerComponent::Server_TryLearnOrLevelUp_Implementation(FName SkillId)
{
    if (!DataAsset) return;

    FString Why;
    if (!CanLevelUp(SkillId, Why)) return;

    const FSkillRow* Row = FindSkillRow(SkillId);
    if (!Row) return;

    // 레벨 증가 (남은 포인트는 찍은 레벨로 계산되므로 따로 빼지 않음)
    int32 Cur = SkillLevels.GetLevel(SkillId);
    Cur = FMath::Clamp(Cur + 1, 1, Row->MaxLevel);
    SkillLevels.SetLevel(SkillId, Cur);  // FastArray 수정(자동 Dirty)

    // 액티브/패시브 실제 적용
    if (Row->Type == ESkillType::Active)  ApplyActive_GiveOrUpdate(*Row, Cur);
    else                                   ApplyPassive_ApplyOrStack(SkillId, *Row, Cur);

    // UI용 브로드캐스트
    OnSkillPointsChanged.Broadcast(GetSkillPoints());
    OnSkillLevelChanged.Broadcast(SkillId, Cur);
}

bool USkillManagerComponent::TryActivateSkill(FName SkillId)
{
    if (!GetOwner()) return false;

    // 설계서 3.7 확정: 납도 상태에서 스킬 키 입력 시 발도 모션만 재생 (스킬은 발도 완료 후 재입력해야 실행)
    if (ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwner()))
    {
        if (Char->TryAutoDrawWeapon())
        {
            return false;
        }
    }

    // 발동 경로는 하나: 이 스킬의 어빌리티 등록 핸들로 발동 (LocalPredicted)
    //  - 클라이언트: 즉시 로컬 실행(예측) + 엔진이 서버에 발동 요청을 보냄
    //  - 서버: GA_SkillBase::CanActivateAbility에서 쿨타임·비용·연계 조건을 다시 검사한 뒤 실행
    return DoActivateSkillLogic(SkillId);
}

bool USkillManagerComponent::CanActivateSkillNow(FName SkillId) const
{
    if (!DataAsset || !ASC || SkillId.IsNone())
    {
        return false;
    }

    const FSkillRow* Row = FindSkillRow(SkillId);
    if (!Row || Row->Type != ESkillType::Active)
    {
        return false;
    }

    // 1. 레벨 미습득 시 false
    if (GetSkillLevel(SkillId) <= 0)
    {
        return false;
    }

    // 2. 쿨타임 중이면 false
    float Remaining = 0.f;
    if (IsOnCooldown(SkillId, Remaining))
    {
        return false;
    }

    // 3. 연계 전용 스킬 조건 (State.Combo.Ready 태그 미보유 시 false -> UI 회색 처리!)
    if (Row->Combo.bIsComboOnlySkill)
    {
        FGameplayTag ReadyTag = NonTags::State_Combo_Ready.GetTag();
        if (!ASC->HasMatchingGameplayTag(ReadyTag))
        {
            return false;
        }
    }

    // 4. 분노 전용 스킬 조건 (State.Rage 미보유 시 false -> UI 회색 처리!)
    if (Row->Combo.bRequiresRageState)
    {
        static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
        if (!ASC->HasMatchingGameplayTag(RageStateTag))
        {
            return false;
        }
    }

    // 5. 🛡️ [직업별 무기 장착 필수 태그 검사 - 버서커, 디펜더, 메이지 등 모든 직업 자동 지원!]
    if (Row->Combat.AbilityClass)
    {
        if (const UGameplayAbility* CDO = Row->Combat.AbilityClass->GetDefaultObject<UGameplayAbility>())
        {
            // 스킬에 요구되는 무기 장착 태그(예: State.Armed.GreatSword) 및 차단 태그 검사
            if (!CDO->DoesAbilitySatisfyTagRequirements(*ASC))
            {
                return false; // 필수 태그 미보유 시 시전 불가 & UI 회색 처리!
            }
        }
    }

    // 6. 자원 부족 시 false
    const float Cost = GetSkillCost(*Row, GetSkillLevel(SkillId));
    if (Cost > 0.f)
    {
        FGameplayAttribute CostAttr;
        if (Row->Cost.CostType == ESkillCostType::SP) CostAttr = UNonAttributeSet::GetSPAttribute();
        else if (Row->Cost.CostType == ESkillCostType::MP) CostAttr = UNonAttributeSet::GetMPAttribute();
        else if (Row->Cost.CostType == ESkillCostType::HP) CostAttr = UNonAttributeSet::GetHPAttribute();

        if (CostAttr.IsValid())
        {
            const float CurrentVal = ASC->GetNumericAttribute(CostAttr);
            // 설계서 3.1: 체력(HP) 소모 스킬은 HP 1 미만으로 내리지 않으므로 현재 HP가 1 이하이면 사용 불가
            if (CurrentVal < Cost || (Row->Cost.CostType == ESkillCostType::HP && CurrentVal <= 1.0f))
            {
                return false;
            }
        }
    }

    return true;
}

bool USkillManagerComponent::IsComboSkillRow(const FSkillRow& Row)
{
    return !Row.Combo.NextComboSkillId.IsNone() || Row.Combo.bIsComboOnlySkill;
}

bool USkillManagerComponent::CheckSkillUsable(FName SkillId, bool bShowMessage) const
{
    if (!DataAsset || !ASC)
    {
        return false;
    }

    const FSkillRow* Row = FindSkillRow(SkillId);
    if (!Row || Row->Type != ESkillType::Active)
    {
        return false;
    }

    const int32 Level = GetSkillLevel(SkillId);
    if (Level <= 0)
    {
        if (bShowMessage && GEngine) GEngine->AddOnScreenDebugMessage(-1, 3.f, FColor::Red, FString::Printf(TEXT("⚠️ [%s] 스킬 미습득 (Level: 0)"), *SkillId.ToString()));
        return false;
    }

    // 서버가 원격 플레이어 요청을 검사할 때는 쿨타임 끝 0.15초를 허용
    // (클라이언트는 예측 발동 시점에 쿨타임을 시작해서 서버보다 반 왕복만큼 먼저 끝남 -> 끝나자마자 누르면 서버가 거절해 스킬이 끊김)
    const APawn* OwnerPawn = Cast<APawn>(GetOwner());
    const bool bServerCheckingRemote = GetOwner() && GetOwner()->HasAuthority() && !(OwnerPawn && OwnerPawn->IsLocallyControlled());
    const float CooldownGrace = bServerCheckingRemote ? 0.15f : 0.f;
    float Remaining = 0.f;
    if (IsOnCooldown(SkillId, Remaining) && Remaining > CooldownGrace)
    {
        if (bShowMessage && GEngine) GEngine->AddOnScreenDebugMessage(-1, 3.f, FColor::Orange, FString::Printf(TEXT("⚠️ [%s] 쿨타임 중 (%.1f초)"), *SkillId.ToString(), Remaining));
        return false;
    }

    // 연계 전용 스킬: 콤보 맵에 있거나 State.Combo.Ready 태그가 있을 때만
    if (Row->Combo.bIsComboOnlySkill)
    {
        bool bHasValidCombo = false;
        for (const auto& Pair : ActiveComboChains)
        {
            if (Pair.Value == SkillId)
            {
                bHasValidCombo = true;
                break;
            }
        }
        const bool bHasReadyTag = ASC->HasMatchingGameplayTag(NonTags::State_Combo_Ready.GetTag());
        if (!bHasValidCombo && !bHasReadyTag)
        {
            if (bShowMessage && GEngine) GEngine->AddOnScreenDebugMessage(-1, 2.5f, FColor::Red, FString::Printf(TEXT("⚠️ [%s] 연계 콤보 상태에서만 사용 가능!"), *Row->DisplayName.ToString()));
            return false;
        }
    }

    // 분노 전용 스킬
    if (Row->Combo.bRequiresRageState && !ASC->HasMatchingGameplayTag(NonTags::State_Rage.GetTag()))
    {
        if (bShowMessage && GEngine) GEngine->AddOnScreenDebugMessage(-1, 2.5f, FColor::Red, FString::Printf(TEXT("⚠️ [%s] 분노 상태에서만 사용 가능!"), *Row->DisplayName.ToString()));
        return false;
    }

    // 자원 (SP / MP / HP). 설계서 3.1: HP 소모 스킬은 HP 1 이하이면 사용 불가
    const float CostVal = GetSkillCost(*Row, Level);
    if (CostVal > 0.f)
    {
        FGameplayAttribute CostAttr;
        FString CostName = TEXT("자원");
        if (Row->Cost.CostType == ESkillCostType::SP) { CostAttr = UNonAttributeSet::GetSPAttribute(); CostName = TEXT("기력"); }
        else if (Row->Cost.CostType == ESkillCostType::MP) { CostAttr = UNonAttributeSet::GetMPAttribute(); CostName = TEXT("도력"); }
        else if (Row->Cost.CostType == ESkillCostType::HP) { CostAttr = UNonAttributeSet::GetHPAttribute(); CostName = TEXT("체력"); }

        if (CostAttr.IsValid())
        {
            const float CurrentVal = ASC->GetNumericAttribute(CostAttr);
            if (CurrentVal < CostVal || (Row->Cost.CostType == ESkillCostType::HP && CurrentVal <= 1.0f))
            {
                if (bShowMessage && GEngine) GEngine->AddOnScreenDebugMessage(-1, 2.5f, FColor::Red, FString::Printf(TEXT("⚠️ %s이 부족합니다! (필요: %.0f)"), *CostName, CostVal));
                return false;
            }
        }
    }
    return true;
}

bool USkillManagerComponent::IsBlockedByActiveSkill(FName SkillId, const FGameplayAbilitySpecHandle& SkillHandle) const
{
    if (!ASC || !DataAsset)
    {
        return false;
    }
    const FSkillRow* Row = FindSkillRow(SkillId);
    if (!Row || IsComboSkillRow(*Row))
    {
        return false; // 연계 스킬은 실행 중인 스킬을 끊고 시작 (클라이언트가 먼저 취소 요청을 보냄)
    }
    // 단발 스킬: 같은 스킬이나 같은 GA 클래스를 쓰는 스킬이 실행 중이면 중복 시전 방지
    for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
    {
        if (!Spec.Ability || !Spec.IsActive())
        {
            continue;
        }
        const bool bSameSkill = (Spec.Handle == SkillHandle);
        const bool bSameClass = Row->Combat.AbilityClass && Spec.Ability->GetClass() == Row->Combat.AbilityClass;
        if (bSameSkill || bSameClass)
        {
            return true;
        }
    }
    return false;
}

bool USkillManagerComponent::DoActivateSkillLogic(FName SkillId)
{
    if (!DataAsset || !ASC)
    {
        return false;
    }
    const FSkillRow* Row = FindSkillRow(SkillId);
    if (!Row || Row->Type != ESkillType::Active)
    {
        return false;
    }

    // 1) 누른 쪽에서 먼저 검사 (화면 메시지 표시). 서버는 GA_SkillBase::CanActivateAbility에서 다시 검사
    if (!CheckSkillUsable(SkillId, true))
    {
        return false;
    }

    // 2) 이 스킬 전용 어빌리티 등록
    const FGameplayAbilitySpecHandle SkillHandle = FindSpecHandleForSkill(SkillId);
    if (!SkillHandle.IsValid())
    {
        UE_LOG(LogTemp, Warning, TEXT("⚠️ [SkillManager] '%s' 어빌리티 등록 없음 (스킬을 배웠는지, 클라이언트라면 등록 목록이 복제됐는지 확인)"), *SkillId.ToString());
        return false;
    }

    // 3) 실행 중인 스킬과의 관계
    //  - 단발 스킬: 같은 스킬/같은 GA 클래스가 실행 중이면 중복 시전 방지
    //  - 연계 스킬: 실행 중인 같은 GA 클래스 스킬을 먼저 취소. 클라이언트에서 취소하면 서버에도 취소가 전달되고,
    //    이어서 보내는 발동 요청보다 먼저 도착하므로(같은 컴포넌트의 신뢰성 RPC 순서) 서버도 같은 순서로 처리됨
    if (IsBlockedByActiveSkill(SkillId, SkillHandle))
    {
        return false;
    }
    if (IsComboSkillRow(*Row))
    {
        TArray<FGameplayAbilitySpecHandle> HandlesToCancel;
        for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
        {
            if (!Spec.Ability || !Spec.IsActive())
            {
                continue;
            }
            const bool bSameSkill = (Spec.Handle == SkillHandle);
            const bool bSameClass = Row->Combat.AbilityClass && Spec.Ability->GetClass() == Row->Combat.AbilityClass;
            if (bSameSkill || bSameClass)
            {
                HandlesToCancel.Add(Spec.Handle);
            }
        }
        for (const FGameplayAbilitySpecHandle& CancelHandle : HandlesToCancel)
        {
            ASC->CancelAbilityHandle(CancelHandle);
        }
    }

    // 4) 발동 (LocalPredicted: 클라이언트는 즉시 실행 + 서버에 요청). 발동 후 처리는 GA가 OnSkillActivated로 호출
    const bool bActivated = ASC->TryActivateAbility(SkillHandle);
    if (!bActivated)
    {
        UE_LOG(LogTemp, Warning, TEXT("⚠️ [SkillManager] '%s' 발동 실패 (%s)"), *SkillId.ToString(), *GetNameSafe(Row->Combat.AbilityClass));
    }
    return bActivated;
}

void USkillManagerComponent::OnSkillActivated(FName SkillId)
{
    // GA가 실제로 시작될 때 서버와 본인 클라이언트 양쪽에서 호출됨
    if (!DataAsset || !ASC)
    {
        return;
    }
    const FSkillRow* Row = FindSkillRow(SkillId);
    if (!Row)
    {
        return;
    }
    const int32 Level = GetSkillLevel(SkillId);

    // [New] 연계 스킬로 정상 발동되었으면 이전 부모 스킬의 콤보 창을 안전하게 청소
    TArray<FName> ExpiredParents;
    for (const auto& ChainPair : ActiveComboChains)
    {
        if (ChainPair.Value == SkillId)
        {
            ExpiredParents.Add(ChainPair.Key);
        }
    }
    for (const FName& ParentId : ExpiredParents)
    {
        ClearComboReadyTag(ParentId);
    }

    // ── ⏳ [AnimNotify 연동] 연계 스킬 정보 대기 등록 (ANS_ComboWindow 노티파이가 열어줄 때까지 보관) ──
    if (!Row->Combo.NextComboSkillId.IsNone() && Row->Combo.ComboWindowDuration > 0.f && GetSkillLevel(Row->Combo.NextComboSkillId) > 0)
    {
        PendingComboBaseSkillId = SkillId;
        PendingComboNextSkillId = Row->Combo.NextComboSkillId;
        PendingComboDuration = Row->Combo.ComboWindowDuration;
    }
    else
    {
        PendingComboBaseSkillId = NAME_None;
        PendingComboNextSkillId = NAME_None;
        PendingComboDuration = 0.f;
    }

    // === 쿨타임 시작 ===
    // 서버: 쿨타임 GameplayEffect(스킬별 쿨타임 태그) 적용 -> 서버 판정 기준, 본인에게 복제
    // 서버·클라이언트 공통: 로컬 시간표 + UI 알림 (클라이언트가 누른 즉시 쿨타임 표시)
    const float Duration = GetSkillCooldownDuration(*Row, Level);

    if (Duration > 0.f)
    {
        if (GetOwner() && GetOwner()->HasAuthority())
        {
            const FGameplayTag CdTag = GetSkillCooldownTag(*Row);
            if (CdTag.IsValid())
            {
                FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
                Ctx.AddInstigator(GetOwner(), GetOwner());
                FGameplayEffectSpecHandle CdSpec = ASC->MakeOutgoingSpec(UGE_SkillCooldown::StaticClass(), Level, Ctx);
                if (CdSpec.IsValid())
                {
                    CdSpec.Data->SetSetByCallerMagnitude(NonSkillEffects::CooldownDataName, Duration);
                    CdSpec.Data->DynamicGrantedTags.AddTag(CdTag);
                    ASC->ApplyGameplayEffectSpecToSelf(*CdSpec.Data.Get());
                }
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("[SkillManager] '%s' 쿨타임 태그 없음 (Cooldown.Skill.%s 를 태그 설정에 등록하거나 데이터에 CooldownTag 지정). 로컬 시간표로만 관리됨"),
                       *SkillId.ToString(), *SkillId.ToString());
            }
        }

        if (UWorld* World = GetWorld())
        {
            const float Now = World->GetTimeSeconds();
            const float EndTime = Now + Duration;
            CooldownEndTimes.Add(SkillId, EndTime);
            //퀵슬롯에 알려줌 (서버->클라 RPC 없음. 각자 돔)
            OnSkillCooldownStarted.Broadcast(SkillId, Duration, EndTime);
        }
    }
}

void USkillManagerComponent::ApplyActive_GiveOrUpdate(const FSkillRow& Row, int32 NewLevel)
{
    // 어빌리티 등록은 서버에서만 (등록 목록은 본인에게 복제됨)
    if (!ASC || !Row.Combat.AbilityClass || !GetOwner() || !GetOwner()->HasAuthority()) return;

    // 이 스킬 전용 등록이 이미 있으면 레벨만 갱신
    const FGameplayAbilitySpecHandle Existing = FindSpecHandleForSkill(Row.Id);
    if (Existing.IsValid())
    {
        if (FGameplayAbilitySpec* Found = ASC->FindAbilitySpecFromHandle(Existing))
        {
            Found->Level = NewLevel;
            ASC->MarkAbilitySpecDirty(*Found);
            return;
        }
        // 핸들은 있는데 등록이 사라졌으면(직업 변경 등) 목록에서 지우고 새로 등록
        SkillSpecEntries.RemoveAll([&Row](const FSkillSpecEntry& E) { return E.SkillId == Row.Id; });
    }

    // 스킬마다 별도 등록 (같은 GA 클래스를 쓰는 스킬도 따로 등록되어 서로 섞이지 않음)
    FGameplayAbilitySpec Spec(Row.Combat.AbilityClass, NewLevel, INDEX_NONE, this);
    const FGameplayAbilitySpecHandle NewHandle = ASC->GiveAbility(Spec);
    if (NewHandle.IsValid())
    {
        FSkillSpecEntry Entry;
        Entry.SkillId = Row.Id;
        Entry.Handle = NewHandle;
        SkillSpecEntries.Add(Entry);
    }
}

void USkillManagerComponent::ApplyPassive_ApplyOrStack(FName SkillId, const FSkillRow& Row, int32 NewLevel)
{
    // 패시브는 그 무기를 들었을 때만 작동 (무기를 바꾸면 RefreshPassives가 다시 적용)
    if (Row.AllowedClass != JobClass) return;

    // [New] 패시브 스킬이 상태이상을 유발하는 경우 캐릭터 캐시 필드에 스탯 및 정보 등록
    if (ANonCharacterBase* NonChar = Cast<ANonCharacterBase>(GetOwner()))
    {
        if (Row.StatusEffect.bHasStatusEffect)
        {
            float Duration = Row.StatusEffect.StatusEffectDurations.IsValidIndex(NewLevel - 1) ? Row.StatusEffect.StatusEffectDurations[NewLevel - 1] : 0.f;
            float Chance = Row.StatusEffect.StatusEffectChances.IsValidIndex(NewLevel - 1) ? Row.StatusEffect.StatusEffectChances[NewLevel - 1] : 0.f;
            float Value = Row.StatusEffect.StatusEffectValues.IsValidIndex(NewLevel - 1) ? Row.StatusEffect.StatusEffectValues[NewLevel - 1] : 0.f;

            NonChar->SetLastSkillStatusEffectDuration(Duration);
            NonChar->SetLastSkillStatusEffectChance(Chance);
            NonChar->SetLastSkillStatusEffectValue(Value);
            NonChar->SetLastSkillLevel(NewLevel);
        }
    }

    if (!ASC || !Row.Passive.PassiveEffect) return;

    // [New] 적에게 상태이상을 유발하는 패시브의 경우, 플레이어 자신에게는 이펙트(GE_Bleeding 등)를 부여하지 않음
    if (Row.StatusEffect.bHasStatusEffect) return;

    // 기존에 적용된 이전 레벨의 패시브 GE가 있다면 깔끔히 제거 (중복 누적 및 수치 미갱신 방지)
    if (FActiveGameplayEffectHandle* FoundHandle = ActivePassiveHandles.Find(SkillId))
    {
        if (FoundHandle->IsValid())
        {
            ASC->RemoveActiveGameplayEffect(*FoundHandle);
        }
        ActivePassiveHandles.Remove(SkillId);
    }

    FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
    Ctx.AddInstigator(GetOwner(), GetOwner());
    FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(Row.Passive.PassiveEffect, 1.f, Ctx);
    if (!SpecHandle.IsValid()) return;

    // ① 스택식: 레벨=스택 (원하면 이 방식 사용)
    // SpecHandle.Data->SetStackCount(NewLevel);

    // ② SetByCaller식: 레벨별 수치 (PassiveValues 우선, 없으면 LevelScalars, 없으면 NewLevel)
    float Value = NewLevel;
    if (Row.Passive.PassiveValues.IsValidIndex(NewLevel - 1))
    {
        Value = Row.Passive.PassiveValues[NewLevel - 1];
    }
    else if (Row.Combat.LevelScalars.IsValidIndex(NewLevel - 1))
    {
        Value = Row.Combat.LevelScalars[NewLevel - 1];
    }

    if (!Row.Passive.SetByCallerKey.IsNone())
    {
        const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Row.Passive.SetByCallerKey, false);
        if (Tag.IsValid())
        {
            SpecHandle.Data->SetSetByCallerMagnitude(Tag, Value);
        }
        SpecHandle.Data->SetSetByCallerMagnitude(Row.Passive.SetByCallerKey, Value);
    }

    FActiveGameplayEffectHandle AppliedHandle = ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
    if (AppliedHandle.IsValid())
    {
        ActivePassiveHandles.Add(SkillId, AppliedHandle);
    }
}

float USkillManagerComponent::GetSkillCost(const FSkillRow& Row, int32 Level) const
{
    const int32 L = FMath::Max(1, Level);
    return Row.Cost.CostValue + Row.Cost.CostValuePerLevel * (L - 1);
}

float USkillManagerComponent::GetSkillCooldownDuration(const FSkillRow& Row, int32 Level) const
{
    const int32 Lv = FMath::Max(1, Level);
    float Duration = 0.f;
    if (Row.Cost.CooldownPerLevelValues.IsValidIndex(Lv - 1))
    {
        Duration = Row.Cost.CooldownPerLevelValues[Lv - 1];
    }
    else
    {
        Duration = Row.Cost.Cooldown + Row.Cost.CooldownPerLevel * (Lv - 1);
    }
    if (Duration <= 0.f)
    {
        return 0.f;
    }

    // 쿨타임 감소(CDR) 스탯 (예: 20 = 20% 감소, 최대 90%)
    if (ASC)
    {
        const float CDReduction = FMath::Clamp(ASC->GetNumericAttribute(UNonAttributeSet::GetCooldownReductionAttribute()), 0.f, 90.f);
        Duration *= (1.0f - (CDReduction / 100.f));
    }
    return Duration;
}

FGameplayTag USkillManagerComponent::GetSkillCooldownTag(const FSkillRow& Row) const
{
    if (Row.Cost.CooldownTag.IsValid())
    {
        return Row.Cost.CooldownTag;
    }
    // 기본: Cooldown.Skill.<스킬 ID> (등록 안 됐으면 무효 태그 -> 로컬 시간표로만 관리)
    return FGameplayTag::RequestGameplayTag(FName(*FString::Printf(TEXT("Cooldown.Skill.%s"), *Row.Id.ToString())), false);
}

void USkillManagerComponent::ApplySkillCost(const FSkillRow& Row, int32 Level)
{
    if (!ASC || !GetOwner() || !GetOwner()->HasAuthority())
    {
        return;
    }
    float CostVal = GetSkillCost(Row, Level);
    if (CostVal <= 0.f)
    {
        return;
    }

    TSubclassOf<UGameplayEffect> CostEffect;
    switch (Row.Cost.CostType)
    {
    case ESkillCostType::SP: CostEffect = UGE_SkillCost_SP::StaticClass(); break;
    case ESkillCostType::MP: CostEffect = UGE_SkillCost_MP::StaticClass(); break;
    case ESkillCostType::HP:
        CostEffect = UGE_SkillCost_HP::StaticClass();
        // 설계서 3.1: 체력 소모 스킬은 HP 1 미만으로 내리지 않음
        CostVal = FMath::Min(CostVal, FMath::Max(0.f, ASC->GetNumericAttribute(UNonAttributeSet::GetHPAttribute()) - 1.f));
        break;
    default: return;
    }
    if (!CostEffect || CostVal <= 0.f)
    {
        return;
    }

    FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
    Ctx.AddInstigator(GetOwner(), GetOwner());
    FGameplayEffectSpecHandle CostSpec = ASC->MakeOutgoingSpec(CostEffect, Level, Ctx);
    if (CostSpec.IsValid())
    {
        CostSpec.Data->SetSetByCallerMagnitude(NonSkillEffects::CostDataName, -CostVal);
        ASC->ApplyGameplayEffectSpecToSelf(*CostSpec.Data.Get());
    }
}

bool USkillManagerComponent::GetSkillCooldownDetails(FName SkillId, float& OutRemaining, float& OutTotalDuration) const
{
    OutRemaining = 0.f;
    OutTotalDuration = 0.f;

    if (!IsOnCooldown(SkillId, OutRemaining))
    {
        return false;
    }

    if (DataAsset)
    {
        if (const FSkillRow* Row = FindSkillRow(SkillId))
        {
            const int32 Lv = GetSkillLevel(SkillId);
            OutTotalDuration = GetSkillCooldownDuration(*Row, Lv);
            OutTotalDuration = FMath::Max(OutTotalDuration, OutRemaining);
            return true;
        }
    }

    OutTotalDuration = OutRemaining;
    return true;
}

bool USkillManagerComponent::CanLearnSkill(FName SkillId, int32& OutRequiredCharLevel) const
{
    OutRequiredCharLevel = 1;
    if (!DataAsset) return false;

    const FSkillRow* Row = FindSkillRow(SkillId);
    if (!Row) return false;

    const int32 CurrentLv = GetSkillLevel(SkillId);
    if (CurrentLv >= Row->MaxLevel) return false; // 이미 만렙

    if (GetSkillPointsForTree(Row->AllowedClass) < 1) return false; // 스킬포인트 부족

    const int32 NextLv = CurrentLv + 1;
    const int32 NextLvIdx = NextLv - 1;

    OutRequiredCharLevel = Row->RequiredCharacterLevel;
    if (Row->RequiredCharacterLevelPerLevel.IsValidIndex(NextLvIdx))
    {
        OutRequiredCharLevel = Row->RequiredCharacterLevelPerLevel[NextLvIdx];
    }

    // 현재 캐릭터 레벨 구하기
    int32 CurrentCharLevel = 1;
    if (ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwner()))
    {
        if (const UNonAttributeSet* AS = Char->GetAttributeSet())
        {
            CurrentCharLevel = FMath::RoundToInt(AS->GetLevel());
        }
    }

    return (CurrentCharLevel >= OutRequiredCharLevel);
}

float USkillManagerComponent::GetDurationBonusForTag(const FGameplayTag& Tag) const
{
    if (!Tag.IsValid() || !DataAsset)
    {
        return 0.f;
    }

    float TotalBonus = 0.f;

    // 플레이어가 습득한 모든 스킬 중 패시브 스킬 탐색 (데이터 주도 범용 지속시간 시스템)
    for (const auto& Pair : DataAsset->Skills)
    {
        const FSkillRow& Row = Pair.Value;
        if (Row.Type == ESkillType::Passive && Row.Passive.TargetDurationTag == Tag)
        {
            const int32 Lv = GetSkillLevel(Row.Id);
            if (Lv > 0)
            {
                if (Row.Passive.PassiveValues.IsValidIndex(Lv - 1))
                {
                    TotalBonus += Row.Passive.PassiveValues[Lv - 1];
                }
            }
        }
    }

    return TotalBonus;
}

float USkillManagerComponent::GetActivePassiveValue(FName SkillId, bool bSecondary) const
{
    const int32 Lv = GetSkillLevel(SkillId);
    const FSkillRow* Row = Lv > 0 ? FindSkillRow(SkillId) : nullptr;
    if (!Row || Row->Type != ESkillType::Passive || Row->AllowedClass != JobClass)
    {
        return 0.f;
    }
    const TArray<float>& Values = bSecondary ? Row->Combat.LevelScalars : Row->Passive.PassiveValues;
    return Values.IsValidIndex(Lv - 1) ? Values[Lv - 1] : 0.f;
}

float USkillManagerComponent::GetRageDurationBonus() const
{
    static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
    float Bonus = GetDurationBonusForTag(RageStateTag);

    // [Fallback] 혹시 DA에서 TargetDurationTag 설정을 깜빡했거나 스킬 ID(Ber_P_RageDuration 등)로 직접 세팅된 경우 대비
    if (Bonus <= 0.f)
    {
        const FName PossibleIds[] = { FName("Ber_P_RageDuration"), FName("Ber_P_PersistentRage"), FName("Ber_P_EndlessRage") };
        for (const FName& CheckId : PossibleIds)
        {
            const int32 Lv = GetSkillLevel(CheckId);
            if (Lv > 0)
            {
                if (DataAsset)
                {
                    if (const FSkillRow* Row = FindSkillRow(CheckId))
                    {
                        if (Row->Passive.PassiveValues.IsValidIndex(Lv - 1))
                        {
                            return Row->Passive.PassiveValues[Lv - 1];
                        }
                    }
                }
                return static_cast<float>(Lv * 5.0f); // 기본 fallback (레벨당 5초)
            }
        }
    }

    return Bonus;
}

float USkillManagerComponent::GetBaseRageDuration() const
{
    // 🌟 DA_Skill_Berserker -> Ber_P_Rage (분노) 행의 PassiveValues[0]에 값이 있으면 최우선 적용!
    if (DataAsset)
    {
        if (const FSkillRow* Row = FindSkillRow(FName("Ber_P_Rage")))
        {
            if (Row->Passive.PassiveValues.IsValidIndex(0) && Row->Passive.PassiveValues[0] > 0.f)
            {
                return Row->Passive.PassiveValues[0];
            }
        }
    }
    return 15.0f; // 기본 15초 fallback
}

float USkillManagerComponent::GetTotalRageDuration(float BaseDuration) const
{
    const float Base = (BaseDuration > 0.f) ? BaseDuration : GetBaseRageDuration();
    return Base + GetRageDurationBonus();
}

int32 USkillManagerComponent::GetRequiredRageHitCount() const
{
    const int32 MasteryLv = GetSkillLevel(FName("Ber_P_RageMastery"));

    // 🌟 에디터의 DA_Skill_Berserker -> Ber_P_RageMastery 행에 PassiveValues가 등록되어 있다면 그 값을 최우선 사용!
    if (DataAsset && MasteryLv > 0)
    {
        if (const FSkillRow* Row = FindSkillRow(FName("Ber_P_RageMastery")))
        {
            if (Row->Passive.PassiveValues.IsValidIndex(MasteryLv - 1))
            {
                return FMath::RoundToInt(Row->Passive.PassiveValues[MasteryLv - 1]);
            }
        }
    }

    // 기본 단계별 타격수: 0레벨 8회, 1레벨 7회, 2레벨 6회, 3레벨 이상 5회
    if (MasteryLv >= 3) return 5;
    if (MasteryLv == 2) return 6;
    if (MasteryLv == 1) return 7;
    return 8; // 기본 8회
}

bool USkillManagerComponent::AddRageHitCount(int32 Delta)
{
    // 분노는 대검 트리의 특성
    if (JobClass != EJobClass::Berserker)
    {
        return false;
    }

    // 🔥 분노 상태가 이미 활성화 중이면 지속시간 동안 추가 카운팅 방지!
    if (bIsRageActive)
    {
        return false;
    }

    CurrentRageHitCount += Delta;
    const int32 TargetCount = GetRequiredRageHitCount();

    if (CurrentRageHitCount >= TargetCount)
    {
        CurrentRageHitCount = 0;
        // 🔥 타격 카운트 달성으로 터지는 분노: 패시브가 적용된 분노 총 지속시간(기본15초+보너스)으로 발동!
        ActivateRageState();
        return true;
    }
    return false;
}

void USkillManagerComponent::ActivateRageState(float Duration)
{
    AActor* OwnerActor = GetOwner();
    if (!OwnerActor) return;

    bIsRageActive = true;

    // 🔥 Duration이 지정되지 않았거나 음수면, 패시브가 적용된 분노 총 지속시간(기본 15초 + 패시브 5/10초)으로 자동 계산!
    const float FinalDuration = (Duration > 0.f) ? Duration : GetTotalRageDuration();

    UAbilitySystemComponent* LocalASC = ASC ? ASC.Get() : OwnerActor->FindComponentByClass<UAbilitySystemComponent>();
    if (LocalASC)
    {
        static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
        
        // 🔥 SkillManagerComponent 전용 LooseTag 부여 보장 (GE_Berserk가 먼저 꺼져도 분노 태그 보존)
        if (!bHasRageLooseTag)
        {
            LocalASC->AddLooseGameplayTag(RageStateTag);
            bHasRageLooseTag = true;
        }

        FTimerDelegate RageTimerDel;
        RageTimerDel.BindUObject(this, &USkillManagerComponent::DeactivateRageState);
        
        if (UWorld* World = GetWorld())
        {
            // 🔥 이미 분노가 켜져 있었더라도 최종 시간(FinalDuration)으로 타이머를 다시 처음부터 새로고침!
            World->GetTimerManager().SetTimer(RageTimerHandle, RageTimerDel, FinalDuration, false);
        }
    }

    // 클라이언트 UI 및 ASC에도 즉시 분노 상태 전파 (HUD 타이머 리셋)
    if (OwnerActor->HasAuthority())
    {
        Client_ActivateRageState(FinalDuration);
    }
}

void USkillManagerComponent::DeactivateRageState()
{
    AActor* OwnerActor = GetOwner();
    if (!OwnerActor) return;

    bIsRageActive = false;

    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(RageTimerHandle);
    }

    UAbilitySystemComponent* LocalASC = ASC ? ASC.Get() : OwnerActor->FindComponentByClass<UAbilitySystemComponent>();
    if (LocalASC)
    {
        static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
        if (bHasRageLooseTag)
        {
            LocalASC->RemoveLooseGameplayTag(RageStateTag);
            bHasRageLooseTag = false;
        }

        // 🔥 State.Rage 태그를 부여하고 있는 모든 액티브 버프(예: GE_Berserk 등)를 즉시 강제 제거!
        FGameplayTagContainer RageContainer;
        RageContainer.AddTag(RageStateTag);
        LocalASC->RemoveActiveEffectsWithGrantedTags(RageContainer);
    }

    // 클라이언트 UI 및 ASC에도 즉시 분노 해제 전파
    if (OwnerActor->HasAuthority())
    {
        Client_DeactivateRageState();
    }
}

void USkillManagerComponent::Client_ActivateRageState_Implementation(float Duration)
{
    bIsRageActive = true;
    AActor* OwnerActor = GetOwner();
    if (!OwnerActor) return;

    UAbilitySystemComponent* LocalASC = ASC ? ASC.Get() : OwnerActor->FindComponentByClass<UAbilitySystemComponent>();
    if (LocalASC)
    {
        static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
        if (!LocalASC->HasMatchingGameplayTag(RageStateTag))
        {
            LocalASC->AddLooseGameplayTag(RageStateTag);
        }
    }

    // 🔥 HUD 버프 바에 분노 이름, 아이콘 및 15초 남은 시간 실시간 등록!
    UTexture2D* RageIcon = nullptr;
    FText RageName = FText::FromString(TEXT("분노"));
    if (DataAsset)
    {
        if (const FSkillRow* Row = FindSkillRow(FName("Ber_P_Rage")))
        {
            RageIcon = Row->Icon.LoadSynchronous();
            if (!Row->DisplayName.IsEmpty())
            {
                RageName = Row->DisplayName;
            }
        }
    }

    if (UNonUIManagerComponent* UIMgr = OwnerActor->FindComponentByClass<UNonUIManagerComponent>())
    {
        if (UInGameHUD* HUD = UIMgr->GetInGameHUD())
        {
            HUD->AddOrUpdateBuff(FName("State.Rage"), RageName, RageIcon, Duration);
        }
    }
}

void USkillManagerComponent::Client_DeactivateRageState_Implementation()
{
    bIsRageActive = false;
    AActor* OwnerActor = GetOwner();
    if (!OwnerActor) return;

    UAbilitySystemComponent* LocalASC = ASC ? ASC.Get() : OwnerActor->FindComponentByClass<UAbilitySystemComponent>();
    if (LocalASC)
    {
        static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
        LocalASC->RemoveLooseGameplayTag(RageStateTag);

        FGameplayTagContainer RageContainer;
        RageContainer.AddTag(RageStateTag);
        LocalASC->RemoveActiveEffectsWithGrantedTags(RageContainer);
    }

    // 🔥 HUD 버프 바에서 분노 아이콘 및 관련 버프 제거
    if (UNonUIManagerComponent* UIMgr = OwnerActor->FindComponentByClass<UNonUIManagerComponent>())
    {
        if (UInGameHUD* HUD = UIMgr->GetInGameHUD())
        {
            HUD->RemoveBuff(FName("State.Rage"));
            HUD->RemoveBuff(FName("Ber_A_Berserk"));
            HUD->RemoveBuff(FName("Berserk"));
        }
    }
}

void USkillManagerComponent::OnRep_IsRageActive()
{
    AActor* OwnerActor = GetOwner();
    if (!OwnerActor) return;

    UAbilitySystemComponent* LocalASC = ASC ? ASC.Get() : OwnerActor->FindComponentByClass<UAbilitySystemComponent>();
    if (LocalASC)
    {
        static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
        if (bIsRageActive)
        {
            if (!LocalASC->HasMatchingGameplayTag(RageStateTag))
            {
                LocalASC->AddLooseGameplayTag(RageStateTag);
            }
        }
        else
        {
            LocalASC->RemoveLooseGameplayTag(RageStateTag);
        }
    }
}

void USkillManagerComponent::OnRageTagChanged(const FGameplayTag Tag, int32 NewCount)
{
    AActor* OwnerActor = GetOwner();
    if (!OwnerActor) return;

    if (NewCount > 0)
    {
        bIsRageActive = true;
    }
    else
    {
        // 태그 카운트가 0이 되었을 때: 만약 분노 타이머가 아직 살아있다면 태그를 즉시 복원!
        if (bIsRageActive)
        {
            if (UWorld* World = GetWorld())
            {
                if (World->GetTimerManager().IsTimerActive(RageTimerHandle))
                {
                    if (UAbilitySystemComponent* LocalASC = ASC ? ASC.Get() : OwnerActor->FindComponentByClass<UAbilitySystemComponent>())
                    {
                        static const FGameplayTag RageStateTag = NonTags::State_Rage.GetTag();
                        LocalASC->AddLooseGameplayTag(RageStateTag);
                        bHasRageLooseTag = true;
                        return; // 삭제 중단 (분노 지속시간 유지!)
                    }
                }
            }
        }

        bIsRageActive = false;
        bHasRageLooseTag = false;
        if (UNonUIManagerComponent* UIMgr = OwnerActor->FindComponentByClass<UNonUIManagerComponent>())
        {
            if (UInGameHUD* HUD = UIMgr->GetInGameHUD())
            {
                HUD->RemoveBuff(FName("State.Rage"));
            }
        }
    }
}

TMap<FName, int32> USkillManagerComponent::GetSkillLevelMap() const
{
    TMap<FName, int32> Result;
    for (const FSkillLevelEntry& E : SkillLevels.Items)
    {
        if (E.Level > 0)
        {
            Result.Add(E.SkillId, E.Level);
        }
    }
    return Result;
}

void USkillManagerComponent::RestoreSkillLevels(const TMap<FName, int32>& InMap)
{
    // 기존 스킬 초기화 필요 시 수행 (지금은 덮어쓰기)
    
    if (!DataAsset) return;

    for (const auto& Elem : InMap)
    {
        FName Id = Elem.Key;
        int32 Lv = Elem.Value;

        // 스킬 ID 규칙 변경(2026-11-26) 이전 세이브 호환: B_A_xxx / B_P_xxx -> Ber_A_xxx / Ber_P_xxx
        if (!FindSkillRow(Id))
        {
            const FString OldStr = Id.ToString();
            if (OldStr.StartsWith(TEXT("B_A_")) || OldStr.StartsWith(TEXT("B_P_")))
            {
                Id = FName(*(TEXT("Ber") + OldStr.RightChop(1)));
            }
        }

        if (const FSkillRow* Row = FindSkillRow(Id))
        {
            const int32 ClampedLv = FMath::Clamp(Lv, 0, Row->MaxLevel);
            if (ClampedLv != Lv)
            {
                UE_LOG(LogTemp, Warning, TEXT("[Save] 스킬 %s 레벨 %d -> %d 로 자름 (최대 %d)"), *Id.ToString(), Lv, ClampedLv, Row->MaxLevel);
            }
            if (ClampedLv <= 0)
            {
                continue;
            }
            Lv = ClampedLv;

            // 레벨 설정
            SkillLevels.SetLevel(Id, Lv);
            
            // GA/GE 재적용
            if (Row->Type == ESkillType::Active)  ApplyActive_GiveOrUpdate(*Row, Lv);
            else                                   ApplyPassive_ApplyOrStack(Id, *Row, Lv);

            // UI 알림
            OnSkillLevelChanged.Broadcast(Id, Lv);
        }
    }
    
    // 포인트 변경 알림
    OnSkillPointsChanged.Broadcast(GetSkillPoints());
}

void USkillManagerComponent::RestoreFromSave(const TMap<FName, int32>& InLevels, int32 CharLevel)
{
    if (!GetOwner() || !GetOwner()->HasAuthority()) return;

    const int32 TotalEarned = GetTotalSkillPointsForLevel(CharLevel) + BonusSkillPoints;

    // 옛 ID 변환 + 트리별로 찍은 포인트 계산 (최대 레벨로 자른 값 기준, 기본 특성의 공짜 1레벨은 빼고)
    TMap<FName, int32> Levels;
    TMap<EJobClass, int32> SpentByTree;
    for (const TPair<FName, int32>& Elem : InLevels)
    {
        FName Id = Elem.Key;
        const FString IdStr = Id.ToString();
        if (!FindSkillRow(Id) && (IdStr.StartsWith(TEXT("B_A_")) || IdStr.StartsWith(TEXT("B_P_"))))
        {
            Id = FName(*(TEXT("Ber") + IdStr.RightChop(1)));  // RestoreSkillLevels와 같은 옛 ID 변환
        }
        const FSkillRow* Row = FindSkillRow(Id);
        if (!Row) continue;

        const int32 Lv = FMath::Clamp(Elem.Value, 0, Row->MaxLevel);
        Levels.Add(Id, Lv);
        SpentByTree.FindOrAdd(Row->AllowedClass) += (Id == RageTraitId) ? FMath::Max(0, Lv - 1) : Lv;
    }

    for (const TPair<EJobClass, int32>& Pair : SpentByTree)
    {
        if (Pair.Value > TotalEarned)
        {
            UE_LOG(LogTemp, Warning, TEXT("[Save] %s 트리에 찍은 포인트 %d > 레벨 %d에서 받을 수 있는 %d. 이 트리를 초기화합니다"),
                   *GetTreeDisplayName(Pair.Key).ToString(), Pair.Value, CharLevel, TotalEarned);
            for (auto It = Levels.CreateIterator(); It; ++It)
            {
                const FSkillRow* Row = FindSkillRow(It.Key());
                if (Row && Row->AllowedClass == Pair.Key)
                {
                    It.RemoveCurrent();
                }
            }
        }
    }

    RestoreSkillLevels(Levels);
}

FName USkillManagerComponent::GetActiveComboSkillId(FName BaseSkillId) const
{
    if (const FName* NextComboId = ActiveComboChains.Find(BaseSkillId))
    {
        return *NextComboId;
    }
    return BaseSkillId;
}

void USkillManagerComponent::ClearComboReadyTag(FName BaseSkillId)
{
    if (!ASC) return;

    FString TagString = FString::Printf(TEXT("State.Combo.Ready.%s"), *BaseSkillId.ToString());
    FGameplayTag ComboTag = FGameplayTag::RequestGameplayTag(*TagString, false);
    
    FGameplayTag ReadyTag = NonTags::State_Combo_Ready.GetTag();

    if (ComboTag.IsValid())
    {
        ASC->RemoveLooseGameplayTag(ComboTag);
    }
    
    FGameplayTagContainer ReadyContainer;
    ReadyContainer.AddTag(ReadyTag);
    
    // 만약 다른 연계 대기 태그가 없다면 최상위 Ready 태그 제거
    bool bHasOtherCombo = false;
    for (const auto& Elem : ComboWindowTimerHandles)
    {
        if (Elem.Key != BaseSkillId)
        {
            bHasOtherCombo = true;
            break;
        }
    }

    if (!bHasOtherCombo)
    {
        ASC->RemoveLooseGameplayTag(ReadyTag);
    }

    if (FTimerHandle* HandlePtr = ComboWindowTimerHandles.Find(BaseSkillId))
    {
        GetWorld()->GetTimerManager().ClearTimer(*HandlePtr);
        ComboWindowTimerHandles.Remove(BaseSkillId);
    }

    // [New] 서버 로컬 콤보 맵에서 해당 연계 체인 정보를 확실히 제거합니다.
    ActiveComboChains.Remove(BaseSkillId);

    OnComboWindowChanged.Broadcast(BaseSkillId, NAME_None, 0.0f, 0.0f, 0.0f);

    // [New] 서버에서 콤보가 종료(만료)되었으므로 클라이언트 상태를 동기화하여 연계 대기창을 닫아줍니다.
    if (GetOwner() && GetOwner()->HasAuthority())
    {
        ClientSyncComboState(BaseSkillId, NAME_None, 0.0f, 0.0f, 0.0f);
    }
}

void USkillManagerComponent::OpenPendingComboWindow()
{
    if (PendingComboBaseSkillId.IsNone() || PendingComboNextSkillId.IsNone() || PendingComboDuration <= 0.f)
    {
        return;
    }

    const FName SkillId = PendingComboBaseSkillId;
    const FName NextSkillId = PendingComboNextSkillId;
    const float Duration = PendingComboDuration;

    PendingComboBaseSkillId = NAME_None;
    PendingComboNextSkillId = NAME_None;
    PendingComboDuration = 0.f;

    if (!ASC) return;

    if (FTimerHandle* ExistingHandle = ComboWindowTimerHandles.Find(SkillId))
    {
        GetWorld()->GetTimerManager().ClearTimer(*ExistingHandle);
    }

    FGameplayTag ReadyTag = NonTags::State_Combo_Ready.GetTag();
    ASC->AddLooseGameplayTag(ReadyTag);

    FString TagString = FString::Printf(TEXT("State.Combo.Ready.%s"), *SkillId.ToString());
    FGameplayTag ComboTag = FGameplayTag::RequestGameplayTag(*TagString, false);
    if (ComboTag.IsValid())
    {
        ASC->AddLooseGameplayTag(ComboTag);
    }

    // 로컬 콤보 맵에 연계 정보 등록 (서버 및 클라이언트 양쪽 즉시 캐싱)
    ActiveComboChains.Add(SkillId, NextSkillId);

    FTimerHandle& ComboTimer = ComboWindowTimerHandles.FindOrAdd(SkillId);
    GetWorld()->GetTimerManager().SetTimer(ComboTimer, FTimerDelegate::CreateWeakLambda(this, [this, SkillId]() {
        OnComboTimerExpired(SkillId);
    }), Duration, false);

    // 다음 연계 스킬 쿨타임 정보 역산
    float CooldownRemaining = 0.f;
    float CooldownTotal = 0.f;
    if (IsOnCooldown(NextSkillId, CooldownRemaining))
    {
        if (DataAsset)
        {
            if (const FSkillRow* NextRow = FindSkillRow(NextSkillId))
            {
                const int32 Lv = GetSkillLevel(NextSkillId);
                CooldownTotal = GetSkillCooldownDuration(*NextRow, Lv);
                CooldownTotal = FMath::Max(CooldownTotal, CooldownRemaining);
            }
        }
    }

    OnComboWindowChanged.Broadcast(SkillId, NextSkillId, Duration, CooldownRemaining, CooldownTotal);

    if (GetOwner() && GetOwner()->HasAuthority())
    {
        ClientSyncComboState(SkillId, NextSkillId, Duration, CooldownRemaining, CooldownTotal);
    }
}

void USkillManagerComponent::ClosePendingComboWindow()
{
    PendingComboBaseSkillId = NAME_None;
    PendingComboNextSkillId = NAME_None;
    PendingComboDuration = 0.f;
}

bool USkillManagerComponent::GetComboWindowRemaining(FName BaseSkillId, float& OutRemaining, float& OutDuration) const
{
    OutRemaining = 0.f;
    OutDuration = 0.f;

    if (const FTimerHandle* HandlePtr = ComboWindowTimerHandles.Find(BaseSkillId))
    {
        if (GetWorld())
        {
            OutRemaining = GetWorld()->GetTimerManager().GetTimerRemaining(*HandlePtr);
            OutDuration = GetWorld()->GetTimerManager().GetTimerRate(*HandlePtr);
            return (OutRemaining > 0.f);
        }
    }

    return false;
}

void USkillManagerComponent::OnComboTimerExpired(FName BaseSkillId)
{
    ClearComboReadyTag(BaseSkillId);
    

}

void USkillManagerComponent::ForceClearAllCombos()
{
    if (!ASC) return;

    for (auto& Elem : ComboWindowTimerHandles)
    {
        GetWorld()->GetTimerManager().ClearTimer(Elem.Value);
        
        FString TagString = FString::Printf(TEXT("State.Combo.Ready.%s"), *Elem.Key.ToString());
        FGameplayTag ComboTag = FGameplayTag::RequestGameplayTag(*TagString, false);
        if (ComboTag.IsValid())
        {
            ASC->RemoveLooseGameplayTag(ComboTag);
        }

        // [New] 서버 로컬 콤보 맵에서 해당 체인 정보를 제거합니다.
        ActiveComboChains.Remove(Elem.Key);

        OnComboWindowChanged.Broadcast(Elem.Key, NAME_None, 0.0f, 0.0f, 0.0f);

        // [New] 피격 상태이상 등으로 콤보 강제 제거 시 로컬 클라이언트에도 태그 제거 및 팝업 종료를 강제 지시합니다.
        if (GetOwner() && GetOwner()->HasAuthority())
        {
            ClientSyncComboState(Elem.Key, NAME_None, 0.0f, 0.0f, 0.0f);
        }
    }
    ComboWindowTimerHandles.Empty();
    ActiveComboChains.Empty(); // [New] 전체 콤보 맵을 완벽하게 초기화합니다.

    FGameplayTag ReadyTag = NonTags::State_Combo_Ready.GetTag();
    ASC->RemoveLooseGameplayTag(ReadyTag);
}

void USkillManagerComponent::ClientSyncComboState_Implementation(FName BaseSkillId, FName NextComboSkillId, float Duration, float CooldownRemaining, float CooldownTotal)
{
    FGameplayTag ReadyTag = NonTags::State_Combo_Ready.GetTag();
    FString TagString = FString::Printf(TEXT("State.Combo.Ready.%s"), *BaseSkillId.ToString());
    FGameplayTag ComboTag = FGameplayTag::RequestGameplayTag(*TagString, false);

    // [New] 다음 연계 스킬을 아직 학습하지 않았거나 레벨이 0이라면 연계 대기 상태를 적용하지 않고 즉시 차단/만료시킵니다!
    if (NextComboSkillId.IsNone() || Duration <= 0.f || GetSkillLevel(NextComboSkillId) <= 0)
    {
        // [New] 클라이언트 로컬 콤보 맵에서 정보 제거
        ActiveComboChains.Remove(BaseSkillId);

        // 콤보 만료 시 태그 제거
        if (ASC)
        {
            ASC->RemoveLooseGameplayTag(ReadyTag);
            if (ComboTag.IsValid())
            {
                ASC->RemoveLooseGameplayTag(ComboTag);
            }
        }
        
        // 로컬 클라이언트에서 델리게이트 방송을 수행하여 실시간으로 UI/퀵슬롯 아이콘을 업데이트하도록 지시합니다!
        OnComboWindowChanged.Broadcast(BaseSkillId, NAME_None, 0.f, 0.f, 0.f);
    }
    else
    {
        // [New] 클라이언트 로컬 콤보 맵에 정보 등록 (이것이 태그 에러를 우회하는 100% 보장된 핵심 로직입니다!)
        ActiveComboChains.Add(BaseSkillId, NextComboSkillId);

        // 콤보 시작 시 태그 강제 주입
        if (ASC)
        {
            ASC->AddLooseGameplayTag(ReadyTag);
            if (ComboTag.IsValid())
            {
                ASC->AddLooseGameplayTag(ComboTag);
            }
        }

        // 로컬 클라이언트에서 델리게이트 방송을 수행하여 실시간으로 UI/퀵슬롯 아이콘을 업데이트하도록 지시합니다! (전달받은 실시간 쿨타임 정보 릴레이)
        OnComboWindowChanged.Broadcast(BaseSkillId, NextComboSkillId, Duration, CooldownRemaining, CooldownTotal);
    }
}


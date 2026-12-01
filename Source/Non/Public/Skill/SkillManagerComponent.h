#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "Skill/SkillTypes.h"                         // EJobClass, FSkillRow, USkillDataAsset
#include "ActiveGameplayEffectHandle.h"
#include "GameplayAbilitySpecHandle.h"
#include "Inventory/ItemEnums.h"
#include "SkillManagerComponent.generated.h"

class UAbilitySystemComponent;
struct FOnAttributeChangeData;

/** 배운 액티브 스킬 하나 = 어빌리티 등록 하나. 스킬 ID와 등록 핸들 짝 (본인에게 복제) */
USTRUCT()
struct FSkillSpecEntry
{
    GENERATED_BODY()

    UPROPERTY()
    FName SkillId;

    UPROPERTY()
    FGameplayAbilitySpecHandle Handle;
};

/** 개별 스킬 항목 (FastArray 아이템) */
USTRUCT()
struct FSkillLevelEntry : public FFastArraySerializerItem
{
    GENERATED_BODY()

    UPROPERTY()
    FName SkillId;

    UPROPERTY()
    int32 Level = 0;
};

/* ===================================
 * FastArray: 스킬 레벨 컨테이너
 *  - 복제 + 클라에서 브로드캐스트
 * =================================== */
USTRUCT()
struct FSkillLevelContainer : public FFastArraySerializer
{
    GENERATED_BODY()

    UPROPERTY()
    TArray<FSkillLevelEntry> Items;

    /** 소유 컴포넌트(클라에서 브로드캐스트용) */
    UPROPERTY(NotReplicated)
    class USkillManagerComponent* Owner = nullptr;

    // 조회
    int32 GetLevel(FName Id) const
    {
        for (const FSkillLevelEntry& E : Items)
        {
            if (E.SkillId == Id) return E.Level;
        }
        return 0;
    }

    // 설정(신규/갱신)
    void SetLevel(FName Id, int32 NewLevel)
    {
        for (FSkillLevelEntry& E : Items)
        {
            if (E.SkillId == Id)
            {
                E.Level = NewLevel;
                MarkItemDirty(E);
                return;
            }
        }
        FSkillLevelEntry NewE;
        NewE.SkillId = Id;
        NewE.Level = NewLevel;
        Items.Add(NewE);
        MarkItemDirty(NewE);
    }

    /** 복제 이벤트 훅: 클라에서 UI 갱신 트리거 */
    void PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize) { BroadcastAll(); }
    void PostReplicatedChange(const TArrayView<int32> ChangedIndices, int32 FinalSize) { BroadcastAll(); }
    void PreReplicatedRemove(const TArrayView<int32> RemovedIndices, int32 FinalSize) { BroadcastAll(); }

    bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
    {
        return FFastArraySerializer::FastArrayDeltaSerialize<FSkillLevelEntry, FSkillLevelContainer>(Items, DeltaParms, *this);
    }

private:
    void BroadcastAll();
};

template<>
struct TStructOpsTypeTraits<FSkillLevelContainer> : public TStructOpsTypeTraitsBase2<FSkillLevelContainer>
{
    enum { WithNetDeltaSerializer = true };
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnSkillLevelChanged, FName, SkillId, int32, NewLevel);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSkillPointsChanged, int32, NewPoints);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnJobChanged, EJobClass, NewJob);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnSkillCooldownStarted, FName, SkillId, float, Duration, float, EndTime);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FOnComboWindowChanged, FName, BaseSkillId, FName, NextSkillId, float, Duration, float, CooldownRemaining, float, CooldownTotal);

/* ===========================
 * 스킬 매니저 컴포넌트
 *  - 직업 / 스킬포인트 / 레벨(복제)
 *  - 액티브: GA 부여 + 레벨 업데이트
 *  - 패시브: GE 적용
 * =========================== */
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class USkillManagerComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    USkillManagerComponent();

    /* ---------- 초기화 ---------- */

    /** 초기화(서버에서 호출 권장) */
    UFUNCTION(BlueprintCallable)
    void Init(EJobClass InClass, USkillDataAsset* InData, UAbilitySystemComponent* InASC);

    /* ---------- 레벨 / 포인트 ---------- */

    /** 배우기/레벨업 시도(클라→서버 자동 라우팅) */
    UFUNCTION(BlueprintCallable)
    bool TryLearnOrLevelUp(FName SkillId);

    /** UI 퀵슬롯용: 현재 이 스킬을 발동할 수 있는지 여부 (쿨타임, 자원, bIsComboOnlySkill 조건 종합 체크 -> false면 회색 비활성화!) */
    UFUNCTION(BlueprintPure, Category = "Skill")
    bool CanActivateSkillNow(FName SkillId) const;

    /** 가능 여부 확인(클라에서도 사용 가능) */
    UFUNCTION(BlueprintPure)
    bool CanLevelUp(FName SkillId, FString& OutWhy) const;

    /** 현재 레벨 조회 */
    UFUNCTION(BlueprintPure)
    int32 GetSkillLevel(FName SkillId) const;

    /* 스킬 포인트 (NON-DIS-14): 저장하지 않고 계산한다. 남은 포인트 = 레벨로 받은 양 + 보너스 - 그 트리에 찍은 양.
     * 모든 무기 트리가 같은 양을 받는다. 트리는 EJobClass로 구분 (Defender=방패, Berserker=대검, Cleric=석장, Sorcerer=부적) */

    /** 보너스 포인트 증감 (서버, 모든 트리 공통, 저장됨. 0~MaxBonusSkillPoints) */
    UFUNCTION(BlueprintCallable)
    void AddSkillPoints(int32 Delta);

    /** 지금 든 무기 트리의 남은 포인트 */
    UFUNCTION(BlueprintPure)
    int32 GetSkillPoints() const { return GetSkillPointsForTree(JobClass); }

    /** 특정 트리의 남은 포인트 */
    UFUNCTION(BlueprintPure)
    int32 GetSkillPointsForTree(EJobClass Tree) const;

    /** 특정 트리에 찍은 포인트 (기본 특성의 공짜 1레벨은 뺌) */
    int32 GetSpentPoints(EJobClass Tree) const;

    /** 트리에 스킬 데이터가 하나라도 있는지 (스킬창 탭 표시용) */
    bool HasTreeData(EJobClass Tree) const;

    /** 모든 무기 트리에서 스킬 데이터 찾기 */
    const FSkillRow* FindSkillRow(FName SkillId) const;

    /** 무기 종류 → 트리 (방패만이거나 맨손이면 None) */
    static EJobClass GetTreeForWeaponType(EWeaponType Type);

    /** 트리의 무기 이름 (방패, 대검, 석장, 부적) */
    static FText GetTreeDisplayName(EJobClass Tree);

    /** 서버: 주무기에 맞는 트리로 바꿈 (맨손이면 마지막 트리 유지) */
    void UpdateTreeFromEquipment();

    /** 스킬 습득/레벨업 가능 여부 검사 (캐릭터 레벨 락 및 스킬포인트 체크) */
    UFUNCTION(BlueprintPure, Category = "Skill|Requirements")
    bool CanLearnSkill(FName SkillId, int32& OutRequiredCharLevel) const;

    /* ---------- 쿨타임 / 사용 ---------- */

    /** 쿨타임 조회 */
    UFUNCTION(BlueprintCallable, BlueprintPure)
    bool IsOnCooldown(FName SkillId, float& OutRemaining) const;

    /** 쿨타임 상세 조회 (남은 시간 및 전체 쿨타임 반환 -> UI Radial 시계 회전 연속성 보장) */
    UFUNCTION(BlueprintCallable, BlueprintPure)
    bool GetSkillCooldownDetails(FName SkillId, float& OutRemaining, float& OutTotalDuration) const;

    /** 콤보 연계 창의 잔여 시간 및 전체 지속 시간 조회 */
    UFUNCTION(BlueprintCallable, BlueprintPure)
    bool GetComboWindowRemaining(FName BaseSkillId, float& OutRemaining, float& OutDuration) const;


    /* ---------- ⏱️ [Generic Duration System] 범용 지속시간 패시브 시스템 ---------- */
    /** 특정 상태/버프 태그의 지속시간 증가 패시브 보너스(초) 계산 (모든 직업 범용 데이터 주도 패시브) */
    UFUNCTION(BlueprintPure, Category = "Skill|Duration")
    float GetDurationBonusForTag(const FGameplayTag& Tag) const;

    /** 지금 든 무기의 패시브 수치 (배우지 않았거나 다른 무기 트리면 0).
     *  bSecondary: PassiveValues 대신 Combat.LevelScalars를 읽음 (수치가 두 개인 패시브) */
    float GetActivePassiveValue(FName SkillId, bool bSecondary = false) const;

    /* ---------- 🔥 [Rage System] 분노 시스템 ---------- */
    /** 분노(Ber_P_Rage)의 기본 지속시간(초) 조회 (DA_Skill_Berserker -> Ber_P_Rage 의 PassiveValues[0] 우선, 없으면 15초) */
    UFUNCTION(BlueprintPure, Category = "Skill|Rage")
    float GetBaseRageDuration() const;

    /** 분노(State.Rage) 지속시간 증가 보너스(초) 계산 (+5초, +10초 등) */
    UFUNCTION(BlueprintPure, Category = "Skill|Rage")
    float GetRageDurationBonus() const;

    /** 분노 기본 지속시간 + 패시브 보너스가 합산된 최종 분노 지속시간 반환 (기본 15초 + 5/10초) */
    UFUNCTION(BlueprintPure, Category = "Skill|Rage")
    float GetTotalRageDuration(float BaseDuration = -1.0f) const;

    /** 스킬 포인트 투자량에 따른 필요 타격 횟수 계산 (기본 8회 -> 10포인트: 6회 -> 20포인트: 5회) */
    UFUNCTION(BlueprintPure, Category = "Skill|Rage")
    int32 GetRequiredRageHitCount() const;

    /** 타격 성공 시 분노 카운트 누적 (목표 달성 시 분노 상태 자동 발동) */
    UFUNCTION(BlueprintCallable, Category = "Skill|Rage")
    bool AddRageHitCount(int32 Delta = 1);

    /** 분노 상태(State.Rage) 발동 및 타이머 새로고침 (Duration <= 0 이면 패시브가 적용된 분노 총 지속시간으로 자동 갱신) */
    UFUNCTION(BlueprintCallable, Category = "Skill|Rage")
    void ActivateRageState(float Duration = -1.0f);

    /** 분노 상태 자동 만료 처리 */
    void DeactivateRageState();

    /** 클라이언트 동기화용 분노 활성화 RPC */
    UFUNCTION(Client, Reliable)
    void Client_ActivateRageState(float Duration);

    /** 클라이언트 동기화용 분노 해제 RPC */
    UFUNCTION(Client, Reliable)
    void Client_DeactivateRageState();

    /** 현재 분노 상태 활성화 여부 */
    UFUNCTION(BlueprintPure, Category = "Skill|Rage")
    bool IsRageActive() const { return bIsRageActive; }

protected:
    int32 CurrentRageHitCount = 0;

    UPROPERTY(ReplicatedUsing = OnRep_IsRageActive)
    bool bIsRageActive = false;

    /** 분노 상태 LooseTag를 컴포넌트가 직접 추가했는지 여부 */
    bool bHasRageLooseTag = false;

    UFUNCTION()
    void OnRep_IsRageActive();

    void OnRageTagChanged(const struct FGameplayTag Tag, int32 NewCount);

    FTimerHandle RageTimerHandle;

public:
    /** 현재 분노 누적 타격 횟수 반환 */
    UFUNCTION(BlueprintPure, Category = "Skill|Rage")
    int32 GetCurrentRageHitCount() const { return CurrentRageHitCount; }

    /** 분노 전용 15초 치명타 +10% 이펙트 클래스 */
    UPROPERTY(EditDefaultsOnly, Category = "Skill|Rage")
    TSubclassOf<class UGameplayEffect> RageEffectClass;

    /** 스킬 사용 시도 (쿨타임 체크 + GA 발동 + 쿨타임 시작) */
    UFUNCTION(BlueprintCallable)
    bool TryActivateSkill(FName SkillId);

    // GA_SkillBase에서 읽을 때 사용할 Getter
    FORCEINLINE USkillDataAsset* GetDataAsset() const { return DataAsset; }

    /** 스킬 레벨 맵 전체 반환 (저장용) */
    TMap<FName, int32> GetSkillLevelMap() const;

    /** 스킬 레벨 맵 복구 (로드용). 레벨은 0~스킬 최대 레벨로 자른다 */
    void RestoreSkillLevels(const TMap<FName, int32>& InMap);

    /** 스킬 포인트 규칙 (NON-DIS-4): 시작 1 + 레벨업마다 1 + 탐험 보너스(비전서·도감) 최대 6 = 30레벨에 36 */
    static constexpr int32 StartSkillPoints = 1;
    static constexpr int32 SkillPointsPerLevel = 1;
    static constexpr int32 MaxBonusSkillPoints = 6;
    static int32 GetTotalSkillPointsForLevel(int32 CharLevel) { return StartSkillPoints + SkillPointsPerLevel * FMath::Max(0, CharLevel - 1); }

    /** 레벨과 별도로 받은 포인트 (저장용) */
    int32 GetBonusSkillPoints() const { return BonusSkillPoints; }

    /** 세이브에서 받은 보너스 포인트를 검사하고 적용 (서버 전용, RestoreFromSave보다 먼저) */
    void RestoreBonusSkillPoints(int32 InBonus);

    /** 세이브에서 받은 스킬 레벨을 검사하고 적용 (서버 전용).
     *  어떤 트리에 찍은 포인트가 그 레벨에서 받을 수 있는 양을 넘으면 그 트리만 초기화한다 */
    void RestoreFromSave(const TMap<FName, int32>& InLevels, int32 CharLevel);

    // GA_SkillBase가 자기 등록 핸들로 어떤 스킬인지 찾을 때 사용 (서버·본인 화면 모두 동작)
    FName FindSkillIdBySpecHandle(const FGameplayAbilitySpecHandle& Handle) const;

    // 스킬 ID로 그 스킬의 어빌리티 등록 핸들 찾기 (없으면 무효 핸들)
    FGameplayAbilitySpecHandle FindSpecHandleForSkill(FName SkillId) const;

    /* ---------- 직업 ---------- */

    /** 지금 든 무기의 트리 (예전 직업. 맨손이면 마지막에 든 무기) */
    UFUNCTION(BlueprintPure)
    EJobClass GetJobClass() const { return JobClass; }

    /** 서버/클라 공용(서버 권한 권장) */
    UFUNCTION(BlueprintCallable)
    void SetJobClass(EJobClass InJob);

    /** 클라→서버 RPC: 직업 변경 */
    UFUNCTION(Server, Reliable)
    void ServerSetJobClass(EJobClass NewJob);

    void ServerSetJobClass_Implementation(EJobClass NewJob);

    /* ---------- 연계 스킬 시스템 ---------- */
    UFUNCTION(BlueprintPure, Category = "Skill|Combo")
    FName GetActiveComboSkillId(FName BaseSkillId) const;

    UFUNCTION(BlueprintCallable, Category = "Skill|Combo")
    void ClearComboReadyTag(FName BaseSkillId);

    void OnComboTimerExpired(FName BaseSkillId);

    UFUNCTION(BlueprintCallable, Category = "Skill|Combo")
    void ForceClearAllCombos();

    /** [AnimNotify 연동] ANS_ComboWindow 노티파이가 시작될 때 연계 대기창을 정확한 타이밍에 활성화 */
    UFUNCTION(BlueprintCallable, Category = "Skill|Combo")
    void OpenPendingComboWindow();

    /** [AnimNotify 연동] ANS_ComboWindow 노티파이가 종료될 때 연계 대기창 닫기 */
    UFUNCTION(BlueprintCallable, Category = "Skill|Combo")
    void ClosePendingComboWindow();

    /** 클라이언트에 연계 스킬 상태 및 게임플레이 태그를 강제 주입하는 콤보 동기화 RPC (쿨타임 정보 포함) */
    UFUNCTION(Client, Reliable)
    void ClientSyncComboState(FName BaseSkillId, FName NextComboSkillId, float Duration, float CooldownRemaining = 0.f, float CooldownTotal = 0.f);

private:
    /** 현재 클라이언트/서버에서 활성화된 콤보 연계 정보 (선행스킬Id -> 다음콤보스킬Id) */
    UPROPERTY(Transient)
    TMap<FName, FName> ActiveComboChains;

    TMap<FName, FTimerHandle> ComboWindowTimerHandles;

    /** 스킬별로 적용된 패시브 GameplayEffect 핸들 관리 (레벨업 시 기존 GE 제거 후 재적용) */
    TMap<FName, FActiveGameplayEffectHandle> ActivePassiveHandles;

    /** ANS_ComboWindow 노티파이 도달 시 열릴 대기 연계 스킬 정보 */
    FName PendingComboBaseSkillId = NAME_None;
    FName PendingComboNextSkillId = NAME_None;
    float PendingComboDuration = 0.f;

public:
    /* ---------- 델리게이트 (UI 바인딩용) ---------- */

    UPROPERTY(BlueprintAssignable)
    FOnSkillLevelChanged OnSkillLevelChanged;

    UPROPERTY(BlueprintAssignable)
    FOnSkillPointsChanged OnSkillPointsChanged;

    UPROPERTY(BlueprintAssignable)
    FOnSkillCooldownStarted OnSkillCooldownStarted;

    UPROPERTY(BlueprintAssignable)
    FOnJobChanged OnJobChanged;

    UPROPERTY(BlueprintAssignable, Category = "Skill|Combo")
    FOnComboWindowChanged OnComboWindowChanged;

    // Skill Cost calculation
    float GetSkillCost(const FSkillRow& Row, int32 Level) const;

    /** 레벨별 쿨타임 길이 (레벨별 배열 우선, 없으면 기본 + 레벨당 증감, 쿨감 스탯 적용) */
    float GetSkillCooldownDuration(const FSkillRow& Row, int32 Level) const;

    /** 스킬의 쿨타임 태그 (데이터 지정값, 없으면 Cooldown.Skill.<ID>, 등록 안 됐으면 무효 태그) */
    FGameplayTag GetSkillCooldownTag(const FSkillRow& Row) const;

    /** 서버: 비용 GameplayEffect 적용 (HP 소모는 HP 1 미만으로 내리지 않음) */
    void ApplySkillCost(const FSkillRow& Row, int32 Level);

    /** 연계 스킬인지 (다음 연계가 있거나 연계 전용) */
    static bool IsComboSkillRow(const FSkillRow& Row);

    /** 지금 이 스킬을 쓸 수 있는지 (습득, 쿨타임, 연계 조건, 분노, 자원). 누르는 쪽(메시지 표시)과 서버 검증(GA) 공용 */
    bool CheckSkillUsable(FName SkillId, bool bShowMessage) const;

    /** 단발 스킬인데 같은 스킬/같은 GA 클래스가 실행 중이면 true (연계 스킬은 항상 false) */
    bool IsBlockedByActiveSkill(FName SkillId, const FGameplayAbilitySpecHandle& SkillHandle) const;

    /** 스킬 GA가 실제로 시작될 때 호출 (서버·본인 양쪽): 연계 정리, 다음 연계 대기, 쿨타임 시작 */
    void OnSkillActivated(FName SkillId);

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
    virtual void BeginPlay() override;

    /** 직업 변경 복제 훅 */
    UFUNCTION()
    void OnRep_JobClass();

    /* ---------- 서버 전용 내부 처리 ---------- */

    /** 서버: 배우기/레벨업 처리 */
    UFUNCTION(Server, Reliable)
    void Server_TryLearnOrLevelUp(FName SkillId);

    bool DoActivateSkillLogic(FName SkillId);

    /** 액티브 스킬 적용: GA 부여/업데이트 */
    void ApplyActive_GiveOrUpdate(const FSkillRow& Row, int32 NewLevel);

    /** 패시브 스킬 적용: GE 적용(SetByCaller 또는 스택) */
    void ApplyPassive_ApplyOrStack(FName SkillId, const FSkillRow& Row, int32 NewLevel);

    /** 서버: 패시브를 모두 걷고 지금 트리의 것만 다시 적용 (무기를 바꿨을 때) */
    void RefreshPassives();

    /** 캐릭터 레벨이 바뀌면 포인트가 바뀌므로 UI에 알림 */
    void OnCharacterLevelChanged(const FOnAttributeChangeData& Data);
    bool bLevelDelegateBound = false;

    /* ---------- 레퍼런스 ---------- */


    UPROPERTY(EditDefaultsOnly, Category = "Skill")
    TMap<EJobClass, USkillDataAsset*> DefaultDataAssets;

    /** 스킬 정의 DataAsset */
    UPROPERTY()
    TObjectPtr<USkillDataAsset> DataAsset = nullptr;

    /** ASC (GA/GE 적용용) */
    UPROPERTY()
    TObjectPtr<UAbilitySystemComponent> ASC = nullptr;

    /** FastArray 컨테이너에서 소유자 접근 허용 */
    friend struct FSkillLevelContainer;

private:
    /* ---------- 복제되는 상태 ---------- */

    /** 직업(복제) */
    UPROPERTY(ReplicatedUsing = OnRep_JobClass)
    EJobClass JobClass = EJobClass::Defender;

    /** 화면에서 마지막으로 본 트리 (무기를 바꾸면 이전 무기 버프 아이콘을 지우는 용도) */
    EJobClass LastSeenTree = EJobClass::None;

    /** 레벨과 별도로 받은 포인트 (모든 트리 공통, 복제) */
    UPROPERTY(ReplicatedUsing = OnRep_BonusSkillPoints)
    int32 BonusSkillPoints = 0;

    UFUNCTION()
    void OnRep_BonusSkillPoints();

    int32 GetCharacterLevel() const;

    // 배운 액티브 스킬별 어빌리티 등록 (스킬마다 별도 등록, 같은 GA 클래스도 스킬 수만큼 등록됨)
    UPROPERTY(Replicated)
    TArray<FSkillSpecEntry> SkillSpecEntries;

    /** 스킬별 쿨타임 종료 시각(월드 타임 Seconds 기준) */
    UPROPERTY(VisibleInstanceOnly, Category = "Skill|Cooldown")
    TMap<FName, float> CooldownEndTimes;

    /** 스킬 레벨 컨테이너(복제) */
    UPROPERTY(Replicated)
    FSkillLevelContainer SkillLevels;
};
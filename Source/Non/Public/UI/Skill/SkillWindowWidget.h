#pragma once

#include "CoreMinimal.h"
#include "UI/DraggableWindowBase.h" // [Changed] 상속 변경
#include "Skill/SkillTypes.h"
#include "SkillWindowWidget.generated.h"

class USkillManagerComponent;
class USkillDataAsset;
class USkillSlotWidget;
class UTextBlock;

UCLASS()
class USkillWindowWidget : public UDraggableWindowBase // [Changed] UUserWidget -> UDraggableWindowBase
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable)
    void Init(USkillManagerComponent* InMgr, USkillDataAsset* InData);

    UPROPERTY(EditAnywhere, Category = "Skill|Build")
    bool bUsePlacedSlots = true;

    // 헤더에서는 선언만 (구현은 .cpp)
    EJobClass GetJobClass() const;

    UFUNCTION(BlueprintCallable, BlueprintPure)
    USkillDataAsset* GetDataAsset() const
    {
        return DataAsset ? DataAsset : DefaultDataAsset;
    }

protected:
    virtual void NativeConstruct() override;
    virtual void NativeOnInitialized() override;


    UFUNCTION() void OnSkillPointsChanged(int32 NewPoints);
    UFUNCTION() void OnSkillLevelChanged(FName SkillId, int32 NewLevel);
    UFUNCTION() void OnJobChanged(EJobClass NewJob);

    void BuildFromPlacedSlots();
    void Rebuild();
    void RefreshAll();

    UPROPERTY(meta = (BindWidget)) UTextBlock* Text_Points = nullptr;

    // 에디터에서 기본으로 넣어둘 수 있는 DA (직업 공통 테스트용)
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Skill")
    USkillDataAsset* DefaultDataAsset = nullptr;

    // 실제 사용 중인 DA (직업별로 UIManager 가 넣어줌)
    UPROPERTY(BlueprintReadOnly, Category = "Skill")
    USkillDataAsset* DataAsset = nullptr;

    // 레벨/조건 확인용 매니저
    UPROPERTY()
    USkillManagerComponent* SkillMgr = nullptr;

    UPROPERTY() TMap<FName, USkillSlotWidget*> SlotMap;
    bool bBuilt = false;
    
    // [New] 중첩된 위젯(WBP_Skill_Defender 등) 지원을 위한 재귀 탐색
    void FindSlotsRecursively(UUserWidget* Root, TArray<USkillSlotWidget*>& OutSlots);

    // 무기별 페이지 (인덱스 = EJobClass: 0 빈 화면, 1 방패, 2 대검, 3 석장, 4 부적)
    UPROPERTY(meta = (BindWidgetOptional))
    class UWidgetSwitcher* ClassSwitcher = nullptr;

    // === 무기 탭 (NON-DIS-14). 스킬 데이터가 없는 트리의 탭은 숨김 ===
    UPROPERTY(meta = (BindWidgetOptional)) class UButton* Btn_Tab_Defender = nullptr;
    UPROPERTY(meta = (BindWidgetOptional)) class UButton* Btn_Tab_Berserker = nullptr;
    UPROPERTY(meta = (BindWidgetOptional)) class UButton* Btn_Tab_Cleric = nullptr;
    UPROPERTY(meta = (BindWidgetOptional)) class UButton* Btn_Tab_Sorcerer = nullptr;

    // 찍을 포인트가 남은 탭에 보이는 점
    UPROPERTY(meta = (BindWidgetOptional)) class UWidget* Dot_Tab_Defender = nullptr;
    UPROPERTY(meta = (BindWidgetOptional)) class UWidget* Dot_Tab_Berserker = nullptr;
    UPROPERTY(meta = (BindWidgetOptional)) class UWidget* Dot_Tab_Cleric = nullptr;
    UPROPERTY(meta = (BindWidgetOptional)) class UWidget* Dot_Tab_Sorcerer = nullptr;

    // "대검을 들어야 사용할 수 있습니다" 같은 안내
    UPROPERTY(meta = (BindWidgetOptional)) UTextBlock* Text_TreeHint = nullptr;

    // 선택한 탭 / 나머지 탭 색
    UPROPERTY(EditDefaultsOnly, Category = "Skill|Tab")
    FLinearColor ActiveTabColor = FLinearColor(0.85f, 0.55f, 0.15f, 1.f);
    UPROPERTY(EditDefaultsOnly, Category = "Skill|Tab")
    FLinearColor InactiveTabColor = FLinearColor(0.25f, 0.25f, 0.28f, 1.f);

    UFUNCTION() void OnTabDefender()  { SetViewTree(EJobClass::Defender); }
    UFUNCTION() void OnTabBerserker() { SetViewTree(EJobClass::Berserker); }
    UFUNCTION() void OnTabCleric()    { SetViewTree(EJobClass::Cleric); }
    UFUNCTION() void OnTabSorcerer()  { SetViewTree(EJobClass::Sorcerer); }

    /** 지금 보고 있는 트리 */
    EJobClass ViewTree = EJobClass::None;

    void SetViewTree(EJobClass Tree);
    void RefreshTabs();

    // 전투 시작/끝에 찍기 버튼을 갱신
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
    bool bWasInCombat = false;
};

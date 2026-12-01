#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "QuickSlotSlotWidget.generated.h"

class UQuickSlotManager;
class UQuickSlotBarWidget;
class UInventoryComponent;
class UInventoryItem;
class UItemDragDropOperation;
class UImage;
class UTextBlock;
class USkillDragDropOperation;

UCLASS()
class NON_API UQuickSlotSlotWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QuickSlot", meta = (ClampMin = "0", ClampMax = "9"))
    int32 QuickIndex = 0;

    UPROPERTY(meta = (BindWidgetOptional), BlueprintReadOnly, Category = "QuickSlot|UI")
    UImage* IconImage = nullptr;

    UPROPERTY(meta = (BindWidgetOptional), BlueprintReadOnly, Category = "QuickSlot|UI")
    UTextBlock* CountText = nullptr;

    UFUNCTION(BlueprintImplementableEvent, BlueprintCallable, Category = "QuickSlot")
    void UpdateVisualBP(UInventoryItem* Item);

    UFUNCTION(BlueprintCallable, Category = "QuickSlot")
    void UpdateVisual(UInventoryItem* Item);

    UFUNCTION(BlueprintCallable, Category = "QuickSlot")
    void Refresh();

    UFUNCTION(BlueprintCallable, Category = "QuickSlot")
    void SetManager(UQuickSlotManager* InManager);

    UFUNCTION()
    void OnInventoryCooldownStarted(FName GroupId, float Duration, float EndTime);

    // 내부적으로 인벤토리 컴포넌트 델리게이트 바인딩 여부 확인용
    TWeakObjectPtr<UInventoryComponent> BoundInventoryComp;

    // [Fix] BarWidget에서 접근해야 하므로 Public으로 이동
    FName GetAssignedSkillId() const { return AssignedSkillId; }
    void SetAssignedSkillId(FName NewId);
    void ClearSkillAssignment();
    void StartCooldown(float InDuration, float InEndTime);
    void ResyncCooldownFromSkill();
    void UpdateSkillIconFromData();

protected:
    void BindInventoryDelegate();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "QuickSlot")
    TSubclassOf<UUserWidget> DragVisualClass = nullptr;

protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    // 스킬이 들어 있으면 스킬 툴팁
    virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

    UPROPERTY()
    TObjectPtr<class USkillTooltipWidget> SkillTooltip;

    virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
    virtual void   NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation) override;
    virtual bool   NativeOnDragOver(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
    virtual bool   NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;
    
    // virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override; // 삭제: Timer로 대체

    // 기존 BindWidget 들 아래에 추가
    UPROPERTY(meta = (BindWidgetOptional))
    UImage* CooldownOverlay = nullptr;

    UPROPERTY()
    UMaterialInstanceDynamic* CooldownMID = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* CooldownText = nullptr;

private:
    TWeakObjectPtr<UQuickSlotManager> Manager;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "QuickSlot", meta = (AllowPrivateAccess = "true"))
    FName AssignedSkillId = NAME_None;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> CachedIcon = nullptr;

    // 쿨타임 상태
    bool  bCooldownActive = false;
    float CooldownEndTime = 0.f;
    float CooldownTotal = 0.f;

    FTimerHandle CooldownTimerHandle;

    void UpdateCooldownTick(); // 타이머함수

    void ClearCooldownUI();

    /** 콤보 연계 이벤트 감청 등록 함수 */
    void BindSkillComboDelegate();

    /** 콤보 상태 변경 시 아이콘을 실시간으로 교체하는 핸들러 */
    UFUNCTION()
    void OnComboWindowChangedHandler(FName BaseSkillId, FName NextSkillId, float Duration, float CooldownRemaining, float InCooldownTotal);

    bool bIsDraggingThisSlot = false;

    UFUNCTION()
    void OnDragOperationEnded(UDragDropOperation* Operation);
};

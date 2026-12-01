#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SkillTooltipWidget.generated.h"

class UDataTable;
class UHorizontalBox;
class UImage;
class URichTextBlock;
class USkillManagerComponent;
class UTextBlock;
class UVerticalBox;
struct FSkillRow;

/**
 * 스킬 툴팁 (스킬창, 퀵슬롯 공용). 에셋 없이 C++로 만든다.
 * 설명의 "100/115/130" 같은 레벨별 수치는 그 레벨 값 하나만 초록색으로 보여 준다.
 * 위에는 지금 레벨, 아래에는 다음 레벨 (퀵슬롯은 지금 레벨만).
 */
UCLASS()
class NON_API USkillTooltipWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    /** 내용 채우기. SkillMgr가 없으면 레벨 0으로 표시. bShowNext: 다음 레벨도 표시 */
    void SetSkill(const FSkillRow& Row, const USkillManagerComponent* SkillMgr, bool bShowNext = true);

protected:
    virtual void NativeOnInitialized() override;

private:
    UPROPERTY()
    TObjectPtr<UImage> Icon;
    UPROPERTY()
    TObjectPtr<UTextBlock> NameText;
    UPROPERTY()
    TObjectPtr<UTextBlock> SubText;
    UPROPERTY()
    TObjectPtr<URichTextBlock> DescText;
    UPROPERTY()
    TObjectPtr<URichTextBlock> CostText;
    UPROPERTY()
    TObjectPtr<UTextBlock> ExtraText;
    UPROPERTY()
    TObjectPtr<UWidget> NextDivider;
    UPROPERTY()
    TObjectPtr<UTextBlock> NextTitle;
    UPROPERTY()
    TObjectPtr<URichTextBlock> NextDescText;
    UPROPERTY()
    TObjectPtr<URichTextBlock> NextCostText;
    UPROPERTY()
    TObjectPtr<UVerticalBox> RequirementBox;
    UPROPERTY()
    TObjectPtr<UDataTable> StyleTable;

    UTextBlock* MakeText(int32 Size, const FLinearColor& Color, bool bBold = false);
    void AddRequirement(const FText& Text, bool bMet);
    URichTextBlock* MakeRichText(const FLinearColor& DefaultColor);
    static FString PickLevelValues(const FString& In, int32 Level, int32 MaxLevel);
    static FString MakeCostLine(const FSkillRow& Row, const USkillManagerComponent* SkillMgr, int32 Level);
};

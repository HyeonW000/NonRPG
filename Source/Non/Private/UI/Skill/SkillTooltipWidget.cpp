#include "UI/Skill/SkillTooltipWidget.h"
#include "Ability/NonAttributeSet.h"
#include "Blueprint/WidgetTree.h"
#include "Character/NonCharacterBase.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/RichTextBlock.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/DataTable.h"
#include "Engine/Texture2D.h"
#include "Internationalization/Regex.h"
#include "Skill/SkillManagerComponent.h"
#include "Skill/SkillTypes.h"

#define LOCTEXT_NAMESPACE "SkillTooltip"

namespace
{
    const FLinearColor GoldColor(0.95f, 0.72f, 0.25f);
    const FLinearColor BodyColor(0.86f, 0.84f, 0.80f);
    const FLinearColor DimColor(0.55f, 0.53f, 0.50f);
    const FLinearColor NextBodyColor(0.62f, 0.60f, 0.57f);
    const FLinearColor BadColor(0.95f, 0.32f, 0.25f);
    const FLinearColor ValueColor(0.30f, 0.85f, 0.35f);   // 레벨에 따라 바뀌는 수치
    const FLinearColor CostColor(0.55f, 0.75f, 0.95f);
    const FLinearColor LineColor(0.22f, 0.22f, 0.22f);

    FText NumberText(float Value)
    {
        FNumberFormattingOptions Options;
        Options.MaximumFractionalDigits = 1;
        return FText::AsNumber(Value, &Options);
    }
}

UTextBlock* USkillTooltipWidget::MakeText(int32 Size, const FLinearColor& Color, bool bBold)
{
    UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>();
    FSlateFontInfo Font = Text->GetFont();
    Font.Size = Size;
    Font.TypefaceFontName = bBold ? FName("Bold") : FName("Regular");
    Text->SetFont(Font);
    Text->SetColorAndOpacity(FSlateColor(Color));
    Text->SetAutoWrapText(true);
    return Text;
}

URichTextBlock* USkillTooltipWidget::MakeRichText(const FLinearColor& DefaultColor)
{
    URichTextBlock* Text = WidgetTree->ConstructWidget<URichTextBlock>();
    Text->SetTextStyleSet(StyleTable);
    Text->SetDefaultColorAndOpacity(FSlateColor(DefaultColor));
    Text->SetAutoWrapText(true);
    return Text;
}

void USkillTooltipWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    if (!WidgetTree || WidgetTree->RootWidget)
    {
        return;
    }

    USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>();
    Size->SetWidthOverride(330.f);
    WidgetTree->RootWidget = Size;

    UBorder* Outline = WidgetTree->ConstructWidget<UBorder>();
    Outline->SetBrushColor(LineColor);
    Outline->SetPadding(FMargin(3.f));
    Size->AddChild(Outline);

    UBorder* Back = WidgetTree->ConstructWidget<UBorder>();
    Back->SetBrushColor(FLinearColor(0.012f, 0.011f, 0.010f, 0.97f));
    Back->SetPadding(FMargin(12.f, 10.f));
    Outline->AddChild(Back);

    UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>();
    Back->AddChild(Root);

    auto AddRow = [Root](UWidget* Child, float Top)
    {
        if (UVerticalBoxSlot* RowSlot = Root->AddChildToVerticalBox(Child))
        {
            RowSlot->SetPadding(FMargin(0.f, Top, 0.f, 0.f));
        }
    };

    // 머리: 아이콘 + 이름 + 종류·무기·레벨
    UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>();
    AddRow(Head, 0.f);
    USizeBox* IconSize = WidgetTree->ConstructWidget<USizeBox>();
    IconSize->SetWidthOverride(44.f);
    IconSize->SetHeightOverride(44.f);
    Icon = WidgetTree->ConstructWidget<UImage>();
    IconSize->AddChild(Icon);
    Head->AddChildToHorizontalBox(IconSize);

    UVerticalBox* Titles = WidgetTree->ConstructWidget<UVerticalBox>();
    if (UHorizontalBoxSlot* TitleSlot = Head->AddChildToHorizontalBox(Titles))
    {
        TitleSlot->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
        TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        TitleSlot->SetVerticalAlignment(VAlign_Center);
    }
    NameText = MakeText(15, GoldColor, true);
    SubText = MakeText(10, DimColor);
    Titles->AddChildToVerticalBox(NameText);
    Titles->AddChildToVerticalBox(SubText);

    // 설명과 소모 (레벨에 따라 바뀌는 값만 강조)
    StyleTable = NewObject<UDataTable>(this);
    StyleTable->RowStruct = FRichTextStyleRow::StaticStruct();
    auto AddStyle = [this](FName Id, const FLinearColor& Color, bool bBold)
    {
        FRichTextStyleRow Row;
        FSlateFontInfo Font = NameText->GetFont();
        Font.Size = 11;
        Font.TypefaceFontName = bBold ? FName("Bold") : FName("Regular");
        Row.TextStyle.SetFont(Font);
        Row.TextStyle.SetColorAndOpacity(FSlateColor(Color));
        StyleTable->AddRow(Id, Row);
    };
    AddStyle(TEXT("Default"), BodyColor, false);
    AddStyle(TEXT("val"), ValueColor, true);

    DescText = MakeRichText(BodyColor);
    AddRow(DescText, 10.f);
    CostText = MakeRichText(CostColor);
    AddRow(CostText, 8.f);
    ExtraText = MakeText(10, DimColor);
    AddRow(ExtraText, 4.f);

    // 다음 레벨
    USizeBox* LineSize = WidgetTree->ConstructWidget<USizeBox>();
    LineSize->SetHeightOverride(2.f);
    UBorder* Line = WidgetTree->ConstructWidget<UBorder>();
    Line->SetBrushColor(LineColor);
    LineSize->AddChild(Line);
    NextDivider = LineSize;
    AddRow(NextDivider, 10.f);
    NextTitle = MakeText(11, BodyColor, true);
    AddRow(NextTitle, 8.f);
    NextDescText = MakeRichText(NextBodyColor);
    AddRow(NextDescText, 4.f);
    NextCostText = MakeRichText(CostColor);
    AddRow(NextCostText, 6.f);
    RequirementBox = WidgetTree->ConstructWidget<UVerticalBox>();
    AddRow(RequirementBox, 4.f);
}

FString USkillTooltipWidget::PickLevelValues(const FString& In, int32 Level, int32 MaxLevel)
{
    // "100/115/130%" 처럼 레벨 수만큼 이어진 수치를 그 레벨 값 하나로 바꿈 (단위 %, 초는 함께 강조)
    FString Out;
    int32 Last = 0;
    FRegexMatcher Matcher(FRegexPattern(TEXT("[0-9]+(?:\\.[0-9]+)?(?:/[0-9]+(?:\\.[0-9]+)?)+[%초]?")), In);
    while (Matcher.FindNext())
    {
        const int32 Begin = Matcher.GetMatchBeginning();
        const int32 End = Matcher.GetMatchEnding();
        Out += In.Mid(Last, Begin - Last);
        Last = End;

        FString Found = In.Mid(Begin, End - Begin);
        FString Unit;
        if (!FChar::IsDigit(Found[Found.Len() - 1]))
        {
            Unit = Found.Right(1);
            Found.LeftChopInline(1);
        }
        TArray<FString> Values;
        Found.ParseIntoArray(Values, TEXT("/"));
        if (Values.Num() != MaxLevel || !Values.IsValidIndex(Level - 1))
        {
            Out += Found + Unit;
            continue;
        }
        Out += FString::Printf(TEXT("<val>%s%s</>"), *Values[Level - 1], *Unit);
    }
    Out += In.Mid(Last);
    return Out;
}

FString USkillTooltipWidget::MakeCostLine(const FSkillRow& Row, const USkillManagerComponent* SkillMgr, int32 Level)
{
    if (Row.Type != ESkillType::Active)
    {
        return FString();
    }
    auto CostAt = [&](int32 L) { return SkillMgr ? SkillMgr->GetSkillCost(Row, L) : Row.Cost.CostValue + Row.Cost.CostValuePerLevel * (L - 1); };
    auto CooldownAt = [&](int32 L) { return SkillMgr ? SkillMgr->GetSkillCooldownDuration(Row, L) : Row.Cost.Cooldown; };
    // 레벨에 따라 바뀌는 값이면 강조
    auto Value = [&](auto&& At, const TCHAR* Unit)
    {
        const FString Text = NumberText(At(Level)).ToString() + Unit;
        for (int32 L = 1; L <= Row.MaxLevel; ++L)
        {
            if (!FMath::IsNearlyEqual(At(L), At(Level), 0.01f))
            {
                return FString::Printf(TEXT("<val>%s</>"), *Text);
            }
        }
        return Text;
    };

    FText CostName = LOCTEXT("SP", "기력");
    if (Row.Cost.CostType == ESkillCostType::MP)      CostName = LOCTEXT("MP", "도력");
    else if (Row.Cost.CostType == ESkillCostType::HP) CostName = LOCTEXT("HP", "체력");

    FString Out = CostAt(Level) > 0.f
        ? FText::Format(LOCTEXT("Cost", "{0} {1}"), CostName, FText::FromString(Value(CostAt, TEXT("")))).ToString()
        : LOCTEXT("NoCost", "소모 없음").ToString();
    if (CooldownAt(Level) > 0.f)
    {
        Out += TEXT("   ") + FText::Format(LOCTEXT("Cooldown", "재사용 {0}"), FText::FromString(Value(CooldownAt, TEXT("초")))).ToString();
    }
    return Out;
}

void USkillTooltipWidget::AddRequirement(const FText& Text, bool bMet)
{
    UTextBlock* Line = MakeText(10, bMet ? DimColor : BadColor);
    Line->SetText(Text);
    RequirementBox->AddChildToVerticalBox(Line);
}

void USkillTooltipWidget::SetSkill(const FSkillRow& Row, const USkillManagerComponent* SkillMgr, bool bShowNext)
{
    if (!NameText || !DescText)
    {
        return;
    }

    const int32 Level = SkillMgr ? SkillMgr->GetSkillLevel(Row.Id) : 0;
    const bool bHasNext = bShowNext && Level < Row.MaxLevel;
    const bool bShowCurrent = Level > 0 || !bHasNext;   // 안 배운 스킬은 다음 레벨(1)만
    const int32 ShownLevel = FMath::Max(1, Level);
    auto SetRich = [](URichTextBlock* Block, const FString& Text, bool bShow)
    {
        Block->SetText(FText::FromString(Text));
        Block->SetVisibility(bShow && !Text.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    };
    const FText TreeName = USkillManagerComponent::GetTreeDisplayName(Row.AllowedClass);

    UTexture2D* IconTexture = Row.Icon.IsNull() ? nullptr : Row.Icon.LoadSynchronous();
    if (IconTexture)
    {
        Icon->SetBrushFromTexture(IconTexture, false);
    }
    Icon->SetVisibility(IconTexture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);

    NameText->SetText(Row.DisplayName);
    SubText->SetText(FText::Format(LOCTEXT("Sub", "{0} · {1} · 레벨 {2} / {3}"), TreeName,
        Row.Type == ESkillType::Passive ? LOCTEXT("Passive", "패시브") : LOCTEXT("Active", "액티브"),
        FText::AsNumber(Level), FText::AsNumber(Row.MaxLevel)));

    // 지금 레벨: 설명, 소모 자원과 쿨타임
    const FString Description = Row.Description.ToString();
    const FString CostLine = MakeCostLine(Row, SkillMgr, ShownLevel);
    SetRich(DescText, PickLevelValues(Description, ShownLevel, Row.MaxLevel), bShowCurrent);
    SetRich(CostText, CostLine, bShowCurrent);

    // 다음 레벨 (소모·쿨타임은 달라질 때만). 최대 레벨이면 "최대 레벨"
    const int32 NextLevel = Level + 1;
    const FString NextCostLine = bHasNext ? MakeCostLine(Row, SkillMgr, NextLevel) : FString();
    NextTitle->SetText(bHasNext ? FText::Format(LOCTEXT("NextLevel", "다음 레벨 ({0})"), FText::AsNumber(NextLevel))
                                : LOCTEXT("MaxLevel", "최대 레벨"));
    NextTitle->SetColorAndOpacity(FSlateColor(bHasNext ? BodyColor : DimColor));
    NextTitle->SetVisibility(bShowNext ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    NextDivider->SetVisibility(bShowNext ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    SetRich(NextDescText, bHasNext ? PickLevelValues(Description, NextLevel, Row.MaxLevel) : FString(), bHasNext);
    SetRich(NextCostText, NextCostLine, !bShowCurrent || NextCostLine != CostLine);

    // 부가 정보
    TArray<FText> Extras;
    if (Row.Type == ESkillType::Active)
    {
        if (Row.Combat.GroggyAmount > 0.f)
        {
            Extras.Add(LOCTEXT("Groggy", "보스 그로기 게이지 증가"));
        }
        if (Row.Combat.ThreatMultiplier > 1.f)
        {
            Extras.Add(FText::Format(LOCTEXT("Threat", "어그로 {0}배"), NumberText(Row.Combat.ThreatMultiplier)));
        }
        if (!Row.Combo.NextComboSkillId.IsNone() && SkillMgr)
        {
            if (const FSkillRow* Next = SkillMgr->FindSkillRow(Row.Combo.NextComboSkillId))
            {
                Extras.Add(FText::Format(LOCTEXT("Chain", "이어서 같은 키: {0}"), Next->DisplayName));
            }
        }
        if (Row.Combo.bIsComboOnlySkill)
        {
            Extras.Add(LOCTEXT("ComboOnly", "연계로만 사용"));
        }
        if (Row.Combo.bRequiresRageState)
        {
            Extras.Add(LOCTEXT("RageOnly", "분노 중에만 사용"));
        }
    }
    ExtraText->SetText(FText::Join(FText::FromString(TEXT("\n")), Extras));
    ExtraText->SetVisibility(Extras.Num() == 0 ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);

    // 조건 (못 채운 것은 빨간색)
    RequirementBox->ClearChildren();
    if (SkillMgr)
    {
        if (Level < Row.MaxLevel)
        {
            const FName PreId = Row.Prerequisite.PrerequisiteSkillId;
            if (!PreId.IsNone())
            {
                const FSkillRow* Pre = SkillMgr->FindSkillRow(PreId);
                AddRequirement(FText::Format(LOCTEXT("Prerequisite", "선행: {0} 레벨 {1}"),
                                             Pre ? Pre->DisplayName : FText::FromName(PreId), FText::AsNumber(Row.Prerequisite.PrerequisiteSkillLevel)),
                               SkillMgr->GetSkillLevel(PreId) >= Row.Prerequisite.PrerequisiteSkillLevel);
            }

            int32 NeedLevel = Row.RequiredCharacterLevel;
            if (Row.RequiredCharacterLevelPerLevel.IsValidIndex(Level))
            {
                NeedLevel = Row.RequiredCharacterLevelPerLevel[Level];
            }
            if (NeedLevel > 1)
            {
                const ANonCharacterBase* Char = Cast<ANonCharacterBase>(SkillMgr->GetOwner());
                const UNonAttributeSet* Attr = Char ? Char->GetAttributeSet() : nullptr;
                AddRequirement(FText::Format(LOCTEXT("NeedLevel", "필요 레벨: {0}"), FText::AsNumber(NeedLevel)),
                               Attr && Attr->GetLevel() >= NeedLevel);
            }
        }
        if (Row.AllowedClass != SkillMgr->GetJobClass())
        {
            AddRequirement(FText::Format(LOCTEXT("NeedWeapon", "{0} 무기를 들어야 작동합니다"), TreeName), false);
        }
    }
}

#undef LOCTEXT_NAMESPACE

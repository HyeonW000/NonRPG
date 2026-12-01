#include "UI/Skill/SkillWindowWidget.h"
#include "UI/Skill/SkillSlotWidget.h"
#include "Components/TextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "Components/WidgetSwitcher.h" // [New]
#include "Skill/SkillManagerComponent.h"
#include "Character/NonCharacterBase.h"
#include "Components/Button.h"



void USkillWindowWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (!SkillMgr)
        if (APawn* P = GetOwningPlayerPawn())
            SkillMgr = P->FindComponentByClass<USkillManagerComponent>();

    if (SkillMgr)
    {
        SkillMgr->OnSkillPointsChanged.AddUniqueDynamic(this, &USkillWindowWidget::OnSkillPointsChanged);
        SkillMgr->OnSkillLevelChanged.AddUniqueDynamic(this, &USkillWindowWidget::OnSkillLevelChanged);
        SkillMgr->OnJobChanged.AddUniqueDynamic(this, &USkillWindowWidget::OnJobChanged);
    }

    if (Btn_Tab_Defender)  Btn_Tab_Defender->OnClicked.AddUniqueDynamic(this, &USkillWindowWidget::OnTabDefender);
    if (Btn_Tab_Berserker) Btn_Tab_Berserker->OnClicked.AddUniqueDynamic(this, &USkillWindowWidget::OnTabBerserker);
    if (Btn_Tab_Cleric)    Btn_Tab_Cleric->OnClicked.AddUniqueDynamic(this, &USkillWindowWidget::OnTabCleric);
    if (Btn_Tab_Sorcerer)  Btn_Tab_Sorcerer->OnClicked.AddUniqueDynamic(this, &USkillWindowWidget::OnTabSorcerer);
}

void USkillWindowWidget::SetViewTree(EJobClass Tree)
{
    ViewTree = Tree;
    if (ClassSwitcher)
    {
        const int32 Index = static_cast<int32>(Tree);
        if (Index >= 0 && Index < ClassSwitcher->GetNumWidgets())
        {
            ClassSwitcher->SetActiveWidgetIndex(Index);
        }
    }
    RefreshAll();
}

void USkillWindowWidget::RefreshTabs()
{
    if (!SkillMgr)
    {
        return;
    }
    struct FTab { EJobClass Tree; UButton* Button; UWidget* Dot; };
    const FTab Tabs[] = {
        { EJobClass::Defender,  Btn_Tab_Defender,  Dot_Tab_Defender },
        { EJobClass::Berserker, Btn_Tab_Berserker, Dot_Tab_Berserker },
        { EJobClass::Cleric,    Btn_Tab_Cleric,    Dot_Tab_Cleric },
        { EJobClass::Sorcerer,  Btn_Tab_Sorcerer,  Dot_Tab_Sorcerer },
    };
    for (const FTab& Tab : Tabs)
    {
        if (!Tab.Button) continue;
        // 스킬이 하나도 없는 트리는 탭을 숨김 (데이터를 넣으면 저절로 나타남)
        const bool bHasData = SkillMgr->HasTreeData(Tab.Tree);
        Tab.Button->SetVisibility(bHasData ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
        Tab.Button->SetBackgroundColor(Tab.Tree == ViewTree ? ActiveTabColor : InactiveTabColor);
        if (Tab.Dot)
        {
            const bool bHasPoints = bHasData && SkillMgr->GetSkillPointsForTree(Tab.Tree) > 0;
            Tab.Dot->SetVisibility(bHasPoints ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
        }
    }

    if (Text_TreeHint)
    {
        const ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwningPlayerPawn());
        FText Hint;
        if (Char && Char->IsInCombat())
        {
            Hint = NSLOCTEXT("SkillWindow", "InCombat", "전투 중에는 스킬을 찍을 수 없습니다.");
        }
        else if (ViewTree != SkillMgr->GetJobClass())
        {
            Hint = FText::Format(NSLOCTEXT("SkillWindow", "NeedWeapon", "{0} 무기를 들어야 사용할 수 있습니다."),
                                 USkillManagerComponent::GetTreeDisplayName(ViewTree));
        }
        Text_TreeHint->SetText(Hint);
    }
}

void USkillWindowWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);
    const ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwningPlayerPawn());
    const bool bInCombat = Char && Char->IsInCombat();
    if (bInCombat != bWasInCombat)
    {
        bWasInCombat = bInCombat;
        RefreshAll();
    }
}

void USkillWindowWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();

    // 에디터에서 미리보기용: DataAsset 이 비어 있으면 Default 사용
    if (!DataAsset && DefaultDataAsset)
    {
        DataAsset = DefaultDataAsset;
    }
}

void USkillWindowWidget::Init(USkillManagerComponent* InMgr, USkillDataAsset* InDataAsset)
{
    SkillMgr = InMgr;

    // UIManager 가 넘겨준 DA 우선 사용, 없으면 Default 사용
    bool bUsingFallback = false;
    if (InDataAsset)
    {
        DataAsset = InDataAsset;
    }
    // [New] UIManager 설정이 비었어도, SkillManager가 알고 있다면 그것을 사용 (Fallback)
    else if (SkillMgr && SkillMgr->GetDataAsset())
    {
        DataAsset = SkillMgr->GetDataAsset();
        bUsingFallback = true;
    }
    else if (!DataAsset && DefaultDataAsset)
    {
        DataAsset = DefaultDataAsset;
    }

    // 열 때는 지금 든 무기의 탭부터 (맨손이면 마지막 무기)
    ViewTree = GetJobClass();

    // 여기서 슬롯/SlotMap 전부 다시 구성
    Rebuild();

    // 스킬포인트/버튼 상태 한 번에 갱신
    RefreshAll();
}

EJobClass USkillWindowWidget::GetJobClass() const
{
    return (SkillMgr ? SkillMgr->GetJobClass() : EJobClass::Defender);
}

void USkillWindowWidget::Rebuild()
{
    SlotMap.Reset();
    bBuilt = false;

    // DataAsset 없으면 DefaultDataAsset라도 잡아서 시도
    if (!DataAsset && DefaultDataAsset)
    {
        DataAsset = DefaultDataAsset;
    }

    if (!DataAsset)
    {
        return;
    }

    // SkillMgr 없어도 슬롯 구성은 가능 (AllowedClass 체크만 조건부로)
    if (bUsePlacedSlots)
    {
        BuildFromPlacedSlots();
    }

    // 보고 있는 트리의 페이지로
    if (ClassSwitcher && SkillMgr)
    {
        if (ViewTree == EJobClass::None) ViewTree = SkillMgr->GetJobClass();
        int32 JobIndex = (int32)ViewTree;
        int32 NumPages = ClassSwitcher->GetNumWidgets();
        
        if (JobIndex >= 0 && JobIndex < NumPages)
        {
            ClassSwitcher->SetActiveWidgetIndex(JobIndex);
        }
    }
    
    bBuilt = true;
}

void USkillWindowWidget::BuildFromPlacedSlots()
{
    if (!WidgetTree || !DataAsset) return;

    // [Changed] 재귀적으로 모든 슬롯 찾기
    TArray<USkillSlotWidget*> FoundSlots;
    FindSlotsRecursively(this, FoundSlots);

    for (USkillSlotWidget* SkillSlot : FoundSlots)
    {
        USkillDataAsset* UseDA = SkillSlot->SkillDataOverride ? SkillSlot->SkillDataOverride : DataAsset;

        if (!UseDA || SkillSlot->SkillId.IsNone())
        {
            SkillSlot->SetVisibility(ESlateVisibility::Hidden);
            continue;
        }

        // 모든 무기 트리의 페이지가 함께 있으므로 전체에서 찾음. 데이터가 없는 칸은 숨김
        const FSkillRow* RowPtr = UseDA->Skills.Find(SkillSlot->SkillId);
        if (!RowPtr && SkillMgr) RowPtr = SkillMgr->FindSkillRow(SkillSlot->SkillId);
        if (!RowPtr)
        {
            SkillSlot->SetVisibility(ESlateVisibility::Hidden);
            continue;
        }

        const FSkillRow& Row = *RowPtr;

        SkillSlot->SetVisibility(ESlateVisibility::Visible);
        SkillSlot->SetupSlot(Row, SkillMgr);
        SlotMap.Add(Row.Id, SkillSlot);
    }
}

void USkillWindowWidget::FindSlotsRecursively(UUserWidget* Root, TArray<USkillSlotWidget*>& OutSlots)
{
    if (!Root || !Root->WidgetTree) return;

    TArray<UWidget*> All;
    Root->WidgetTree->GetAllWidgets(All);

    for (UWidget* W : All)
    {
        if (USkillSlotWidget* FoundSlot = Cast<USkillSlotWidget>(W))
        {
            OutSlots.Add(FoundSlot);
        }
        else if (UUserWidget* ChildUW = Cast<UUserWidget>(W))
        {
            // 자식 WBP 내부도 탐색 (예: WBP_Skill_Berserker 안에 있는 슬롯들)
            FindSlotsRecursively(ChildUW, OutSlots);
        }
    }
}

void USkillWindowWidget::RefreshAll()
{
    if (SkillMgr && Text_Points)
        Text_Points->SetText(FText::AsNumber(SkillMgr->GetSkillPointsForTree(ViewTree)));

    RefreshTabs();

    for (auto& It : SlotMap)
        if (It.Value) It.Value->Refresh();
}

void USkillWindowWidget::OnSkillPointsChanged(int32 NewPoints)
{
    // 포인트가 바뀌었으니, 모든 슬롯 다시 상태 갱신
    RefreshAll();
}

void USkillWindowWidget::OnSkillLevelChanged(FName SkillId, int32 /*NewLevel*/)
{
    if (USkillSlotWidget** Found = SlotMap.Find(SkillId))
        if (USkillSlotWidget* SkillSlot = *Found)
            SkillSlot->Refresh();
}

void USkillWindowWidget::OnJobChanged(EJobClass /*NewJob*/)
{
    // [Fix] 직업이 바뀌면 DataAsset도 그에 맞춰서 갱신해야 함!
    if (SkillMgr && SkillMgr->GetDataAsset())
    {
        DataAsset = SkillMgr->GetDataAsset();
    }

    // 창이 열린 채 무기를 바꾸면 그 무기의 탭으로
    ViewTree = GetJobClass();
    Rebuild();
    RefreshAll();
}

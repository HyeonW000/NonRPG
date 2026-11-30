#include "UI/System/SystemMenuWidget.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Character/NonCharacterBase.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Core/NonUIManagerComponent.h"
#include "System/NonGameInstance.h" // [New]

void USystemMenuWidget::NativeConstruct()
{
    Super::NativeConstruct();

    if (CloseButton)
    {
        CloseButton->OnClicked.RemoveAll(this);
        CloseButton->OnClicked.AddDynamic(this, &USystemMenuWidget::OnCloseClicked);
    }

    if (QuitButton)
    {
        QuitButton->OnClicked.RemoveAll(this);
        QuitButton->OnClicked.AddDynamic(this, &USystemMenuWidget::OnQuitClicked);
    }

    if (CharacterSelectButton)
    {
        CharacterSelectButton->OnClicked.RemoveAll(this);
        CharacterSelectButton->OnClicked.AddDynamic(this, &USystemMenuWidget::OnCharacterSelectClicked);
    }

    // 포커스 가능 설정
    SetIsFocusable(true);
}

void USystemMenuWidget::Init(UNonUIManagerComponent* InUIManager)
{
    UIManager = InUIManager;
}

void USystemMenuWidget::OnCloseClicked()
{
    if (UIManager.IsValid())
    {
        UIManager->CloseWindow(EGameWindowType::SystemMenu);
    }
    else
    {
        SetVisibility(ESlateVisibility::Collapsed);
    }
}

#include "System/SaveGameSubsystem.h"
#include "Kismet/GameplayStatics.h"

// ... existing code ...

void USystemMenuWidget::NativeDestruct()
{
    CloseLeavePopup();
    Super::NativeDestruct();
}

bool USystemMenuWidget::ShowLeaveConfirmIfNeeded(bool bQuit)
{
    const ANonCharacterBase* Char = Cast<ANonCharacterBase>(GetOwningPlayerPawn());
    if (!Char || !LeaveConfirmPopupClass)
    {
        return false;
    }
    const bool bDead = Char->IsDead();
    if (!bDead && !Char->IsInCombat())
    {
        return false;
    }

    CloseLeavePopup();
    LeavePopup = CreateWidget<UUserWidget>(GetOwningPlayer(), LeaveConfirmPopupClass);
    if (!LeavePopup)
    {
        return false;
    }
    bPendingQuit = bQuit;
    if (UTextBlock* Message = Cast<UTextBlock>(LeavePopup->GetWidgetFromName(TEXT("TxtMessage"))))
    {
        Message->SetText(bDead
            ? NSLOCTEXT("SystemMenu", "LeaveDead", "쓰러진 상태입니다.\n지금 나가면 부활 벌칙을 받고 시작 지점에서 다시 시작합니다.")
            : NSLOCTEXT("SystemMenu", "LeaveCombat", "전투 중입니다.\n지금 나가면 시작 지점에서 다시 시작합니다."));
    }
    if (UButton* Confirm = Cast<UButton>(LeavePopup->GetWidgetFromName(TEXT("BtnConfirm"))))
    {
        Confirm->OnClicked.AddDynamic(this, &USystemMenuWidget::OnLeaveConfirmed);
    }
    if (UButton* Cancel = Cast<UButton>(LeavePopup->GetWidgetFromName(TEXT("BtnCancel"))))
    {
        Cancel->OnClicked.AddDynamic(this, &USystemMenuWidget::OnLeaveCancelled);
    }
    LeavePopup->AddToViewport(9999);
    return true;
}

void USystemMenuWidget::CloseLeavePopup()
{
    if (LeavePopup)
    {
        LeavePopup->RemoveFromParent();
        LeavePopup = nullptr;
    }
}

void USystemMenuWidget::OnLeaveConfirmed()
{
    CloseLeavePopup();
    LeaveGame(bPendingQuit);
}

void USystemMenuWidget::OnLeaveCancelled()
{
    CloseLeavePopup();
}

void USystemMenuWidget::OnQuitClicked()
{
    if (!ShowLeaveConfirmIfNeeded(true))
    {
        LeaveGame(true);
    }
}

void USystemMenuWidget::OnCharacterSelectClicked()
{
    if (!ShowLeaveConfirmIfNeeded(false))
    {
        LeaveGame(false);
    }
}

void USystemMenuWidget::LeaveGame(bool bQuit)
{
    // 1. 자동 저장
    if (UGameInstance* GI = GetGameInstance())
    {
        if (USaveGameSubsystem* SaveSys = GI->GetSubsystem<USaveGameSubsystem>())
        {
            SaveSys->SaveGame();
        }
    }

    if (bQuit)
    {
        if (APlayerController* PC = GetOwningPlayer())
        {
            UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, true);
        }
        return;
    }

    // 2. 로비 레벨로 이동 (OpenLevel)
    if (UWorld* World = GetWorld())
    {
        // 타이틀에서 "아무 키"를 건너뛰고 메뉴부터 열기
        if (UNonGameInstance* GI = Cast<UNonGameInstance>(GetGameInstance()))
        {
            GI->bSkipTitle = true;
        }

        // "LV_Lobby"는 하드코딩된 로비 맵 이름 (변경 시 수정 필요)
        UGameplayStatics::OpenLevel(World, FName("LV_Lobby"));
    }
}

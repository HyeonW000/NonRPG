#include "UI/NonTitleWidget.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Core/LobbyPlayerController.h"
#include "Core/NonPlayerController.h"
#include "System/NonGameInstance.h"
#include "System/NonSaveGame.h"
#include "System/SaveGameSubsystem.h"

#define LOCTEXT_NAMESPACE "NonTitle"

void UNonTitleWidget::NativeConstruct()
{
	Super::NativeConstruct();

	SetIsFocusable(true);

	if (MenuContainer) MenuContainer->SetVisibility(ESlateVisibility::Hidden);
	if (Btn_AnyKey)
	{
		Btn_AnyKey->SetVisibility(ESlateVisibility::Visible);
		Btn_AnyKey->OnClicked.AddUniqueDynamic(this, &ThisClass::OnAnyKeyClicked);
	}

	if (Btn_Play)       Btn_Play->OnClicked.AddUniqueDynamic(this, &ThisClass::OnPlayClicked);
	if (Btn_Host)       Btn_Host->OnClicked.AddUniqueDynamic(this, &ThisClass::OnHostClicked);
	if (Btn_Join)       Btn_Join->OnClicked.AddUniqueDynamic(this, &ThisClass::OnJoinClicked);
	if (Btn_JoinOk)     Btn_JoinOk->OnClicked.AddUniqueDynamic(this, &ThisClass::OnJoinOkClicked);
	if (Btn_JoinCancel) Btn_JoinCancel->OnClicked.AddUniqueDynamic(this, &ThisClass::OnJoinCancelClicked);
	if (Btn_NewGame)    Btn_NewGame->OnClicked.AddUniqueDynamic(this, &ThisClass::OnNewGameClicked);
	if (Btn_ConfirmYes) Btn_ConfirmYes->OnClicked.AddUniqueDynamic(this, &ThisClass::OnConfirmYesClicked);
	if (Btn_ConfirmNo)  Btn_ConfirmNo->OnClicked.AddUniqueDynamic(this, &ThisClass::OnConfirmNoClicked);
	if (Btn_Option)     Btn_Option->OnClicked.AddUniqueDynamic(this, &ThisClass::OnOptionClicked);
	if (Btn_Exit)       Btn_Exit->OnClicked.AddUniqueDynamic(this, &ThisClass::OnExitClicked);

	ShowPanel(nullptr);
	SetStatus(FText::GetEmpty());
	RefreshMenu();

	if (UNonGameInstance* GI = GetNonGameInstance())
	{
		if (!TitleMessageHandle.IsValid())
		{
			TitleMessageHandle = GI->OnTitleMessage.AddUObject(this, &ThisClass::HandleTitleMessage);
		}

		// 접속 실패·연결 끊김으로 돌아왔으면 바로 메뉴를 열고 이유를 보여 준다
		const FText Pending = GI->ConsumeTitleMessage();
		if (!Pending.IsEmpty())
		{
			OpenMenu();
			SetStatus(Pending);
		}
	}
}

void UNonTitleWidget::NativeDestruct()
{
	if (UNonGameInstance* GI = GetNonGameInstance())
	{
		GI->OnTitleMessage.Remove(TitleMessageHandle);
	}
	TitleMessageHandle.Reset();

	Super::NativeDestruct();
}

FReply UNonTitleWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (!bMenuOpen)
	{
		OnAnyKeyClicked();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UNonTitleWidget::OnAnyKeyClicked()
{
	if (bMenuOpen) return;

	OpenMenu();
	if (Anim_ShowMenu)
	{
		PlayAnimation(Anim_ShowMenu);
	}
}

void UNonTitleWidget::OpenMenu()
{
	bMenuOpen = true;
	if (Btn_AnyKey)       Btn_AnyKey->SetVisibility(ESlateVisibility::Collapsed);
	if (Image_Background) Image_Background->SetRenderOpacity(MenuBackgroundOpacity);
	if (MenuContainer)    MenuContainer->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	RefreshMenu();
}

void UNonTitleWidget::RefreshMenu()
{
	bHasCharacter = false;
	CharacterLabel.Reset();
	if (const USaveGameSubsystem* SaveSys = GetSaveSubsystem())
	{
		if (const UNonSaveGame* Save = SaveSys->LoadCharacterSave())
		{
			bHasCharacter = true;
			CharacterLabel = FString::Printf(TEXT("Lv.%d  %s"), Save->Level, *Save->PlayerName);
		}
	}

	if (Text_Play)
	{
		Text_Play->SetText(bHasCharacter ? LOCTEXT("Continue", "계속하기") : LOCTEXT("NewGame", "새로 시작"));
	}
	if (Btn_NewGame)
	{
		Btn_NewGame->SetVisibility(bHasCharacter ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (Text_Character)
	{
		Text_Character->SetText(FText::FromString(CharacterLabel));
		Text_Character->SetVisibility(bMenuOpen && bHasCharacter ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	SetMenuEnabled(true);
}

void UNonTitleWidget::SetMenuEnabled(bool bEnabled)
{
	if (Btn_Play)    Btn_Play->SetIsEnabled(bEnabled);
	// 방 만들기·참가하기는 캐릭터가 있어야 한다
	if (Btn_Host)    Btn_Host->SetIsEnabled(bEnabled && bHasCharacter);
	if (Btn_Join)    Btn_Join->SetIsEnabled(bEnabled && bHasCharacter);
	if (Btn_NewGame) Btn_NewGame->SetIsEnabled(bEnabled);
	if (Btn_Option)  Btn_Option->SetIsEnabled(bEnabled);
}

void UNonTitleWidget::ShowPanel(UWidget* Panel)
{
	if (Panel_Join)    Panel_Join->SetVisibility(Panel == Panel_Join ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (Panel_Confirm) Panel_Confirm->SetVisibility(Panel == Panel_Confirm ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}

void UNonTitleWidget::SetStatus(const FText& InText)
{
	if (Text_Status)
	{
		Text_Status->SetText(InText);
		Text_Status->SetVisibility(InText.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UNonTitleWidget::OnPlayClicked()
{
	if (!bHasCharacter)
	{
		StartCharacterCreation();
		return;
	}
	if (UNonGameInstance* GI = GetNonGameInstance())
	{
		SetMenuEnabled(false);
		GI->StartSolo();
	}
}

void UNonTitleWidget::OnHostClicked()
{
	if (!bHasCharacter) return;
	if (UNonGameInstance* GI = GetNonGameInstance())
	{
		SetMenuEnabled(false);
		GI->HostRoom();
	}
}

void UNonTitleWidget::OnJoinClicked()
{
	if (!bHasCharacter || !Edit_Address) return;

	SetStatus(FText::GetEmpty());
	// 마지막으로 참가한 주소를 미리 채움
	if (const UNonGameInstance* GI = GetNonGameInstance())
	{
		if (Edit_Address->GetText().IsEmpty() && !GI->HubServerAddress.IsEmpty())
		{
			Edit_Address->SetText(FText::FromString(GI->HubServerAddress));
		}
	}
	ShowPanel(Panel_Join);
	Edit_Address->SetKeyboardFocus();
}

void UNonTitleWidget::OnJoinOkClicked()
{
	UNonGameInstance* GI = GetNonGameInstance();
	if (!GI || !Edit_Address) return;

	const FString Address = Edit_Address->GetText().ToString().TrimStartAndEnd();
	ShowPanel(nullptr);
	if (GI->JoinRoom(Address))
	{
		SetMenuEnabled(false);
		SetStatus(FText::Format(LOCTEXT("Joining", "{0} 에 접속하는 중..."), FText::FromString(Address)));
	}
	else
	{
		SetStatus(LOCTEXT("BadAddress", "주소를 확인해 주세요. 예: 192.168.0.10 또는 192.168.0.10:7777"));
	}
}

void UNonTitleWidget::OnJoinCancelClicked()
{
	ShowPanel(nullptr);
}

void UNonTitleWidget::OnNewGameClicked()
{
	SetStatus(FText::GetEmpty());
	if (Text_Confirm)
	{
		Text_Confirm->SetText(FText::Format(
			LOCTEXT("ConfirmNewGame", "{0}\n새 캐릭터를 만들면 이 캐릭터는 지워지고 되돌릴 수 없습니다.\n새로 시작할까요?"),
			FText::FromString(CharacterLabel)));
	}
	ShowPanel(Panel_Confirm);
}

void UNonTitleWidget::OnConfirmYesClicked()
{
	// 지우는 것은 새 캐릭터를 실제로 만들 때 (생성 화면에서 취소하면 지금 캐릭터가 남음)
	ShowPanel(nullptr);
	StartCharacterCreation();
}

void UNonTitleWidget::OnConfirmNoClicked()
{
	ShowPanel(nullptr);
}

void UNonTitleWidget::OnOptionClicked()
{
	SetStatus(LOCTEXT("OptionsSoon", "설정은 준비 중입니다."));
}

void UNonTitleWidget::OnExitClicked()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, true);
}

void UNonTitleWidget::StartCharacterCreation()
{
	if (ALobbyPlayerController* PC = Cast<ALobbyPlayerController>(GetOwningPlayer()))
	{
		PC->StartCharacterCreation(0);
	}
	else if (ANonPlayerController* NonPC = Cast<ANonPlayerController>(GetOwningPlayer()))
	{
		NonPC->StartCharacterCreation(0);
	}
}

void UNonTitleWidget::HandleTitleMessage(const FText& Message)
{
	// 타이틀 화면이 그대로인 채 접속이 실패한 경우
	OpenMenu();
	SetStatus(Message);
}

USaveGameSubsystem* UNonTitleWidget::GetSaveSubsystem() const
{
	const UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<USaveGameSubsystem>() : nullptr;
}

UNonGameInstance* UNonTitleWidget::GetNonGameInstance() const
{
	return Cast<UNonGameInstance>(GetGameInstance());
}

#undef LOCTEXT_NAMESPACE

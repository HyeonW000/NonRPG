#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "NonTitleWidget.generated.h"

class UButton;
class UTextBlock;
class UWidget;
class UEditableTextBox;
class USaveGameSubsystem;
class UNonGameInstance;

/**
 * 타이틀 화면 (아무 키 -> 메인 메뉴)
 *  [계속하기] 혼자 시작 (세이브가 없으면 "새로 시작" = 캐릭터 생성)
 *  [방 만들기] 친구가 참가할 수 있게 열고 시작 / [참가하기] 주소로 접속
 *  [새로 시작] 확인 후 캐릭터 생성 (생성을 마치면 지금 캐릭터는 지워짐) / [설정] / [종료]
 * 캐릭터는 하나만 쓰므로 (NON-DIS-14) 예전 캐릭터 선택 화면을 대신한다.
 */
UCLASS()
class NON_API UNonTitleWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	/** "아무 키" 화면을 건너뛰고 메뉴를 연다 (게임에서 돌아왔을 때, 캐릭터 생성 뒤) */
	UFUNCTION(BlueprintCallable, Category = "Title")
	void OpenMenu();

	/** 메뉴 아래 안내 문구 (접속 실패 이유 등). 비우면 숨김 */
	UFUNCTION(BlueprintCallable, Category = "Title")
	void SetStatus(const FText& InText);

protected:
	// === 아무 키 ===
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Title")
	TObjectPtr<UButton> Btn_AnyKey;

	// 배경. 메뉴에서는 옅게 해서 뒤의 로비 캐릭터를 보여 준다
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UWidget> Image_Background;

	UPROPERTY(EditAnywhere, Category = "Title")
	float MenuBackgroundOpacity = 0.4f;

	// === 메뉴 ===
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Title")
	TObjectPtr<UWidget> MenuContainer;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Title")
	TObjectPtr<UButton> Btn_Play;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UTextBlock> Text_Play;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UButton> Btn_Host;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UButton> Btn_Join;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UButton> Btn_NewGame;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Title")
	TObjectPtr<UButton> Btn_Option;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Title")
	TObjectPtr<UButton> Btn_Exit;

	/** "Lv.5  이름" */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UTextBlock> Text_Character;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UTextBlock> Text_Status;

	// === 참가하기 창 ===
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UWidget> Panel_Join;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UEditableTextBox> Edit_Address;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UButton> Btn_JoinOk;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UButton> Btn_JoinCancel;

	// === 새로 시작 확인창 ===
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UWidget> Panel_Confirm;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UTextBlock> Text_Confirm;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UButton> Btn_ConfirmYes;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Title")
	TObjectPtr<UButton> Btn_ConfirmNo;

	UPROPERTY(meta = (BindWidgetAnim), Transient)
	TObjectPtr<class UWidgetAnimation> Anim_ShowMenu;

private:
	UFUNCTION() void OnAnyKeyClicked();
	UFUNCTION() void OnPlayClicked();
	UFUNCTION() void OnHostClicked();
	UFUNCTION() void OnJoinClicked();
	UFUNCTION() void OnJoinOkClicked();
	UFUNCTION() void OnJoinCancelClicked();
	UFUNCTION() void OnNewGameClicked();
	UFUNCTION() void OnConfirmYesClicked();
	UFUNCTION() void OnConfirmNoClicked();
	UFUNCTION() void OnOptionClicked();
	UFUNCTION() void OnExitClicked();

	/** 세이브 유무에 맞춰 버튼과 문구를 바꾼다 */
	void RefreshMenu();

	/** 시작·접속 중에는 버튼을 막는다 */
	void SetMenuEnabled(bool bEnabled);

	void ShowPanel(UWidget* Panel);
	void StartCharacterCreation();
	void HandleTitleMessage(const FText& Message);

	USaveGameSubsystem* GetSaveSubsystem() const;
	UNonGameInstance* GetNonGameInstance() const;

	bool bMenuOpen = false;
	bool bHasCharacter = false;
	FString CharacterLabel;
	FDelegateHandle TitleMessageHandle;
};

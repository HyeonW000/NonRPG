#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SystemMenuWidget.generated.h"

class UButton;
class UNonUIManagerComponent;

/**
 * ESC 메뉴 (시스템 메뉴)
 * - 닫기 (Close/Back)
 * - 종료 (Quit)
 */
UCLASS()
class NON_API USystemMenuWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

protected:
    // UI 매니저 캐싱
    TWeakObjectPtr<UNonUIManagerComponent> UIManager;

    // --- Bind Widgets ---
    UPROPERTY(meta = (BindWidgetOptional))
    UButton* CloseButton;

    UPROPERTY(meta = (BindWidgetOptional))
    UButton* QuitButton;

    // 타이틀로 나가기 버튼 (위젯 이름은 예전 그대로 사용)
    UPROPERTY(meta = (BindWidgetOptional))
    UButton* CharacterSelectButton;

    // 전투 중이거나 쓰러진 채 나갈 때 띄우는 확인 창 (TxtMessage, BtnConfirm, BtnCancel). 비어 있으면 바로 나감
    UPROPERTY(EditDefaultsOnly, Category = "Leave")
    TSubclassOf<UUserWidget> LeaveConfirmPopupClass;

    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> LeavePopup;

    /** 확인 창에서 나가기를 누르면 게임 종료(true) / 타이틀로(false) */
    bool bPendingQuit = false;

    /** 확인이 필요하면 창을 띄우고 true */
    bool ShowLeaveConfirmIfNeeded(bool bQuit);
    void CloseLeavePopup();
    void LeaveGame(bool bQuit);

    UFUNCTION() void OnLeaveConfirmed();
    UFUNCTION() void OnLeaveCancelled();

    // --- Functions ---
    UFUNCTION()
    void OnCloseClicked();

    UFUNCTION()
    void OnQuitClicked();

    // [New]
    UFUNCTION()
    void OnCharacterSelectClicked();

public:
    // UI 매니저 주입
    void Init(UNonUIManagerComponent* InUIManager);
};

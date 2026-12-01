#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/Chat/ChatTypes.h"
#include "InGameHUD.generated.h"

class UProgressBar;
class UTextBlock;
class UComboPopupWidget; // [New]
class USkillManagerComponent; // [New]
class UBuffSlotWidget;
class UChatBoxWidget;

USTRUCT(BlueprintType)
struct FActiveBuffInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly)
    FName BuffId;

    UPROPERTY(BlueprintReadOnly)
    FText BuffName;

    UPROPERTY(BlueprintReadOnly)
    UTexture2D* Icon = nullptr;

    UPROPERTY(BlueprintReadOnly)
    float TotalDuration = 0.f;

    UPROPERTY(BlueprintReadOnly)
    float RemainingTime = 0.f;

    UPROPERTY(BlueprintReadOnly)
    TObjectPtr<UBuffSlotWidget> SlotWidget = nullptr;
};

UCLASS()
class NON_API UInGameHUD : public UUserWidget
{
    GENERATED_BODY()

public:
    UInGameHUD(const FObjectInitializer& ObjectInitializer);

    /** 스킬 매니저 컴포넌트와 바인딩하여 콤보 이벤트를 자동 감청합니다. */
    void BindSkillManager(USkillManagerComponent* SkillMgr);


protected:
    virtual void NativeConstruct() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

public:
    /** ASC/UIManager 쪽에서 호출할 함수들 */
    UFUNCTION(BlueprintCallable, Category = "HUD")
    void UpdateHP(float Current, float Max);

    UFUNCTION(BlueprintCallable, Category = "HUD")
    void UpdateMP(float Current, float Max);

    UFUNCTION(BlueprintCallable, Category = "HUD")
    void UpdateSP(float Current, float Max);

    UFUNCTION(BlueprintCallable, Category = "HUD")
    void UpdateEXP(float Current, float Max);

    UFUNCTION(BlueprintCallable, Category = "HUD")
    void UpdateLevel(int32 NewLevel);

    UFUNCTION(BlueprintCallable, Category = "HUD")
    void UpdateCharacterName(const FString& NewName);

    UFUNCTION(BlueprintCallable, Category = "HUD")
    void UpdateClassIcon(class UTexture2D* NewIcon);

    // [New] 타겟 정보 갱신 (Tick에서 호출 권장)
    UFUNCTION(BlueprintCallable, Category = "HUD")
    void UpdateTargetInfo(bool bShow, const FString& Name, float HP, float MaxHP, float Distance);

    // [New] 보스 정보 토글 및 갱신
    UFUNCTION(BlueprintCallable, Category = "HUD|Boss")
    void ShowBossFrame(bool bShow, const FString& BossName = TEXT(""), float HP = 0.f, float MaxHP = 1.f);

    UFUNCTION(BlueprintCallable, Category = "HUD|Boss")
    void UpdateBossHP(float HP, float MaxHP);

    void SetBossName(const FString& BossName);

    /** 보스 그로기 게이지 (설계서 5장 5). 그로기 중에는 바를 가득 채워 강조하고 'TextBlock_BossGroggy' 표시 */
    UFUNCTION(BlueprintCallable, Category = "HUD|Boss")
    void UpdateBossGroggy(float Value, float MaxValue, bool bGroggy);

    // ── [New] 캐스팅 바 ──────────────────────────────────────────

    /** GA_GroundTarget 에서 직접 호출. 캐스팅 바를 보이게 하고 타이머 시작. */
    UFUNCTION(BlueprintCallable, Category = "HUD|Casting")
    void StartCasting(float Duration);

    /** 캐스팅 완료 또는 캔슬 시 호출. 바 숨기기. */
    UFUNCTION(BlueprintCallable, Category = "HUD|Casting")
    void StopCasting();

    /** 현재 캐스팅 중인지 */
    UFUNCTION(BlueprintPure, Category = "HUD|Casting")
    bool IsCasting() const { return bIsCasting; }

    UFUNCTION(BlueprintCallable, Category = "HUD")
    void SetCrosshairVisibility(bool bShow);

    // ── 🔥 [Buff Bar System] 버프 바 시스템 ──
    UFUNCTION(BlueprintCallable, Category = "HUD|Buff")
    void AddOrUpdateBuff(FName BuffId, const FText& BuffName, UTexture2D* Icon, float Duration);

    UFUNCTION(BlueprintCallable, Category = "HUD|Buff")
    void RemoveBuff(FName BuffId);

    // ── 💬 [Chat System] 채팅 시스템 ──
    UFUNCTION(BlueprintCallable, Category = "HUD|Chat")
    void AddChatMessage(const FChatMessage& Message);

    UFUNCTION(BlueprintCallable, Category = "HUD|Chat")
    void FocusChatInput();

    UFUNCTION(BlueprintCallable, Category = "HUD|Chat")
    void UnfocusChatInput();

    UFUNCTION(BlueprintPure, Category = "HUD|Chat")
    bool IsChatInputFocused() const;

protected:
    /* ===== UMG 위젯 바인딩 ===== */

    /** 메인 채팅창 위젯 (WBP_ChatBox 바인딩) */
    UPROPERTY(meta = (BindWidgetOptional))
    UChatBoxWidget* WBP_ChatBox = nullptr;

    // Buff Container (가로 상자: HorizontalBox 등)
    UPROPERTY(meta = (BindWidgetOptional))
    class UPanelWidget* BuffContainer = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "HUD|Buff")
    TSubclassOf<UBuffSlotWidget> BuffSlotWidgetClass;

    TArray<FActiveBuffInfo> ActiveBuffs;

    // HP
    UPROPERTY(meta = (BindWidgetOptional))
    UProgressBar* ProgressBar_HP = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_HPAmount = nullptr;

    // MP
    UPROPERTY(meta = (BindWidgetOptional))
    UProgressBar* ProgressBar_MP = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_MPAmount = nullptr;

    // SP
    UPROPERTY(meta = (BindWidgetOptional))
    UProgressBar* ProgressBar_SP = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_SPAmount = nullptr;

    // EXP
    UPROPERTY(meta = (BindWidgetOptional))
    UProgressBar* ProgressBar_EXP = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_EXP = nullptr;

    // Level
    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_Level = nullptr;

    // Character Name
    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_CharacterName = nullptr;

    // Boss Distance
    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_BossDistance = nullptr;

    // Class Icon
    UPROPERTY(meta = (BindWidgetOptional))
    class UImage* Image_ClassIcon = nullptr;

    /* ===== [New] 연계 스킬 콤보 팝업 위젯 ===== */
    UPROPERTY(meta = (BindWidgetOptional))
    UComboPopupWidget* WBP_ComboPopup = nullptr;

    /** 콤보 아이콘 로드를 위한 스킬 매니저 약 참조 */
    UPROPERTY()
    TWeakObjectPtr<USkillManagerComponent> CurrentSkillManager = nullptr;

    /** 콤보 활성화/만료 감지 델리게이트 핸들러 */
    UFUNCTION()
    void OnComboWindowChangedHandler(FName BaseSkillId, FName NextSkillId, float Duration, float CooldownRemaining, float CooldownTotal);

    /* ===== [New] Target Frame (적 정보) ===== */
    UPROPERTY(meta = (BindWidgetOptional))
    class UOverlay* Overlay_TargetFrame = nullptr; // 전체 컨테이너

    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_TargetName = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UProgressBar* ProgressBar_TargetHP = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_TargetDistance = nullptr;

    /* ===== [New] Boss Frame (보스 전용 UI) ===== */
    UPROPERTY(meta = (BindWidgetOptional))
    class UOverlay* Overlay_BossFrame = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_BossName = nullptr;

    UPROPERTY(meta = (BindWidgetOptional))
    UProgressBar* ProgressBar_BossHP = nullptr;

    /** 보스 HP 바 아래 그로기 게이지 (WBP에 이 이름으로 추가) */
    UPROPERTY(meta = (BindWidgetOptional))
    UProgressBar* ProgressBar_BossGroggy = nullptr;

    /** 그로기 중에만 보이는 "그로기" 표시 (선택) */
    UPROPERTY(meta = (BindWidgetOptional))
    UTextBlock* TextBlock_BossGroggy = nullptr;

    /** 그로기 바 색 (평소 / 그로기 중) */
    UPROPERTY(EditAnywhere, Category = "HUD|Boss")
    FLinearColor BossGroggyFillColor = FLinearColor(1.f, 0.75f, 0.1f, 1.f);

    UPROPERTY(EditAnywhere, Category = "HUD|Boss")
    FLinearColor BossGroggyActiveColor = FLinearColor(1.f, 0.25f, 0.1f, 1.f);

    /* ===== [New] 캐스팅 바 ===== */

    /** WBP 디자이너에서 이름을 'Overlay_CastingBar' 로 맞춰 두세요 */
    UPROPERTY(meta = (BindWidgetOptional))
    class UOverlay* Overlay_CastingBar = nullptr;

    /** WBP 디자이너에서 이름을 'ProgressBar_CastingBar' 로 맞춰 두세요 */
    UPROPERTY(meta = (BindWidgetOptional))
    UProgressBar* ProgressBar_CastingBar = nullptr;

    /* ===== [New] 크로스헤어 ===== */
    UPROPERTY(meta = (BindWidgetOptional))
    class UImage* Image_Crosshair = nullptr;

    // 비절 Casting 실시간 상태
    bool  bIsCasting        = false;
    float CastTotalDuration = 1.f;
    float CastElapsed       = 0.f;

    /* ===== 내부 값 (Target / Display) ===== */

    // HP
    float HP_Current = 0.f;
    float HP_Max = 1.f;
    float HP_DisplayPercent = 0.f;

    // MP
    float MP_Current = 0.f;
    float MP_Max = 1.f;
    float MP_DisplayPercent = 0.f;

    // SP
    float SP_Current = 0.f;
    float SP_Max = 1.f;
    float SP_DisplayPercent = 0.f;

    // EXP
    float EXP_Current = 0.f;

    /** 마지막으로 받은 경험치 값 (레벨이 나중에 도착하면 다시 그림) */
    float LastExp = 0.f;
    float LastExpMax = 0.f;
    float EXP_Max = 1.f;
    float EXP_DisplayPercent = 0.f;

    // Boss HP
    float BossHP_Current = 0.f;
    float BossHP_Max = 1.f;
    float BossHP_DisplayPercent = 0.f;

    // Level
    int32 CurrentLevel = 1;

    /** 바 보간 속도 (전부 공통) */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD", meta = (AllowPrivateAccess = "true"))
    float BarLerpSpeed = 6.f;
};

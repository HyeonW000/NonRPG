#include "UI/DraggableWindowBase.h"

#include "Core/NonUIManagerComponent.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"

#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Components/Widget.h"
#include "Engine/GameViewportClient.h"

#include "Widgets/SViewport.h"
#include "Widgets/SWidget.h"
// 공용 유틸 (GetGameViewportSViewport 단일화)
#include "UI/UIViewportUtils.h"

UDraggableWindowBase::UDraggableWindowBase(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetIsFocusable(false);
}

void UDraggableWindowBase::NativeConstruct()
{
    Super::NativeConstruct();

    if (!UIManager.IsValid())
    {
        if (APlayerController* PC = GetOwningPlayer())
        {
            if (APawn* Pawn = PC->GetPawn())
            {
                if (UNonUIManagerComponent* Found = Pawn->FindComponentByClass<UNonUIManagerComponent>())
                {
                    UIManager = Found;
                }
            }
        }
    }

    if (CloseButton)
    {
        CloseButton->OnClicked.RemoveAll(this);
        CloseButton->OnPressed.RemoveAll(this);
        CloseButton->OnPressed.AddDynamic(this, &UDraggableWindowBase::OnClosePressed);
        CloseButton->OnClicked.AddDynamic(this, &UDraggableWindowBase::OnCloseClicked);

        CloseButton->SetClickMethod(EButtonClickMethod::PreciseClick);
        CloseButton->SetTouchMethod(EButtonTouchMethod::PreciseTap);
        CloseButton->SetPressMethod(EButtonPressMethod::DownAndUp);
    }
    if (TitleText)
    {
        TitleText->SetText(Title);
    }
    if (TitleIcon && TitleIconTexture)
    {
        TitleIcon->SetBrushFromTexture(TitleIconTexture);
    }

    bDragging = false;
    LastViewSize = FVector2D::ZeroVector;
    LoadWindowPos();

    // 마지막으로 옮긴 위치, 없으면 기본 위치 (화면 안으로 맞추는 것은 NativeTick)
    if (LastWindowPos.X >= 0.f && LastWindowPos.Y >= 0.f)
    {
        ApplyWindowPos(LastWindowPos);
    }
    else if (DefaultWindowPos.X >= 0.f && DefaultWindowPos.Y >= 0.f)
    {
        ApplyWindowPos(DefaultWindowPos);
    }
}

namespace
{
    const TCHAR* WindowLayoutSection = TEXT("/Script/Non.WindowLayout");
}

void UDraggableWindowBase::LoadWindowPos()
{
    if (bPosLoaded || !GConfig)
    {
        return;
    }
    bPosLoaded = true;
    FVector2D Saved;
    if (GConfig->GetVector2D(WindowLayoutSection, *GetClass()->GetName(), Saved, GGameUserSettingsIni))
    {
        LastWindowPos = Saved;
    }
}

void UDraggableWindowBase::EndDrag()
{
    bDragging = false;
    if (GConfig && LastWindowPos.X >= 0.f && LastWindowPos.Y >= 0.f)
    {
        GConfig->SetVector2D(WindowLayoutSection, *GetClass()->GetName(), LastWindowPos, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
}

FVector2D UDraggableWindowBase::GetViewSize() const
{
    const float Scale = UWidgetLayoutLibrary::GetViewportScale(this);
    return Scale > 0.f ? UWidgetLayoutLibrary::GetViewportSize(const_cast<UDraggableWindowBase*>(this)) / Scale : FVector2D::ZeroVector;
}

void UDraggableWindowBase::ApplyWindowPos(const FVector2D& Pos)
{
    SetAnchorsInViewport(FAnchors(0.f, 0.f, 0.f, 0.f));
    SetAlignmentInViewport(FVector2D(0.f, 0.f));
    SetPositionInViewport(Pos, /*bRemoveDPIScale=*/false);
}

FVector2D UDraggableWindowBase::ClampPos(const FVector2D& Pos, const FGeometry& Geometry) const
{
    const FVector2D ViewSize = GetViewSize();
    return ViewSize.IsNearlyZero() ? Pos
        : UNonUIManagerComponent::ClampToViewport(Pos, ViewSize, FVector2D(Geometry.GetLocalSize()));
}

FReply UDraggableWindowBase::NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    // 창 어디를 눌러도 맨 앞으로
    if (UIManager.IsValid())
    {
        UIManager->RaiseWindow(this);
    }

    if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        // ── Close 버튼 클릭일 때만 처리 ──
        if (IsOnCloseButton(InMouseEvent))
        {
            if (APlayerController* PC = GetOwningPlayer())
            {
                UIViewportUtils::SetGameAndUIInput(PC);
            }

            if (TSharedPtr<SViewport> Viewport = UIViewportUtils::GetGameViewportSViewport(GetWorld()))
            {
                const uint32 UserIdx = FSlateApplication::Get().GetUserIndexForKeyboard();
                FSlateApplication::Get().SetUserFocus(
                    UserIdx,
                    StaticCastSharedRef<SWidget>(Viewport.ToSharedRef()),
                    EFocusCause::SetDirectly);
            }

            CloseWindow();
            return FReply::Handled();
        }
    }

    return Super::NativeOnPreviewMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UDraggableWindowBase::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    // 왼쪽 마우스 클릭 + 타이틀바 조작 시 드래그 시작
    if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && IsOnTitleBarExcludingClose(InMouseEvent))
    {
        if (UWorld* World = GetWorld())
        {
            FVector2D DummyPixel;
            USlateBlueprintLibrary::AbsoluteToViewport(World, InGeometry.GetAbsolutePosition(), DummyPixel, DragStartWindowPos);
            
            // 드래그 시작 시 마우스 뷰포트 좌표 구하기
            USlateBlueprintLibrary::AbsoluteToViewport(World, InMouseEvent.GetScreenSpacePosition(), DummyPixel, DragStartMousePos);
        }

        // 앵커를 왼쪽 위로 맞춤 (맨 앞으로 올리는 것은 NativeOnPreviewMouseButtonDown)
        ApplyWindowPos(DragStartWindowPos);

        if (UWorld* World = GetWorld())
        {
            bDragging = true;

            if (APlayerController* PC = GetOwningPlayer())
            {
                UIViewportUtils::SetGameAndUIInput(PC);
            }

            // 마우스 캡처 시작
            if (TSharedPtr<SViewport> Viewport = UIViewportUtils::GetGameViewportSViewport(World))
            {
                TSharedPtr<SWidget> ThisSlate = GetCachedWidget();
                FReply Reply = FReply::Handled()
                    .SetUserFocus(StaticCastSharedRef<SWidget>(Viewport.ToSharedRef()), EFocusCause::SetDirectly);

                if (ThisSlate.IsValid())
                {
                    Reply = Reply.CaptureMouse(ThisSlate.ToSharedRef());
                }
                return Reply;
            }
        }
    }

    return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UDraggableWindowBase::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (bDragging && InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        EndDrag();

        if (TSharedPtr<SWidget> ThisSlate = GetCachedWidget())
        {
            return FReply::Handled().ReleaseMouseCapture();
        }

        return FReply::Handled();
    }

    return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UDraggableWindowBase::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);

    // 처음 보일 때와 화면 크기가 바뀔 때: 원하는 위치를 화면 안으로 맞춤
    const FVector2D ViewSize = GetViewSize();
    if (!ViewSize.Equals(LastViewSize, 0.5f) && !MyGeometry.GetLocalSize().IsNearlyZero())
    {
        LastViewSize = ViewSize;
        const FVector2D Pos = LastWindowPos.X >= 0.f && LastWindowPos.Y >= 0.f ? LastWindowPos : DefaultWindowPos;
        if (Pos.X >= 0.f && Pos.Y >= 0.f)
        {
            ApplyWindowPos(ClampPos(Pos, MyGeometry));
        }
    }

    if (!bDragging) return;

    // 버튼을 뗀 것을 놓쳤으면(Alt+Tab, 드래그 중 창 닫기 등) 드래그를 끝낸다
    if (!FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton))
    {
        EndDrag();
        return;
    }

    if (UWorld* World = GetWorld())
    {
        // 현재 절대 커서 좌표 ➡️ 뷰포트 좌표 변환
        const FVector2D CursorAbs = FSlateApplication::Get().GetCursorPos();
        FVector2D DummyPixel, CurMouseViewport;
        USlateBlueprintLibrary::AbsoluteToViewport(World, CursorAbs, DummyPixel, CurMouseViewport);

        // 드래그 시작 시점 대비 마우스 이동 델타값
        const FVector2D Delta = CurMouseViewport - DragStartMousePos;

        // 최종 새 위치 (화면 밖으로 나가지 않게)
        const FVector2D NewPos = ClampPos(DragStartWindowPos + Delta, MyGeometry);

        LastWindowPos = NewPos; // 드래그 중인 최종 위치 저장
        ApplyWindowPos(NewPos);
    }
}

bool UDraggableWindowBase::IsOnTitleBarExcludingClose(const FPointerEvent& E) const
{
    if (!TitleBarArea) return false;

    const FVector2D Screen = E.GetScreenSpacePosition();

    if (CloseButton)
    {
        const FGeometry& CloseGeo = CloseButton->GetCachedGeometry();
        if (CloseGeo.IsUnderLocation(Screen))
        {
            return false;
        }
    }

    const FGeometry& TitleGeo = TitleBarArea->GetCachedGeometry();
    return TitleGeo.IsUnderLocation(Screen);
}

void UDraggableWindowBase::OnClosePressed()
{
    if (APlayerController* PC = GetOwningPlayer())
    {
        UIViewportUtils::SetGameAndUIInput(PC);
    }

    if (TSharedPtr<SViewport> Viewport = UIViewportUtils::GetGameViewportSViewport(GetWorld()))
    {
        const uint32 UserIdx = FSlateApplication::Get().GetUserIndexForKeyboard();
        FSlateApplication::Get().SetUserFocus(
            UserIdx,
            StaticCastSharedRef<SWidget>(Viewport.ToSharedRef()),
            EFocusCause::SetDirectly
        );
    }
}

void UDraggableWindowBase::OnCloseClicked()
{
    CloseWindow();

    if (TSharedPtr<SViewport> Viewport = UIViewportUtils::GetGameViewportSViewport(GetWorld()))
    {
        const uint32 UserIdx = FSlateApplication::Get().GetUserIndexForKeyboard();
        FSlateApplication::Get().SetUserFocus(
            UserIdx,
            StaticCastSharedRef<SWidget>(Viewport.ToSharedRef()),
            EFocusCause::SetDirectly
        );
    }
}

void UDraggableWindowBase::CloseWindow()
{
    if (UIManager.IsValid())
    {
        UIManager->NotifyWindowClosed(this);
    }
    else
    {
        SetVisibility(ESlateVisibility::Collapsed);
    }
}

void UDraggableWindowBase::BringToFront()
{
    if (UIManager.IsValid())
    {
        UIManager->BringToFront(this);
    }
}

bool UDraggableWindowBase::IsOnCloseButton(const FPointerEvent& E) const
{
    if (!CloseButton) return false;
    const FGeometry& CloseGeo = CloseButton->GetCachedGeometry();
    return CloseGeo.IsUnderLocation(E.GetScreenSpacePosition());
}

void UDraggableWindowBase::SetTitle(const FText& InTitle)
{
    Title = InTitle;

    if (TitleText)
    {
        TitleText->SetText(Title);
    }
    else
    {
        BP_OnTitleChanged(Title);
    }
}

void UDraggableWindowBase::SetTitleIcon(UTexture2D* InTexture)
{
    TitleIconTexture = InTexture;
    if (TitleIcon)
    {
        TitleIcon->SetBrushFromTexture(InTexture);
    }
}
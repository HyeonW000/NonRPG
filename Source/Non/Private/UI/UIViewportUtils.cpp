#include "UI/UIViewportUtils.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWidget.h"

namespace UIViewportUtils
{
    TSharedPtr<SViewport> GetGameViewportSViewport(UWorld* World)
    {
        if (!World) return nullptr;

        UGameViewportClient* GVC = nullptr;

        // 1) 우선 현재 월드의 로컬 플레이어에서 ViewportClient를 얻기
        if (ULocalPlayer* LP = World->GetFirstLocalPlayerFromController())
        {
            GVC = LP->ViewportClient;
        }

        // 2) 실패하면 전역 GEngine의 GameViewport를 폴백
        if (!GVC && GEngine)
        {
            GVC = GEngine->GameViewport;
        }

        if (!GVC) return nullptr;

        // UE5.5: GetGameViewportWidget()은 TSharedPtr<SWidget> 반환
        TSharedPtr<SWidget> W = GVC->GetGameViewportWidget();
        if (!W.IsValid()) return nullptr;

        // 대개 SViewport이므로 캐스팅 시도
        TSharedPtr<SViewport> SV = StaticCastSharedPtr<SViewport>(W);
        return SV;
    }
}

bool UIViewportUtils::GetGameViewportPixelSize(UWorld* World, FVector2D& OutPixelSize)
{
    OutPixelSize = FVector2D::ZeroVector;

    if (!World) return false;

    UGameViewportClient* GVC = nullptr;
    if (ULocalPlayer* LP = World->GetFirstLocalPlayerFromController())
    {
        GVC = LP->ViewportClient;
    }
    if (!GVC && GEngine)
    {
        GVC = GEngine->GameViewport;
    }
    if (!GVC || !GVC->Viewport) return false;

    const FIntPoint P = GVC->Viewport->GetSizeXY();
    OutPixelSize = FVector2D((float)P.X, (float)P.Y);
    return (P.X > 0 && P.Y > 0);
}

void UIViewportUtils::SetGameAndUIInput(APlayerController* PC)
{
    if (!PC) return;
    FInputModeGameAndUI Mode;
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    Mode.SetHideCursorDuringCapture(false);
    Mode.SetWidgetToFocus(nullptr);
    PC->SetInputMode(Mode);
}

void UIViewportUtils::SetGameOnlyInput(APlayerController* PC)
{
    if (!PC) return;
    PC->SetShowMouseCursor(false);
    PC->SetInputMode(FInputModeGameOnly{});
    PC->bEnableClickEvents = false;
    PC->bEnableMouseOverEvents = false;
    if (UWorld* World = PC->GetWorld())
    {
        if (UGameViewportClient* Viewport = World->GetGameViewport())
        {
            Viewport->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown);
        }
    }
}

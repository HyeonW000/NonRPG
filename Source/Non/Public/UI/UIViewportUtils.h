#pragma once
#include "CoreMinimal.h"
#include "Widgets/SViewport.h"

namespace UIViewportUtils
{
    /** 현재 월드의 게임 SViewport 위젯을 얻는다. 실패 시 nullptr */
    TSharedPtr<SViewport> GetGameViewportSViewport(UWorld* World);

    bool GetGameViewportPixelSize(UWorld* World, FVector2D& OutPixelSize);

    /**
     * 커서를 쓰는 입력 (게임 + UI). 누르는 동안만 캡처하므로 UI 밖의 한 번 클릭도 게임에 전달된다.
     * (캡처 없음(NoCapture)으로 두면 엔진이 더블클릭만 게임에 전달함)
     */
    void SetGameAndUIInput(APlayerController* PC);

    /** 커서 없는 게임 입력: 커서 숨김, 마우스 캡처 복구 */
    void SetGameOnlyInput(APlayerController* PC);
}

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "LobbyPlayerController.generated.h"

/**
 * 로비(캐릭터 생성 화면) 전용 플레이어 컨트롤러
 * - 마우스 커서 표시
 * - UI 입력 모드 설정
 */
UCLASS()
class NON_API ALobbyPlayerController : public APlayerController
{
	GENERATED_BODY()
	
public:
	ALobbyPlayerController();

protected:
	virtual void BeginPlay() override;

public:
	// [New] 타이틀 화면 위젯 (Press Any Key)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TSubclassOf<class UUserWidget> TitleWidgetClass;

	// [New] 캐릭터 생성 화면 위젯
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TSubclassOf<class UUserWidget> CharacterCreationWidgetClass;

	// 현재 떠있는 위젯 관리
	UPROPERTY(BlueprintReadOnly, Category = "UI")
	TObjectPtr<class UUserWidget> CurrentWidget;

	/** 타이틀을 띄운다. bOpenMenu면 "아무 키"를 건너뛰고 메뉴부터 */
	UFUNCTION(BlueprintCallable, Category = "UI")
	void ShowTitle(bool bOpenMenu);

	/** 로비에 서 있는 내 캐릭터(LobbyChar0)를 세이브에 맞춘다. 세이브가 없으면 숨김. 캐릭터는 하나라 LobbyChar1·2는 항상 숨김 */
	UFUNCTION(BlueprintCallable, Category = "UI")
	void RefreshLobbyCharacter();


	// [New] 캐릭터 선택창 -> 캐릭터 생성창으로 전환 (BP에서 호출)
	// [Fix] 슬롯 번호(0, 1, 2)를 전달받아야 제대로 저장할 수 있음
	UFUNCTION(BlueprintCallable, Category = "UI")
	void StartCharacterCreation(int32 SlotIndex = 0);

	// [New] 캐릭터 생성 완료 후 카메라 복구 및 UI 전환을 위해 호출 (BP에서 호출)
	UFUNCTION(BlueprintCallable, Category = "UI")
	void OnCharacterCreationFinished();

	// [New] 특정 태그를 가진 카메라로 시점 전환 (BP에서 호출 가능)
	UFUNCTION(BlueprintCallable, Category = "View")
	void SetViewToCameraWithTag(FName Tag, float BlendTime = 0.0f);

protected:
	// [New] 로비(타이틀/선택)에서 사용할 카메라 액터의 태그 (기본값: LobbyCamera)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "View")
	FName LobbyCameraTag = TEXT("LobbyCamera");

	// [New] 캐릭터 생성 시 사용할 카메라 액터의 태그 (기본값: CreationCamera)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "View")
	FName CreationCameraTag = TEXT("CreationCamera");

public:
    // [New] 게임 시작 요청 (서버 트래블)
    UFUNCTION(Server, Reliable, BlueprintCallable)
    void ServerStartGame(const FString& MapName);

private:
	// [Optimization] 매번 태그로 검색하지 않도록 캐싱해둘 변수
	UPROPERTY()
	TObjectPtr<AActor> CachedLobbyCameraActor;

	UPROPERTY()
	TObjectPtr<AActor> CachedCreationCameraActor;
};

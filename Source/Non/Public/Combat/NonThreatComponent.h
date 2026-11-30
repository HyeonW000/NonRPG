#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "NonThreatComponent.generated.h"

class ANonCharacterBase;

/**
 * 몬스터 하나가 가진 어그로 점수표 (설계서 6장). 서버에서만 계산하고 복제하지 않는다.
 * 실제 대상 변경은 BTService_UpdateTarget이 이 컴포넌트에 물어보고 처리한다.
 */
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class NON_API UNonThreatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UNonThreatComponent();

	/** 준 피해 1당 점수 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.0"))
	float DamageThreatScale = 1.f;

	/** 맞은 피해 1당 점수 (가드로 줄기 전 피해 기준) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.0"))
	float ReceivedThreatScale = 0.5f;

	/** 초당 줄어드는 비율 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.0", ClampMax = "0.99"))
	float DecayPerSecond = 0.05f;

	/** 다른 사람의 점수가 현재 대상의 몇 배를 넘으면 바꿀지: 일반 몬스터 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "1.0"))
	float SwitchRatio = 1.3f;

	/** 다른 사람의 점수가 현재 대상의 몇 배를 넘으면 바꿀지: 보스 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "1.0"))
	float BossSwitchRatio = 1.1f;

	/** 대상을 바꾼 뒤 다시 바꾸지 않는 시간 (도발은 예외) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.0"))
	float MinSwitchInterval = 3.f;

	/** 도발: 다른 사람 최고 점수의 몇 배로 올릴지 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "1.0"))
	float TauntRatio = 1.3f;

	/** 패링 성공: 최고 점수의 몇 배를 더할지 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Threat", meta = (ClampMin = "0.0"))
	float ParryBonusRatio = 0.15f;

	/** 마지막으로 대상을 잡거나 바꾼 시각 (몬스터마다 따로) */
	float LastSwitchTime = -1.f;

	/** 준 피해 (Multiplier = 스킬 어그로 배율) */
	void AddDamageThreat(ANonCharacterBase* Player, float Damage, float Multiplier);

	/** 맞은 피해 (가드로 줄기 전) */
	void AddReceivedThreat(ANonCharacterBase* Player, float RawDamage);

	/** 패링 성공 보너스 */
	void AddParryThreat(ANonCharacterBase* Player);

	/** 도발: 점수를 올리고 Duration초 동안 이 사람만 노림. 나중에 쓴 도발이 이김 */
	UFUNCTION(BlueprintCallable, Category = "Threat")
	void ApplyTaunt(ANonCharacterBase* Player, float Duration);

	/** 지금 도발 중인 사람 (범위 안에 있고 시간이 남았을 때). 없으면 nullptr */
	ANonCharacterBase* GetActiveTaunter(float MaxRange) const;

	/** 점수표와 도발을 모두 지움 (복귀, 사망) */
	UFUNCTION(BlueprintCallable, Category = "Threat")
	void ClearThreat();

	/** 한 사람만 지움 (그 사람이 죽음) */
	void RemovePlayer(const ANonCharacterBase* Player);

	UFUNCTION(BlueprintPure, Category = "Threat")
	float GetThreat(const ANonCharacterBase* Player) const;

	/** 지금 대상을 유지할지 바꿀지. 바꿀 사람이 없으면 Current를 그대로 돌려준다 */
	ANonCharacterBase* EvaluateTarget(ANonCharacterBase* Current, float MaxRange) const;

	/** Excluded를 뺀, 범위 안에서 점수가 가장 높은 사람 (도발 중인 사람 우선). 없으면 nullptr */
	ANonCharacterBase* FindNextTarget(const AActor* Excluded, float MaxRange) const;

private:
	struct FThreatEntry
	{
		TWeakObjectPtr<ANonCharacterBase> Player;
		float Threat = 0.f;
	};

	TArray<FThreatEntry> Entries;
	float LastDecayTime = 0.f;

	TWeakObjectPtr<ANonCharacterBase> TauntTarget;
	float TauntUntil = -1.f;

	bool HasOwnerAuthority() const;
	float GetNow() const;

	/** 지난 시간만큼 줄이고 사라진 사람을 정리 (점수를 바꾸기 전에 호출) */
	void ApplyDecay();
	float GetTopThreat() const;
	void AddThreat(ANonCharacterBase* Player, float Amount);
	bool IsValidCandidate(const ANonCharacterBase* Player, float MaxRange) const;
};

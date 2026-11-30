#include "Combat/NonThreatComponent.h"
#include "Character/NonCharacterBase.h"
#include "Character/EnemyCharacter.h"
#include "AbilitySystemComponent.h"
#include "Engine/World.h"

UNonThreatComponent::UNonThreatComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool UNonThreatComponent::HasOwnerAuthority() const
{
	return GetOwner() && GetOwner()->HasAuthority();
}

float UNonThreatComponent::GetNow() const
{
	return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
}

void UNonThreatComponent::ApplyDecay()
{
	const float Now = GetNow();
	const float Elapsed = Now - LastDecayTime;
	LastDecayTime = Now;

	Entries.RemoveAll([](const FThreatEntry& E) { return !E.Player.IsValid(); });
	if (Elapsed <= 0.f || DecayPerSecond <= 0.f)
	{
		return;
	}
	const float Factor = FMath::Pow(1.f - DecayPerSecond, Elapsed);
	for (FThreatEntry& E : Entries)
	{
		E.Threat *= Factor;
	}
}

float UNonThreatComponent::GetTopThreat() const
{
	float Top = 0.f;
	for (const FThreatEntry& E : Entries)
	{
		Top = FMath::Max(Top, E.Threat);
	}
	return Top;
}

void UNonThreatComponent::AddThreat(ANonCharacterBase* Player, float Amount)
{
	if (!Player || Amount <= 0.f || Player->IsDead())
	{
		return;
	}
	for (FThreatEntry& E : Entries)
	{
		if (E.Player.Get() == Player)
		{
			E.Threat += Amount;
			return;
		}
	}
	FThreatEntry NewEntry;
	NewEntry.Player = Player;
	NewEntry.Threat = Amount;
	Entries.Add(NewEntry);
}

void UNonThreatComponent::AddDamageThreat(ANonCharacterBase* Player, float Damage, float Multiplier)
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	ApplyDecay();
	AddThreat(Player, Damage * DamageThreatScale * FMath::Max(0.f, Multiplier));
}

void UNonThreatComponent::AddReceivedThreat(ANonCharacterBase* Player, float RawDamage)
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	ApplyDecay();
	AddThreat(Player, RawDamage * ReceivedThreatScale);
}

void UNonThreatComponent::AddParryThreat(ANonCharacterBase* Player)
{
	if (!HasOwnerAuthority())
	{
		return;
	}
	ApplyDecay();
	// 아직 아무도 점수가 없으면 최소 1
	AddThreat(Player, FMath::Max(1.f, GetTopThreat() * ParryBonusRatio));
}

void UNonThreatComponent::ApplyTaunt(ANonCharacterBase* Player, float Duration)
{
	if (!HasOwnerAuthority() || !Player || Player->IsDead() || Duration <= 0.f)
	{
		return;
	}
	ApplyDecay();

	// 다른 사람들의 최고 점수 기준. 내 점수가 이미 더 높으면 그대로
	float TopOther = 0.f;
	for (const FThreatEntry& E : Entries)
	{
		if (E.Player.Get() != Player)
		{
			TopOther = FMath::Max(TopOther, E.Threat);
		}
	}
	const float Wanted = FMath::Max(1.f, TopOther * TauntRatio);
	AddThreat(Player, Wanted - GetThreat(Player));

	TauntTarget = Player;
	TauntUntil = GetNow() + Duration;
}

void UNonThreatComponent::ClearThreat()
{
	Entries.Reset();
	TauntTarget.Reset();
	TauntUntil = -1.f;
}

void UNonThreatComponent::RemovePlayer(const ANonCharacterBase* Player)
{
	Entries.RemoveAll([Player](const FThreatEntry& E) { return !E.Player.IsValid() || E.Player.Get() == Player; });
	if (TauntTarget.Get() == Player)
	{
		TauntTarget.Reset();
		TauntUntil = -1.f;
	}
}

float UNonThreatComponent::GetThreat(const ANonCharacterBase* Player) const
{
	for (const FThreatEntry& E : Entries)
	{
		if (E.Player.Get() == Player)
		{
			// 마지막 갱신 뒤 지난 시간만큼 줄인 값
			return E.Threat * FMath::Pow(1.f - DecayPerSecond, FMath::Max(0.f, GetNow() - LastDecayTime));
		}
	}
	return 0.f;
}

bool UNonThreatComponent::IsValidCandidate(const ANonCharacterBase* Player, float MaxRange) const
{
	if (!Player || Player->IsDead() || !GetOwner())
	{
		return false;
	}
	static const FGameplayTag StealthTag = FGameplayTag::RequestGameplayTag(TEXT("State.Stealth"), false);
	const UAbilitySystemComponent* ASC = Player->GetAbilitySystemComponent();
	if (ASC && StealthTag.IsValid() && ASC->HasMatchingGameplayTag(StealthTag))
	{
		return false;
	}
	return FVector::Dist2D(GetOwner()->GetActorLocation(), Player->GetActorLocation()) <= MaxRange;
}

ANonCharacterBase* UNonThreatComponent::GetActiveTaunter(float MaxRange) const
{
	ANonCharacterBase* Taunter = TauntTarget.Get();
	return (Taunter && GetNow() < TauntUntil && IsValidCandidate(Taunter, MaxRange)) ? Taunter : nullptr;
}

ANonCharacterBase* UNonThreatComponent::FindNextTarget(const AActor* Excluded, float MaxRange) const
{
	ANonCharacterBase* Taunter = GetActiveTaunter(MaxRange);
	if (Taunter && Taunter != Excluded)
	{
		return Taunter;
	}

	ANonCharacterBase* Best = nullptr;
	float BestThreat = 0.f;
	for (const FThreatEntry& E : Entries)
	{
		ANonCharacterBase* Player = E.Player.Get();
		if (Player && Player != Excluded && E.Threat > BestThreat && IsValidCandidate(Player, MaxRange))
		{
			Best = Player;
			BestThreat = E.Threat;
		}
	}
	return Best;
}

ANonCharacterBase* UNonThreatComponent::EvaluateTarget(ANonCharacterBase* Current, float MaxRange) const
{
	// 도발 중: 그 사람만 (유지 시간 무시)
	if (ANonCharacterBase* Taunter = GetActiveTaunter(MaxRange))
	{
		return Taunter;
	}

	if (GetNow() - LastSwitchTime < MinSwitchInterval)
	{
		return Current;
	}

	ANonCharacterBase* Next = FindNextTarget(Current, MaxRange);
	if (!Next)
	{
		return Current;
	}
	const AEnemyCharacter* Enemy = Cast<AEnemyCharacter>(GetOwner());
	const float Ratio = (Enemy && Enemy->IsBoss()) ? BossSwitchRatio : SwitchRatio;
	return (GetThreat(Next) > GetThreat(Current) * Ratio) ? Next : Current;
}

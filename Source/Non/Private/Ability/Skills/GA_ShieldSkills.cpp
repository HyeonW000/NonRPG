#include "Ability/Skills/GA_ShieldSkills.h"
#include "Ability/GE_SkillEffects.h"
#include "AbilitySystemComponent.h"
#include "Character/EnemyCharacter.h"
#include "Character/NonCharacterBase.h"
#include "Core/NonGameplayTags.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Skill/SkillTypes.h"

UGA_ShieldSkill::UGA_ShieldSkill()
{
    ReplicationPolicy = EGameplayAbilityReplicationPolicy::ReplicateYes;
    bServerRespectsRemoteAbilityCancellation = true;

    FGameplayTagContainer AssetTags;
    AssetTags.AddTag(NonTags::Ability_Skill.GetTag());
    SetAssetTags(AssetTags);

    BlockAbilitiesWithTag.AddTag(NonTags::Ability_Attack.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_Combo.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_Combo1.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_Combo2.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_Combo3.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_Dodge.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_Guard.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_HitReaction.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_Skill.GetTag());
    BlockAbilitiesWithTag.AddTag(NonTags::Ability_ToggleWeapon.GetTag());

    ActivationRequiredTags.AddTag(NonTags::State_Armed_Sword.GetTag());
    ActivationRequiredTags.AddTag(NonTags::State_Armed_Shield.GetTag());

    ActivationBlockedTags.AddTag(NonTags::State_Jump.GetTag());
    ActivationBlockedTags.AddTag(NonTags::State_Skill.GetTag());
}

// ── 가로채기 ────────────────────────────────────────────────────

ANonCharacterBase* UGA_Intercept::FindAlly(const AActor* Caster) const
{
    ANonCharacterBase* Best = nullptr;
    float BestDistSq = FMath::Square(Range);
    if (!Caster || !Caster->GetWorld())
    {
        return nullptr;
    }
    for (TActorIterator<ANonCharacterBase> It(Caster->GetWorld()); It; ++It)
    {
        ANonCharacterBase* Other = *It;
        if (Other == Caster || Other->IsDead() || !Other->IsPlayerControlled())
        {
            // 다른 화면의 플레이어는 컨트롤러가 없으므로 플레이어 상태로 판단
            if (Other == Caster || Other->IsDead() || !Other->GetPlayerState())
            {
                continue;
            }
        }
        const float DistSq = FVector::DistSquared2D(Other->GetActorLocation(), Caster->GetActorLocation());
        if (DistSq < BestDistSq)
        {
            BestDistSq = DistSq;
            Best = Other;
        }
    }
    return Best;
}

bool UGA_Intercept::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                       const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
                                       FGameplayTagContainer* OptionalRelevantTags) const
{
    if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
    {
        return false;
    }
    const APawn* Caster = ActorInfo ? Cast<APawn>(ActorInfo->AvatarActor.Get()) : nullptr;
    if (!FindAlly(Caster))
    {
        if (GEngine && Caster && Caster->IsLocallyControlled())
        {
            GEngine->AddOnScreenDebugMessage(0x1A7E, 2.5f, FColor::Orange, TEXT("가로챌 아군이 12m 안에 없습니다."));
        }
        return false;
    }
    return true;
}

void UGA_Intercept::OnSkillCommitted()
{
    ANonCharacterBase* Caster = Cast<ANonCharacterBase>(GetAvatarActorFromActorInfo());
    ANonCharacterBase* Ally = FindAlly(Caster);
    if (!Caster || !Ally)
    {
        return;
    }

    // 아군을 노리는(없으면 가장 가까운) 적 쪽으로 아군 앞에 섬
    const AEnemyCharacter* Threat = nullptr;
    float BestScore = FMath::Square(1500.f);
    for (TActorIterator<AEnemyCharacter> It(Caster->GetWorld()); It; ++It)
    {
        if (It->IsDead())
        {
            continue;
        }
        float Score = FVector::DistSquared2D(It->GetActorLocation(), Ally->GetActorLocation());
        if (It->GetAggroTarget() == Ally)
        {
            Score *= 0.25f;
        }
        if (Score < BestScore)
        {
            BestScore = Score;
            Threat = *It;
        }
    }
    FVector Side = Threat ? (Threat->GetActorLocation() - Ally->GetActorLocation()).GetSafeNormal2D()
                          : (Caster->GetActorLocation() - Ally->GetActorLocation()).GetSafeNormal2D();
    if (Side.IsNearlyZero())
    {
        Side = Ally->GetActorForwardVector();
    }
    if (Caster->HasAuthority())
    {
        // 어빌리티(짧은 몽타주)가 먼저 끝나도 끝까지 달려가게 밀림과 같은 방식으로 이동 (서버 + 본인 화면)
        const FVector ToTarget = Ally->GetActorLocation() + Side * 110.f - Caster->GetActorLocation();
        Caster->ApplyGroundPush(ToTarget.GetSafeNormal2D(), ToTarget.Size2D(), DashTime);
    }

    if (Caster->HasAuthority() && CachedRow)
    {
        const int32 Index = CurrentSkillLevel - 1;
        const float Ratio = CachedRow->Combat.LevelScalars.IsValidIndex(Index) ? CachedRow->Combat.LevelScalars[Index] : 0.5f;
        const float Duration = CachedRow->Buff.BuffDurations.IsValidIndex(Index) ? CachedRow->Buff.BuffDurations[Index] : 3.f;
        Ally->SetInterceptor(Caster, Ratio, Duration);

        // 그 아군을 노리던 적은 나를 노림
        for (TActorIterator<AEnemyCharacter> It(Caster->GetWorld()); It; ++It)
        {
            if (!It->IsDead() && It->GetAggroTarget() == Ally)
            {
                It->OnTaunted(Caster, Duration);
            }
        }
    }
}

// ── 방패 장벽 전개 ──────────────────────────────────────────────

UGA_ShieldBastion::UGA_ShieldBastion()
{
    // 넘어짐·경직·기절 중에도 사용 (사망·잡힘·다른 스킬 중에는 불가)
    ActivationBlockedTags.Reset();
    ActivationBlockedTags.AddTag(NonTags::State_Dead.GetTag());
    ActivationBlockedTags.AddTag(NonTags::State_Grabbed.GetTag());
    ActivationBlockedTags.AddTag(NonTags::State_Skill.GetTag());
}

void UGA_ShieldBastion::OnSkillCommitted()
{
    ANonCharacterBase* Caster = Cast<ANonCharacterBase>(GetAvatarActorFromActorInfo());
    UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
    if (!Caster || !ASC)
    {
        return;
    }

    // 피격을 끊고 일어남 (서버와 본인 화면 모두)
    FGameplayTagContainer HitTags(NonTags::Ability_HitReaction.GetTag());
    ASC->CancelAbilities(&HitTags, nullptr, this);
    ASC->SetLooseGameplayTagCount(NonTags::State_Knockdown.GetTag(), 0);
    if (!bHasRequestedFullBody)
    {
        Caster->SetForceFullBody(true);
        bHasRequestedFullBody = true;
    }

    if (!Caster->HasAuthority())
    {
        return;
    }

    constexpr EGameplayTagReplicationState Rep = EGameplayTagReplicationState::TagAndCountToAll;
    ASC->SetLooseGameplayTagCount(NonTags::State_Stunned.GetTag(), 0, Rep);
    ASC->SetLooseGameplayTagCount(NonTags::State_Groggy.GetTag(), 0, Rep);

    FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UGE_BriefInvincible::StaticClass(), 1.f, ASC->MakeEffectContext());
    if (Spec.IsValid())
    {
        Spec.Data->SetDuration(InvincibleTime, true);
        ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
    }

    for (TActorIterator<AEnemyCharacter> It(Caster->GetWorld()); It; ++It)
    {
        AEnemyCharacter* Enemy = *It;
        if (!Enemy->IsDead() && !Enemy->IsBoss()
            && FVector::DistSquared2D(Enemy->GetActorLocation(), Caster->GetActorLocation()) <= FMath::Square(KnockbackRadius))
        {
            Enemy->ApplyDamageAt(0.f, Caster, Enemy->GetActorLocation(), false, NonTags::Effect_Hit_Knockback.GetTag());
        }
    }
}

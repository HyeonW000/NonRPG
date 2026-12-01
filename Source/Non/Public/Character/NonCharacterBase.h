#pragma once

#include "Ability/NonAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSetTypes.h"
#include "Combat/CombatTypes.h"
#include "Combat/NonGuardComponent.h" // EGuardDir8, FStanceGuardHitMontageMap
#include "CoreMinimal.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "Skill/SkillTypes.h"
#include "Interaction/NonInteractableInterface.h"
#include "Inventory/ItemEnums.h" // EEquipmentSlot
#include "NonCharacterBase.generated.h"

class UNonUIManagerComponent;
class UAbilitySystemComponent;
class UNonAbilitySystemComponent;
class UNonAttributeSet;
class UGameplayAbility;
class UGameplayEffect;
class USpringArmComponent;
class UCameraComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class USoundBase;
class UMaterialInterface;
class AJustDodgeAfterimage;
class UQuickSlotManager;
class UEquipmentComponent;
class UInventoryItem;
struct FAnimMontageInstance;
class ADamageNumberActor;
class USkillManagerComponent;
class UCombatSlotComponent;
class UMotionWarpingComponent;
class UNonGuardComponent;
class UNonDeathComponent;

// EGuardDir8 / FStanceGuardHitMontageMap 은 Combat/NonGuardComponent.h 로 이동

USTRUCT(BlueprintType)
struct FJobAbilitySet {
  GENERATED_BODY()

  // 이 직업이 가지는 GA 목록
  UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Job")
  TArray<TSubclassOf<class UGameplayAbility>> Abilities;
};

// [New] 시작 아이템 목록 래퍼 (TMap Value용)
USTRUCT(BlueprintType)
struct FStartingItemSet {
  GENERATED_BODY()

  UPROPERTY(EditAnywhere, BlueprintReadOnly)
  TArray<TSubclassOf<class UInventoryItem>> Items;
};

// [New] 시작 아이템 목록 래퍼 (TMap Value용)

// [New] 시작 아이템 목록 래퍼 (TMap Value용)
USTRUCT(BlueprintType)
struct NON_API FLevelRequirements {
  GENERATED_BODY()

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Level")
  int32 RequiredLevel = 0;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Level")
  float RequiredExp = 0.f;
};

// 피격 몽타주를 무기 스탠스별로 저장하기 위한 Wrapper 구조체
USTRUCT(BlueprintType)
struct NON_API FHitReactionStanceMap {
  GENERATED_BODY()

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat")
  TMap<FGameplayTag, class UAnimMontage*> Montages;
};

UCLASS()
class NON_API ANonCharacterBase : public ACharacter,
                                  public IAbilitySystemInterface,
                                  public INonInteractableInterface {
  GENERATED_BODY()

public:
  ANonCharacterBase();

  // ── [Interaction] INonInteractableInterface 구현부 ──
  virtual void Interact_Implementation(ANonCharacterBase* Interactor) override;
  virtual FText GetInteractLabel_Implementation() override;
  virtual void SetInteractHighlight_Implementation(bool bEnable) override;

protected:
  virtual void BeginPlay() override;
  virtual void
  EndPlay(const EEndPlayReason::Type EndPlayReason) override; // [New]
  virtual void Tick(float DeltaSeconds) override;
  virtual void PossessedBy(AController *NewController) override;

  // [Multiplayer] 리플리케이션 속성 정의
  virtual void GetLifetimeReplicatedProps(
      TArray<FLifetimeProperty> &OutLifetimeProps) const override;

public:
  // --- [Modular Character Parts] ---
  // 메인 Mesh(GetMesh)를 Master로 쓰고, 아래 부위들이 따라움직임(Master Pose)

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character|Parts")
  TObjectPtr<USkeletalMeshComponent> HeadMesh;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character|Parts")
  TObjectPtr<USkeletalMeshComponent> HairMesh;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character|Parts")
  TObjectPtr<USkeletalMeshComponent> EyebrowsMesh;

  // 상호작용 범위 스피어 (다른 플레이어가 쉽게 조준 및 감지할 수 있도록 보장)
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Interaction")
  TObjectPtr<class USphereComponent> InteractCollision = nullptr;

  // ASC 캐시
  UPROPERTY()
  TObjectPtr<UAbilitySystemComponent> ASC = nullptr;

  // GAS
  virtual UAbilitySystemComponent *GetAbilitySystemComponent() const override;
  const class UNonAttributeSet *GetAttributeSet() const { return AttributeSet; }
  void InitializeAttributes();
  void GiveStartupAbilities();

  // Combo
  void RegisterCurrentComboAbility(class UGA_ComboBase *InAbility);
  void UnregisterCurrentComboAbility(class UGA_ComboBase *InAbility);

  UFUNCTION(BlueprintCallable)
  void SetComboWindowOpen(bool bOpen);
  UFUNCTION(BlueprintCallable, Category = "Combo")
  bool IsComboWindowOpen() const;

  void TryActivateCombo();
  UFUNCTION(BlueprintCallable)
  void BufferComboInput();

  // ── [New] 스윙별 독립 피격 액터 목록 (멀티플레이 공유 노티파이 오염 방지) ──
  void ClearCurrentSwingHitActors();
  bool HasHitActorInCurrentSwing(AActor* Target) const;
  void AddHitActorInCurrentSwing(AActor* Target);

  virtual void SetupPlayerInputComponent(
      class UInputComponent *PlayerInputComponent) override;

  // --- Enhanced Input ---
  // [Refactor] Controller로 이동됨 (필요하다면 다시 살려서 독립적으로 쓸 수도
  // 있음)
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
  class UInputMappingContext *DefaultMappingContext;

  /* Controller로 이관되어 주석 처리 (컴파일 에러 방지용으로 남겨둬도 되지만
  깔끔하게 정리) UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category =
  "Input") class UInputAction* MoveAction;
  ...
  */

  UFUNCTION() void HandleAttackInput(const struct FInputActionValue &Value);
  UFUNCTION() void MoveInput(const FInputActionValue &Value);
  UFUNCTION() void LookInput(const FInputActionValue &Value);

  UFUNCTION() void LevelUp();

  UFUNCTION(BlueprintCallable, Category = "Level") void GainExp(float Amount);

  /** 레벨표에 다음 레벨이 없으면 true (만렙 30, NON-DIS-4) */
  UFUNCTION(BlueprintPure, Category = "Level") bool IsMaxLevel() const;

  // [New] 강제 레벨 설정 및 스탯 갱신 (저장 로드용)
  void SetLevelAndRefreshStats(int32 NewLevel);
  // [New] 캐릭터 전체 초기화 (직업 변경 + 능력치 재설정)
  void InitCharacterData(EJobClass NewJob, int32 NewLevel);
  /** 입장할 때 클라이언트가 보낸 세이브 값을 검사해서 적용 (서버 전용, InitCharacterData 다음에 호출) */
  void ApplySpawnSaveData(const struct FNonSpawnCharacterData &Data);

  // QuickSlot
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
  class UQuickSlotManager *QuickSlotManager;
  UFUNCTION(BlueprintPure, Category = "QuickSlot")
  UQuickSlotManager *GetQuickSlotManager() const { return QuickSlotManager; }

  UFUNCTION(BlueprintPure, Category = "Inventory")
  class UInventoryComponent *GetInventoryComponent() const;

  // === 타겟팅 (Target Frame) ===
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Combat")
  TObjectPtr<class AEnemyCharacter> CurrentTarget;

  // === 크로스헤어 조준 중인 타겟 (적, NPC, 오브젝트 등 통합) ===
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Combat")
  TObjectPtr<class AActor> FocusedActor;

  // [New] 타겟 변경 빈도 제한용 시간
  float LastTargetSetTime = 0.f;

  UFUNCTION(BlueprintCallable, Category = "Combat")
  void SetCombatTarget(class AEnemyCharacter *NewTarget);

  // 적의 추적 대상(AggroTarget)이 나로 바뀌거나 풀릴 때 호출 (로컬 플레이어만 사용)
  void NotifyEnemyAggroChanged(class AEnemyCharacter *Enemy, bool bTargetingMe);

  // 나를 노리는 적 목록 (로컬 전용, 상단 타겟 HUD 대상 선택용)
  TArray<TWeakObjectPtr<class AEnemyCharacter>> AggroingEnemies;

  // 전투 중 상단 타겟 HUD 대상 정리/선택 (Tick에서 호출)
  void UpdateCombatTargetForHUD();

  /** AI 포위 슬롯 관리 컴포넌트 */
  UFUNCTION(BlueprintPure, Category = "Combat|Slot")
  UCombatSlotComponent* GetCombatSlotComponent() const { return CombatSlotComponent; }

  // === 무장 토글 ===
  UFUNCTION(BlueprintCallable, Category = "Combat")
  void ToggleArmed();
  UFUNCTION(BlueprintCallable, Category = "Weapon")
  void SetArmed(bool bNewArmed);

  // 주무기를 무장 상태에 맞는 소켓(무장: 손, 해제: 등/허리)으로 옮김. 이미 맞으면 아무것도 안 함
  void ReattachMainWeaponForArmedState(bool bWantArmed);

  // 주무기·보조무기 슬롯이 바뀌면 진행 중인 캐스팅 취소 (서버와 본인 화면 양쪽에서 실행)
  void CancelCastingForWeaponChange();

  UFUNCTION()
  void HandleEquipmentEquippedForCasting(EEquipmentSlot Slot, UInventoryItem *Item);

  UFUNCTION()
  void HandleEquipmentUnequippedForCasting(EEquipmentSlot Slot);
  UFUNCTION(BlueprintPure, Category = "Weapon") bool IsArmed() const {
    return bArmed;
  }

  // Camera Zoom
  UFUNCTION(BlueprintCallable, Category = "Camera")
  void CameraZoom(float Value);

  // [Multiplayer] 디버그용 아이템 추가 RPC (배포 빌드에서는 서버가 무시)
  UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory|Debug")
  void ServerAddItem(FName ItemId, int32 Quantity);

  // [Multiplayer] 디버그용 아이템 일괄 추가 RPC (배포 빌드에서는 서버가 무시)
  UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory|Debug")
  void ServerAddMultipleItems(const TArray<FName>& ItemIds, int32 QuantityPerItem = 1);

  // [Multiplayer] 인벤토리 자동 정렬 서버 RPC
  UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
  void ServerSortInventory();

  /** [Item System] 인벤토리 기본 데이터 테이블 (에디터 디테일 패널에서 자유롭게 지정) */
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory")
  TObjectPtr<class UDataTable> DefaultItemDataTable;

  /** [Item System] 아이템 세트 표 (DT_SetData, 행 = FItemSetRow) */
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Inventory")
  TObjectPtr<class UDataTable> DefaultItemSetTable;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Zoom")
  float CameraZoomMin = 200.f;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Zoom")
  float CameraZoomMax = 500.f;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Zoom")
  float CameraZoomStep = 50.f;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon",
            meta = (AllowPrivateAccess = "true"))
  EWeaponStance WeaponStance = EWeaponStance::Unarmed;

  UPROPERTY(EditDefaultsOnly, Category = "Weapon")
  EWeaponStance DefaultArmedStance = EWeaponStance::Unarmed;
  UPROPERTY(VisibleInstanceOnly, Category = "Weapon")
  EWeaponStance CachedArmedStance = EWeaponStance::Unarmed;

  UFUNCTION(BlueprintCallable, Category = "Weapon")
  void SetEquippedStance(EWeaponStance NewStance);
  UFUNCTION(BlueprintPure, Category = "Weapon")
  EWeaponStance GetEquippedStance() const { return CachedArmedStance; }

  UFUNCTION(BlueprintPure, Category = "Weapon")
  FName GetHandSocketForItem(const UInventoryItem *Item) const;
  UFUNCTION(BlueprintCallable, Category = "Weapon") void RefreshWeaponStance();
  UFUNCTION(BlueprintPure, Category = "Weapon")
  EWeaponStance GetWeaponStance() const { return WeaponStance; }

  UPROPERTY(EditDefaultsOnly, Category = "Weapon")
  bool bAttachViaAnimNotify = true;
  UFUNCTION(BlueprintPure, Category = "Weapon")
  FName GetSheathSocket1H() const { return SheathSocket1H; }
  UFUNCTION(BlueprintPure, Category = "Weapon")
  FName GetSheathSocket2H() const { return SheathSocket2H; }
  UFUNCTION(BlueprintPure, Category = "Weapon")
  FName GetHomeFallbackSocketForItem(const UInventoryItem *Item) const;

  // 이동/스트레이프
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly,
            ReplicatedUsing = OnRep_StrafeMode, Category = "Movement")
  bool bStrafeMode = false;

  UFUNCTION()
  void OnRep_StrafeMode();

  UFUNCTION(BlueprintCallable, Category = "Movement")
  void SetStrafeMode(bool bEnable);
  UFUNCTION(BlueprintPure, Category = "Movement") bool IsStrafeMode() const {
    return bStrafeMode;
  }
  UPROPERTY(EditAnywhere, Category = "Movement|Strafe")
  bool bOnlyFollowCameraWhenMoving = true;
  UPROPERTY(EditAnywhere, Category = "Movement|Strafe")
  float YawFollowEnableSpeed = 20.f;
  UPROPERTY(VisibleAnywhere, Category = "Movement|Strafe")
  bool bFollowCameraYawNow = false;

  //  회피/공격 중 회전 잠금 + 해제 후 부드러운 정렬용
  UPROPERTY(VisibleAnywhere, Category = "Movement|Strafe")
  bool bRotationLockedByAbility = false;
  UPROPERTY(VisibleAnywhere, Category = "Movement|Strafe")
  bool bAlignYawAfterRotationLock = false;
  UPROPERTY(EditAnywhere, Category = "Movement|Strafe")
  float RotationAlignInterpSpeed = 8.f;

  // 공격 시작 시 카메라 방향으로 부드럽게 정렬용
  UPROPERTY(VisibleAnywhere, Category = "Combat|AttackAlign")
  bool bAttackAlignActive = false;

  UPROPERTY(VisibleAnywhere, Category = "Combat|AttackAlign")
  FRotator AttackAlignTargetRot;

  UPROPERTY(EditAnywhere, Category = "Combat|AttackAlign")
  float AttackAlignSpeed = 15.f; // RInterpTo 속도 (값은 나중에 튜닝)

  // 공격 시작 정렬 시작
  void StartAttackAlignToCamera();

  // 내부 업데이트용
  void UpdateAttackAlign(float DeltaSeconds);

  UPROPERTY(EditAnywhere, Category = "Movement|Speed")
  float WalkSpeed_Backpedal = 150.f;
  UPROPERTY(EditAnywhere, Category = "Movement|Speed")
  float BackpedalDirThresholdDeg = 135.f;
  UPROPERTY(VisibleAnywhere, Category = "Movement|Speed")
  float WalkSpeed_Default = 0.f;

  // [Multiplayer] Backpedal 상태 리플리케이션
  UPROPERTY(VisibleAnywhere, ReplicatedUsing = OnRep_IsBackpedaling,
            Category = "Movement|Speed")
  bool bIsBackpedaling = false;

  UFUNCTION()
  void OnRep_IsBackpedaling();

  UFUNCTION(Server, Reliable)
  void ServerSetBackpedaling(bool bNewBackpedaling);

  void UpdateDirectionalSpeed();
  void UpdateStrafeYawFollowBySpeed();

  // [Fix] 회피 방향 미리 계산 (Client Prediction용)
  // 0:Fwd, 1:Back, 2:Left, 3:Right, ... (enum 매핑)
  UFUNCTION(BlueprintPure, Category = "Dodge")
  int32 GetDesiredDodgeDirection() const;

  // [New] RPC 기반 회피 동기화
  int32 TempDodgeDirection = 0; // GA에서 참조

  UFUNCTION(Server, Reliable)
  void ServerActivateDodge(int32 DirIndex, float CurrentYaw);

  // [New] 적 타격 시 클라이언트 UI 알림 (체력바 표시용)
  UFUNCTION(Client, Reliable)
  void ClientOnAttackHitEnemy(class AEnemyCharacter *TargetEnemy);

  // 지상 밀림 (가드 피격 / 일반 피격 공용). 서버에서 호출하면 서버와 이 캐릭터를 조종하는 클라이언트에
  // 같은 루트 모션 힘을 걸어 본인 화면에서도 끊김 없이 밀림 (속도만 넣으면 클라이언트 예측에 덮여 안 밀려 보임)
  void ApplyGroundPush(const FVector &Dir, float Distance, float Duration);

  UFUNCTION(Client, Reliable)
  void Client_ApplyGroundPush(FVector Dir, float Speed, float Duration);

  void ApplyGroundPushLocal(const FVector &Dir, float Speed, float Duration);

  // 앞뒤/옆 기울기(Pitch/Roll)를 0으로 되돌리고 좌우 방향(Yaw)만 남김 (보스 손에 붙었다 떨어진 뒤 기울어짐 방지)
  void ResetUprightRotation();

  // 다른 플레이어 화면: 발도·납도 슬롯 몽타주가 시작되는 순간 루트 이동을 끔.
  // 그 화면은 서버 위치를 그대로 따라가면 되므로, 루트 이동이 켜져 있으면 "루트 모션 재생 중"으로 판단해
  // 위치 동기화를 멈추고 제자리에 서 있다가 멈칫/순간이동함
  UFUNCTION()
  void HandleMontageStartedForProxyRootMotion(UAnimMontage *Montage);

  /** 발도·납도 몽타주가 쓰는 슬롯 이름 (다른 플레이어 화면에서 이 슬롯 몽타주는 루트 이동 끔) */
  UPROPERTY(EditDefaultsOnly, Category = "Weapon")
  FName DrawSheatheSlotName = TEXT("DrawSheatheSlot");

  // 서버: 발도/납도 도중 이동 때문에 루트 이동을 껐는지 기록 (다른 플레이어 화면의 하체 섞기 기준)
  void SetDrawSheatheMoving(bool bMoving);
  bool IsDrawSheatheMoving() const { return bDrawSheatheMoving; }

  // 발도·납도 슬롯 몽타주 인스턴스 (블렌드 아웃 중 포함, 없으면 nullptr)
  const FAnimMontageInstance *GetActiveDrawSheatheMontageInstance() const;

  // 클라이언트: 서버에서 떼어낸(Detach) 것이 복제될 때 기울어진 채 남지 않도록 바로 세움
  virtual void OnRep_AttachmentReplication() override;

  bool bAttributesInitialized = false; // [New] 중복 초기화 방지용

  // [New] 직업별 시작 아이템 래퍼 구조체 (TMap 중첩 컨테이너 지원용)
  UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Job|Equipment")
  TMap<EJobClass, FStartingItemSet> JobStartingItems;

  // [New] 장비 초기화 함수
  void EquipStartingItemsForJob(EJobClass Job);

  // 새 캐릭터의 시작 무기 (NON-DIS-14): 들고 시작하는 무기와 가방에 넣어 주는 무기 (아이템 ID)
  UPROPERTY(EditDefaultsOnly, Category = "Starting Items")
  FName StartingWeaponId = FName(TEXT("SwordShield_Iron"));

  UPROPERTY(EditDefaultsOnly, Category = "Starting Items")
  TArray<FName> StartingBagWeaponIds = {FName(TEXT("GreatSword_Bronze"))};

  /** 서버: 시작 무기를 준다 (새 캐릭터, 생성 화면 미리 보기). bWithBag = 가방 무기도 */
  void GiveStartingWeapons(bool bWithBag);

  // Jump
  virtual void Jump() override;
  virtual void Landed(const FHitResult &Hit) override;

  // === Anim: Dodge/Hit 등 풀바디 강제용 플래그 ===
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Replicated,
            Category = "Animation")
  bool bForceFullBody = false;

  // 몇 개의 GA가 "풀바디 필요"를 요청하고 있는지
  int32 ForceFullBodyRequestCount = 0;

  // [New] 조준 데칼 중 카메라 회전 차단 플래그
  bool bLookInputBlocked = false;

  UFUNCTION(BlueprintCallable, Category = "Animation")
  void SetForceFullBody(bool bEnable);

  UFUNCTION(BlueprintPure, Category = "Animation")
  bool IsForceFullBody() const { return bForceFullBody || bDied; }

  // [New] 조준 데칼 사용 중 카메라 회전 잠금
  UFUNCTION(BlueprintCallable, Category = "Input")
  void SetLookInputBlocked(bool bBlock) { bLookInputBlocked = bBlock; }

  UFUNCTION(BlueprintPure, Category = "Input")
  bool IsLookInputBlocked() const { return bLookInputBlocked; }

  // === Guard === (실제 로직/설정값은 GuardComponent. 아래는 기존 호출부 호환용 위임 함수)
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Guard")
  TObjectPtr<UNonGuardComponent> GuardComponent;

  UFUNCTION(BlueprintPure, Category = "Combat|Guard")
  UNonGuardComponent* GetGuardComponent() const { return GuardComponent; }

  UFUNCTION(BlueprintCallable, Category = "Combat")
  bool IsGuarding() const { return GuardComponent && GuardComponent->IsGuarding(); }

  UFUNCTION(BlueprintPure, Category = "Guard") EGuardDir8 GetGuardDir8() const {
    return GuardComponent ? GuardComponent->GetGuardDir8() : EGuardDir8::F;
  }
  UFUNCTION(BlueprintCallable, Category = "Guard") void GuardPressed();
  UFUNCTION(BlueprintCallable, Category = "Guard") void GuardReleased();

  void StartGuard() { if (GuardComponent) GuardComponent->StartGuard(); }
  void StopGuard(bool bForceRelease = false) { if (GuardComponent) GuardComponent->StopGuard(bForceRelease); }

  // 🛡️ 최근 피격된 방향 결합 태그 (Effect.Hit.Light.Front / Effect.Hit.Light.Back)
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
  FGameplayTag LastHitReactionTag;

  UFUNCTION(BlueprintPure, Category = "Guard")
  bool IsLastGuardSuccessful() const { return GuardComponent && GuardComponent->IsLastGuardSuccessful(); }

  // ?썳截?媛??以??쇨꺽 ??媛??由ъ븸??寃쎌쭅) 以묒씤吏 ?щ? (?대룞/?뚰뵾 李⑤떒??
  UFUNCTION(BlueprintPure, Category = "Animation|Guard")
  bool IsGuardImpactActive() const { return GuardComponent && GuardComponent->IsGuardImpactActive(); }

  // 사망/부활 몽타주 맵과 사망·부활 로직은 DeathComponent (아래는 기존 호출부 호환용 위임 함수)
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Death")
  TObjectPtr<UNonDeathComponent> DeathComponent;

  UFUNCTION(BlueprintPure, Category = "Combat|Death")
  UNonDeathComponent* GetDeathComponent() const { return DeathComponent; }

  UFUNCTION(BlueprintPure, Category = "Animation")
  UAnimMontage* GetDeathMontage() const;

  UFUNCTION(BlueprintPure, Category = "Animation")
  UAnimMontage* GetReviveMontage() const;

  UFUNCTION(BlueprintCallable, Category = "Animation|Guard")
  void PlayGuardHitMontage(FGameplayTag ImpactTag = FGameplayTag()) {
    if (GuardComponent) GuardComponent->PlayGuardHitMontage(ImpactTag);
  }

  // ── [Combat|Guard|Turn] 가드 중 제자리 턴(Step Turn) 시스템 ──
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  TObjectPtr<UAnimMontage> GuardTurnLeft90Montage;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  TObjectPtr<UAnimMontage> GuardTurnRight90Montage;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  TObjectPtr<UAnimMontage> GuardTurnLeft180Montage;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  TObjectPtr<UAnimMontage> GuardTurnRight180Montage;

  /** 제자리 턴 몽타주 사용 여부 (false면 카메라 고정 스트레이프 가드로 작동) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  bool bEnableGuardTurnMontage = false;

  /** 가드 중 정지 시 회전 완전 차단 & WASD 이동 입력이 있을 때만 회전하는 모드 (몬스터헌터 대검/랜스 스타일) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  bool bGuardRotateOnlyOnMove = false;

  /** 제자리 턴이 발동되는 각도 차이 임계값 (기본값: 50도) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  float GuardTurnThresholdAngle = 50.f;

  /** 180도 급회전 발동 각도 임계값 (기본값: 135도) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  float GuardTurn180ThresholdAngle = 115.f;

  /** ??以?紐몄껜 ?뚯쟾 蹂닿컙 ?띾룄 */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  float GuardTurnInterpSpeed = 14.f;

  /** ?꾩옱 媛???쒖옄由???紐쏀?二쇨? ?ъ깮 以묒씤吏 ?щ? */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Guard|Turn")
  bool bIsGuardTurning = false;

  UFUNCTION(BlueprintCallable, Category = "Combat|Guard|Turn")
  FORCEINLINE bool IsGuardTurning() const { return bIsGuardTurning; }

  UPROPERTY()
  TObjectPtr<UAnimMontage> ActiveGuardTurnMontage;

  /** ???쒖옉 ???≫꽣 Yaw 諛?紐⑺몴 ?뚯쟾 Yaw */
  float StartGuardTurnYaw = 0.f;
  float TargetGuardTurnYaw = 0.f;
  float GuardTurnMontageDuration = 0.f;
  float GuardTurnElapsed = 0.f;
  float GuardTurnCooldown = 0.f;
  float GuardTurnPendingTime = 0.f;

  /** 가드 턴 업데이트 함수 */
  void UpdateGuardTurnInPlace(float DeltaSeconds);

  /** 턴 몽타주 종료 델리게이트 */
  UFUNCTION()
  void OnGuardTurnMontageEnded(UAnimMontage* Montage, bool bInterrupted);

  /** 가드 턴 멀티플레이어 동기화 RPC */
  UFUNCTION(Server, Unreliable)
  void Server_PlayGuardTurn(UAnimMontage* MontageToPlay, float TargetYaw);

  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_PlayGuardTurn(UAnimMontage* MontageToPlay, float TargetYaw);

  /** 가드 턴 및 전투용 모션 워핑 컴포넌트 */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|MotionWarping")
  TObjectPtr<UMotionWarpingComponent> MotionWarpingComp;

  /** 가드 턴 모션 워핑 타겟 식별자 (몽타주 내 ANS_MotionWarping의 Warp Target Name과 일치해야 함) */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Guard|Turn")
  FName GuardTurnWarpTargetName = FName("GuardTurn");

  // 데미지/사망/히트리액트
  UFUNCTION(BlueprintCallable, Category = "Combat")
  // bRangedHit: 투사체 등 원거리 공격 (패링 시 쏜 캐릭터는 히트스톱으로 멈추지 않음)
  virtual void ApplyDamageAt(float Amount, AActor *DamageInstigator,
                             const FVector &WorldLocation,
                             FGameplayTag ReactionTag = FGameplayTag(),
                             bool bRangedHit = false);
  UFUNCTION(BlueprintPure, Category = "Combat")
  bool IsDead() const;
  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_SpawnDamageNumber(float Amount, FVector WorldLocation,
                                   bool bIsCritical);

  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_SpawnPlayerDamageNumber(float Amount, FVector WorldLocation);
  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_SpawnDodgeText(FVector WorldLocation);

  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_SpawnImmuneText(FVector WorldLocation);

  // 패링 성공 "패링" 글자 (설계서 5장 16)
  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_SpawnParryText(FVector WorldLocation);

  // 패링 성공 처리 (서버): 글자 + Event.Parry.Success (패시브 트리거용)
  void HandleParrySuccess(AActor *Attacker, const FVector &WorldLocation, bool bRangedHit = false);

  // 패링 히트스톱: 모든 화면에서 플레이어와 공격자를 잠깐 느리게 (GuardComponent의 ParryHitStopDuration/Scale)
  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_ParryHitStop(AActor *Attacker);

  // ── 저스트 회피 (설계서 5장 16) ──
  // 회피 무적 시작 기록 (서버, ANS_DodgeIFrame NotifyBegin에서 호출)
  void NotifyDodgeIFrameStart();

  // 무적(State.IFrame) 중 피격 처리 (서버): "회피" 글자 + 저스트 회피 판정.
  // 무적 시작 후 JustDodgeWindow 안이면 Event.Dodge.Just 발생 (Instigator = 공격자). 회피 1번에 1회만.
  void HandleIFrameDodge(AActor *Attacker, const FVector &WorldLocation);

  // 저스트 회피 연출 (이펙트/사운드는 모든 화면)
  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_PlayJustDodgeFX(FVector WorldLocation);

  // 저스트 회피 인정 시간 (초). 무적 시작 후 이 시간 안에 피하면 저스트 회피. 멀티에서 빡빡하면 0.2로
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge", meta = (ClampMin = "0.0"))
  float JustDodgeWindow = 0.15f;

  // 저스트 회피 직후 반격 인정 시간 (State.Evade.JustDodge 유지). 이 안에 보스를 처음 맞히면 그로기 추가 누적
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge", meta = (ClampMin = "0.0"))
  float JustDodgeCounterWindow = 1.0f;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge")
  TObjectPtr<UNiagaraSystem> JustDodgeEffect;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge")
  float JustDodgeEffectScale = 1.f;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge")
  TObjectPtr<USoundBase> JustDodgeSound;

  // 저스트 회피 잔상: 그 순간 자세를 복사한 반투명 실루엣 (머티리얼이 비어 있으면 생성 안 함)
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge|Afterimage")
  TSubclassOf<AJustDodgeAfterimage> AfterimageClass;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge|Afterimage")
  TObjectPtr<UMaterialInterface> AfterimageMaterial;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge|Afterimage")
  FLinearColor AfterimageColor = FLinearColor(0.45f, 0.8f, 1.f, 1.f);

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|JustDodge|Afterimage", meta = (ClampMin = "0.05"))
  float AfterimageLifetime = 0.4f;

  UFUNCTION(NetMulticast, Unreliable)
  void Multicast_SpawnHealNumber(float Amount, FVector WorldLocation);

  UPROPERTY(EditDefaultsOnly, Category = "UI|Damage")
  TSubclassOf<ADamageNumberActor> DamageNumberClass;

  // skill
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
  class USkillManagerComponent *SkillMgr;

  UPROPERTY(EditDefaultsOnly)
  TObjectPtr<class USkillDataAsset> SkillDataAsset;

  // ───── 머리 위 이름표 (Overhead Nameplate) ─────
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI|Overhead")
  class UWidgetComponent* OverheadNameWidget = nullptr;

  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI|Overhead")
  TSubclassOf<class UUserWidget> OverheadNameWidgetClass;

  // [New] 플레이어 이름 (런타임 저장용)
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_PlayerName, Category = "Player")
  FString PlayerName = TEXT("Player");

  UFUNCTION()
  void OnRep_PlayerName();

  UFUNCTION(BlueprintCallable, Category = "Player")
  void SetPlayerName(const FString &NewName);

  UFUNCTION(BlueprintPure, Category = "Player")
  FString GetPlayerName() const { return PlayerName; }

  UFUNCTION(BlueprintCallable, Category = "Player")
  void UpdateOverheadName(const FString& InName);

  // [New] 본인 머리 위 닉네임 표시 여부 (기본값 false: 본인 이름 숨김, 옵션으로 토글 가능)
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Player|UI")
  bool bShowMyOverheadName = false;

  UFUNCTION(BlueprintCallable, Category = "Player|UI")
  void SetShowMyOverheadName(bool bShow);

  // ───── Job 설정 ─────
  UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_JobClass,
            Category = "Job")
  EJobClass DefaultJobClass = EJobClass::Defender;

  UFUNCTION()
  void OnRep_JobClass();

  // 공통으로 모든 직업이 가지는 GA (원하면 비워둬도 됨)
  UPROPERTY(EditDefaultsOnly, Category = "GAS|Abilities")
  TArray<TSubclassOf<UGameplayAbility>> DefaultAbilities;

  // 직업별 GA 세트 (직업별 Combo/Dodge/Skill 등)
  UPROPERTY(EditDefaultsOnly, Category = "GAS|Abilities")
  TMap<EJobClass, FJobAbilitySet> JobAbilitySets;

  // SP Regen
  UPROPERTY(EditDefaultsOnly, Category = "GAS|Effects")
  TSubclassOf<UGameplayEffect> StaminaRegenEffectClass;

  // MP Regen
  UPROPERTY(EditDefaultsOnly, Category = "GAS|Effects")
  TSubclassOf<UGameplayEffect> ManaRegenEffectClass;

  // HP Regen
  UPROPERTY(EditDefaultsOnly, Category = "GAS|Effects")
  TSubclassOf<UGameplayEffect> HealthRegenEffectClass;

  UFUNCTION(BlueprintCallable)
  void TryDodge();

  /** 전투 상태 진입 (공격/피격/어그로 발생 시 호출) */
  UFUNCTION(BlueprintCallable, Category = "Combat")
  void EnterCombatState();

  /** 전투 상태 종료 (타이머/강제 종료용) */
  UFUNCTION(BlueprintCallable, Category = "Combat")
  void LeaveCombatState();

  /** 현재 교전 상태(State.InCombat / State.Combat)인지 반환 */
  UFUNCTION(BlueprintPure, Category = "Combat")
  bool IsInCombat() const;

  /**
   * 납도 상태에서 공격/스킬/가드 입력 시 자동 발도 모션만 재생 (설계서 3.7 확정).
   * @return 납도 상태여서 발도를 시도(또는 무기 미장착으로 차단)했으면 true, 이미 발도 상태면 false
   */
  UFUNCTION(BlueprintCallable, Category = "Weapon")
  bool TryAutoDrawWeapon();

  UFUNCTION(Exec)
  void SaveGameTest();

  UFUNCTION(Exec)
  void ResetGameTest();

  // [New] 스킬 데미지/레벨 캐싱 (NotifyState에서 쓰기 위함)
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  float CachedSkillDamageScale = 1.0f;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  int32 CachedSkillLevel = 1;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  float CachedSkillStunDuration = 0.0f;

  UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillDamageScale(float InScale) {
    CachedSkillDamageScale = InScale;
  }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  float GetLastSkillDamageScale() const { return CachedSkillDamageScale; }

  // 보스 그로기 누적량 (현재 스킬의 타격 1회당). 평타 시작 시 0으로 초기화 (설계서 5장 5)
  float CachedSkillGroggy = 0.f;
  void SetLastSkillGroggy(float InGroggy) { CachedSkillGroggy = FMath::Max(0.f, InGroggy); }
  float GetLastSkillGroggy() const { return CachedSkillGroggy; }

  // 어그로 배율 (현재 스킬). 평타 시작 시 1로 초기화 (설계서 6장)
  float CachedSkillThreat = 1.f;
  void SetLastSkillThreat(float InMultiplier) { CachedSkillThreat = FMath::Max(0.f, InMultiplier); }
  float GetLastSkillThreat() const { return CachedSkillThreat; }

  // ── 방패 트리 2차 (서버) ──
  /** 반격: 패링 뒤 다음 공격 스킬 배율 (없으면 1). 한 번 쓰면 사라짐 */
  float ConsumeCounterMultiplier();
  /** 끈질김: 죽을 피해를 체력 1로 버팀. 쓸 수 있으면 true를 돌려주고 쿨타임 시작 */
  bool TryTenacity();
  /** 가로채기: Protector가 이 캐릭터의 피해 일부를 대신 받음 */
  void SetInterceptor(ANonCharacterBase *Protector, float Ratio, float Duration);
  /** 가로챈 피해를 받음 (피격 모션·가드 없이 체력만) */
  void TakeRedirectedDamage(float Amount, AActor *DamageInstigator);

private:
  /** 거대 수호의 방패, 불퇴, 가로채기로 받는 피해를 바꿈 */
  float ModifyIncomingDamage(float Amount, AActor *DamageInstigator, bool bFrontalHit);

  float CounterUntil = -1.f;
  float TenacityReadyAt = -1.f;
  TWeakObjectPtr<ANonCharacterBase> Interceptor;
  float InterceptRatio = 0.f;
  float InterceptUntil = -1.f;

public:
  // 공격력 감소 (현재 스킬이 적중하면 적에게 검, 비율 0이면 없음). 평타 시작 시 0으로 초기화
  float CachedSkillAttackDownRatio = 0.f;
  float CachedSkillAttackDownDuration = 0.f;
  void SetLastSkillAttackDown(float InRatio, float InDuration) {
    CachedSkillAttackDownRatio = InRatio;
    CachedSkillAttackDownDuration = InDuration;
  }
  float GetLastSkillAttackDownRatio() const { return CachedSkillAttackDownRatio; }
  float GetLastSkillAttackDownDuration() const { return CachedSkillAttackDownDuration; }

  // 무기 판정(ANS_HitTrace) 서브스텝용: 직전 프레임의 칼날 위치
  bool bHitTraceHasLast = false;
  FVector HitTraceLastStart = FVector::ZeroVector;
  FVector HitTraceLastEnd = FVector::ZeroVector;

  // 사망 시각 (서버 월드 시간, 살아 있으면 -1). 늦게 접속한 사람이 이미 죽은 캐릭터를 쓰러진 포즈로 보도록 복제
  UPROPERTY(ReplicatedUsing = OnRep_DeathServerTime)
  float DeathServerTime = -1.f;

  UFUNCTION()
  void OnRep_DeathServerTime();

  UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillLevel(int32 InLevel) {
      CachedSkillLevel = InLevel;
  }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  int32 GetLastSkillLevel() const { return CachedSkillLevel; }

   UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillStunDuration(float InDuration) {
      CachedSkillStunDuration = InDuration;
  }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  float GetLastSkillStunDuration() const { return CachedSkillStunDuration; }

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  float CachedSkillStatusEffectDuration = 0.0f;

  UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillStatusEffectDuration(float InDuration) {
      CachedSkillStatusEffectDuration = InDuration;
  }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  float GetLastSkillStatusEffectDuration() const { return CachedSkillStatusEffectDuration; }

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  float CachedSkillStatusEffectChance = 0.0f;

  UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillStatusEffectChance(float InChance) {
      CachedSkillStatusEffectChance = InChance;
  }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  float GetLastSkillStatusEffectChance() const { return CachedSkillStatusEffectChance; }

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  float CachedSkillStatusEffectValue = 0.0f;

  UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillStatusEffectValue(float InValue) {
      CachedSkillStatusEffectValue = InValue;
  }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  float GetLastSkillStatusEffectValue() const { return CachedSkillStatusEffectValue; }

  // === [New] 스킬 최종 조준 좌표 및 대상 ===
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  FVector LastSkillTargetLocation = FVector::ZeroVector;

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  TWeakObjectPtr<class AActor> LastSkillTargetActor = nullptr;

  UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillTargetLocation(const FVector& InLoc) { LastSkillTargetLocation = InLoc; }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  FVector GetLastSkillTargetLocation() const { return LastSkillTargetLocation; }

  UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillTargetActor(class AActor* InActor) { LastSkillTargetActor = InActor; }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  class AActor* GetLastSkillTargetActor() const { return LastSkillTargetActor.Get(); }

  // === [New] 스킬 발사체 스폰 클래스 캐시 ===
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Skill")
  TSubclassOf<class AActor> LastSkillSpawnClass = nullptr;

  UFUNCTION(BlueprintCallable, Category = "Combat|Skill")
  void SetLastSkillSpawnClass(TSubclassOf<class AActor> InClass) { LastSkillSpawnClass = InClass; }

  UFUNCTION(BlueprintPure, Category = "Combat|Skill")
  TSubclassOf<class AActor> GetLastSkillSpawnClass() const { return LastSkillSpawnClass; }

  // [New] 테스트용 강제 레벨업 (블루프린트 호출 가능)
  UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Debug")
  void ServerDebugLevelUp();

  // ==== 시네마틱 대화 카메라 ====
  UFUNCTION(BlueprintCallable, Category = "Camera|Dialogue")
  void BeginDialogueCamera(AActor* TargetNPC);

  UFUNCTION(BlueprintCallable, Category = "Camera|Dialogue")
  void EndDialogueCamera();

  UFUNCTION(BlueprintCallable, Category = "Camera|Dialogue")
  void ResetDialogueNPCRotation();

  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera|Dialogue")
  bool bIsDialogueCameraActive = false;


  // 목표 NPC
  TWeakObjectPtr<AActor> DialogueTargetNPC;

  // 생성해둔 시네마틱 카메라 엑터 (재사용)
  UPROPERTY()
  class ACameraActor* DialogueCameraActor;

  // 카메라 전환(Blend)에 걸리는 시간
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Dialogue")
  float DialogueCameraBlendTime = 0.5f;

  // NPC 뷰 오프셋 (캐릭터 기준 카메라 위치 설정, 예: 우측 어깨 뒤)
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera|Dialogue")
  FVector CinematicCameraOffset = FVector(-150.f, 70.f, 30.f);

protected:
  // 카메라
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
  USpringArmComponent *CameraBoom;
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
  UCameraComponent *FollowCamera;

  // UI
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI")
  UNonUIManagerComponent *UIManagerComponent;

  // Inventory
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory")
  class UInventoryComponent *InventoryComp;

  // GAS
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GAS")
  TObjectPtr<UNonAbilitySystemComponent> AbilitySystemComponent;
  UPROPERTY() TObjectPtr<const UNonAttributeSet> AttributeSet;

  // 데미지/초기화/어빌리티
  UPROPERTY(EditDefaultsOnly, Category = "GAS|Damage")
  TSubclassOf<UGameplayEffect> GE_Damage;
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combo")
  bool bComboWindowOpen = false;
  UPROPERTY() TWeakObjectPtr<class UGA_ComboBase> CurrentComboAbility;
  UPROPERTY(EditDefaultsOnly, Category = "GAS|Init")
  TSubclassOf<UGameplayEffect> DefaultAttributeEffect;
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Level")
  UDataTable *LevelDataTable;
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Level")
  TSubclassOf<UGameplayEffect> GE_LevelUp;

  // 무장 (서버 -> 다른 플레이어에게 복제. 본인은 발도/납도 어빌리티가 직접 처리하므로 제외)
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_Armed, Category = "Weapon")
  bool bArmed = false;

  // 다른 플레이어 화면: 발도/납도 노티파이를 건너뛰었거나 나중에 접속한 경우에도 서버 무장 상태로 맞춤
  UFUNCTION()
  void OnRep_Armed();

  // 발도/납도 중 이동 여부 (서버 -> 다른 플레이어. 본인은 직접 판단하므로 제외)
  // 다른 화면은 이동 입력을 몰라 속도로 짐작하면, 대검 제자리 발도의 빠른 루트 이동(최대 약 270cm/s)을 걷기로 오인함
  UPROPERTY(Replicated)
  bool bDrawSheatheMoving = false;

  // 무장 플래그가 바뀐 뒤의 로컬 처리 (발도 태그, 스탠스, 무기 태그)
  void ApplyArmedLocalState();

  // 다른 플레이어 화면: 몽타주가 재생 중이면 노티파이가 무기를 옮길 시간을 준 뒤, 그래도 안 맞으면 직접 옮김
  void ScheduleArmedWeaponSocketCheck(int32 RetriesLeft);

  UFUNCTION(BlueprintCallable, Category = "Weapon")
  void SyncEquippedStanceFromEquipment();
  UFUNCTION(BlueprintPure, Category = "Weapon")
  EWeaponStance ComputeStanceFromItem(const UInventoryItem *Item) const;

  UPROPERTY() TObjectPtr<UEquipmentComponent> EquipmentComp = nullptr;

  /** AI 포위 슬롯 컴포넌트 */
  UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat|Slot", meta = (AllowPrivateAccess = "true"))
  TObjectPtr<class UCombatSlotComponent> CombatSlotComponent = nullptr;

  UPROPERTY(EditDefaultsOnly, Category = "Weapon|Sockets")
  FName HandSocket1H = FName("hand_r_socket");
  UPROPERTY(EditDefaultsOnly, Category = "Weapon|Sockets")
  FName SheathSocket1H = FName("spine_01_socket");
  UPROPERTY(EditDefaultsOnly, Category = "Weapon|Sockets")
  FName HandSocket2H = FName("hand_r_socket");
  UPROPERTY(EditDefaultsOnly, Category = "Weapon|Sockets")
  FName SheathSocket2H = FName("GreatSword_Socket");

  void ApplyHitStopSelf(float Scale, float Duration);
  
public:
  // === 사망 및 부활 === (부활 패널티 설정값은 DeathComponent로 이동)
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|PeaceZone")
  bool bIsInPeaceZone = false;

  // 부활 시 경험치 감소 및 디버프 적용 처리
  void ApplyResurrectionPenalty();

  // 캐릭터 사망 처리 기본 흐름
  UFUNCTION()
  virtual void HandleDeath();

  // 사망 몽타주 종료 후 자세 고정 (플레이어 전용)
  UFUNCTION()
  virtual void FreezeDeathPose();

  // 부활 (제자리 / 다른 곳)
  UFUNCTION(BlueprintCallable, Category = "Combat|Death")
  virtual void Revive(bool bInPlace = true);

  // DeathComponent는 사망 플래그(bDied), UI 매니저 등 내부 상태를 직접 다룸
  friend class UNonDeathComponent;

  // 무기(스탠스)별 피격 몽타주를 매핑해 둔 저장소
  UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat|HitReaction")
  TMap<EWeaponStance, FHitReactionStanceMap> StanceHitMontages;

  // 무기 스탠스와 태그에 맞는 피격 몽타주 반환
  UFUNCTION(BlueprintCallable, Category = "Combat|HitReaction")
  class UAnimMontage* GetHitMontage(FGameplayTag HitTag) const;

protected:
  virtual bool CanJumpInternal_Implementation() const override;

  void BindASCDelegates();

  bool HasZeroHP() const;
  virtual void OnGotHit(float Damage, AActor *InstigatorActor,
                        const FVector &ImpactPoint,
                        FGameplayTag ReactionTag = FGameplayTag());

  bool bDied = false;
  bool bCanHitReact = true;

  FTimerHandle HitReactCDTimer;
  FTimerHandle HitStopTimer;
  FTimerHandle ReviveIFrameTimer;

  /** 전투 상태 유지 타이머 */
  FTimerHandle CombatStateTimerHandle;

  /** 전투 상태 유지 시간 (초) – 공격/피격 후 이 시간 동안 State.InCombat / State.Combat 유지 (설계서 4장: 6초) */
  UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat")
  float CombatStateDuration = 6.f;

private:
  bool IsAnyMontagePlaying() const;

  // ── [New] 스윙별 독립 피격 액터 목록 ──
  UPROPERTY(Transient)
  TSet<TWeakObjectPtr<AActor>> CurrentSwingHitActors;

  // ── [New] 동일 공격자 중복 피격 방지 쿨다운 맵 (0.25초) ──
  UPROPERTY(Transient)
  TMap<TWeakObjectPtr<AActor>, float> RecentAttackerHitTimes;

  // ── 저스트 회피 판정용 (서버) ──
  float DodgeIFrameStartTime = -1.f;
  bool bJustDodgeUsedThisIFrame = false;
  FTimerHandle JustDodgeCounterTimer;
};

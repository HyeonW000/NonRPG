# Non 스킬 명세서 (Skill_Spec v0.4 템플릿)
* 상위 문서: Non_Game_Architecture.txt (v3.6) — 태그/공통 규칙은 상위 문서를 따른다.
* 이 문서의 표는 그대로 CSV로 옮겨 `DT_SkillData`(DataTable)로 임포트하는 것을 전제로 한다.
* 표기: [확정] / [제안] / [TBD]. 빈 칸 = 아직 미정.

## 0. 공통 작성 규칙
* 클래스당 스킬 구성 기준 [제안]: 액티브 8개(궁극기 1 포함) + 패시브 6개 + 긴급 회피기 1개.
  * 액티브 구성 권장: 주력 딜 2~3 / 기동·회피 1 / 유틸·CC 1~2 / 자가 회복·생존 1 / 궁극기 1
* 모든 클래스는 전투 중 자가 회복/피해 흡수 수단 1개 이상 필수 (Architecture 3장).
* 연계 스킬 유예시간: 2~3초 (Combat.ChainReady).
* [v3.22] "클래스"는 무기 트리를 뜻한다 (방패·대검·석장·부적). 누구나 모든 트리의 스킬을 배울 수 있고, 패시브는 그 무기를 들었을 때만 작동한다. 패시브 슬롯은 없다.
* 무기 조건: 모든 클래스 스킬은 RequiredWeaponTags를 가짐. 조건 무기를 들지 않으면 아이콘 회색 + 발동 불가. 각 클래스 표는 섹션 제목의 "기본 무기"를 적용하고, 다른 경우만 Notes에 기재.
  * 긴급 회피기(ComboBreaker)도 무기 조건 적용.
  * 예외(무기 조건 없음): 순수 자기 버프로 지정한 스킬만 (Notes에 "무기 무관" 표기).
* 발도 조건: 모든 클래스 스킬은 State.Weapon.Drawn 필요 (Architecture 3.7).
* 소모 자원: 스킬마다 CostType(Stamina / Mana / Health) 지정. Health 소모는 HP 1 미만으로 내려가지 않음.
* 피해 타입: Physical → 물리 공격력, Magical → 마법 공격력 사용. 힐은 마법 공격력 비례.
* 패시브 목록에 클래스별 [재질 마스터리] 1개 이상 포함.
* 발사 방식은 Architecture 5장의 유형 A(직선) / B(베지어 유도) / C(지면 캐스팅) 중 하나로 표기. 근접은 `Melee`, 자신 중심은 `Self`.
* SkillId 명명 규칙 [확정 2026-11-26]: `직업코드3자_종류_이름`
  * 직업 코드: `Def`(디펜더) / `Ber`(버서커) / `Asn`(어쌔신) / `Sor`(소서러) / `Arc`(아처) / `Clr`(클레릭) / 공용은 `Com`
  * 종류: `A`(액티브, 궁극기 포함) / `P`(패시브) / `CB`(긴급 회피기 ComboBreaker)
  * 이름: 영어 PascalCase, 띄어쓰기·특수문자 없음
  * 예: `Ber_A_Crush`, `Ber_P_RageMastery`, `Def_A_ShieldBash`, `Def_CB_ShieldBastion`
  * 한 번 정한 ID는 바꾸지 않는다. 세이브(스킬 레벨), 퀵슬롯, 쿨타임 태그(`Cooldown.Skill.<SkillId>`), 연계·선행 스킬 참조가 모두 ID로 연결된다.
  * 새 액티브 스킬을 추가할 때 `Cooldown.Skill.<SkillId>` 태그를 DefaultGameplayTags.ini에 함께 등록한다 (또는 데이터의 CooldownTag 지정).

## 1. 컬럼 정의

| 컬럼 | 설명 | 예시 |
|---|---|---|
| SkillId | 고유 ID (RowName). 형식 `직업코드3자_종류_이름` (0장) | Def_A_ShieldBash |
| AbilityTag | Ability.Class.<Class>.<Skill> | Ability.Class.Defender.ShieldBash |
| Name | 표시 이름 | 방패 밀치기 |
| Type | Active / Passive / Ultimate / ComboBreaker | Active |
| Role | Damage / Mobility / CC / Sustain / Aggro / Buff / Heal | Aggro |
| Delivery | Melee / Self / A / B / C | Melee |
| DamageType | Damage.Type.Physical / Magical / None | Physical |
| Element | Damage.Element.* / None | None |
| Coefficient | 해당 공격력(물리/마법) 대비 계수 (Lv1) | 1.20 |
| CoeffPerLevel | 레벨당 계수 증가 | 0.10 |
| MaxLevel | 최대 스킬 레벨 | 5 |
| Cost | 소모량 | 15 |
| CostType | Stamina / Mana / Health | Stamina |
| Cooldown | 초 | 8 |
| CastTime | 초 (0 = 즉발) | 0 |
| bCanMoveWhileCasting | Movement.CastWalk 여부 | false |
| Range | cm | 250 |
| Radius | cm (범위기) | 0 |
| RequiredWeaponTags | 발동 필요 무기 (비우면 섹션 기본값) | Weapon.Type.Shield |
| HitReaction | 히트 리액션 등급 None / Light / Heavy. 넘어짐·띄우기 등은 CCTag로 지정 (CC가 있으면 HitReaction 무시) | Heavy |
| CCTag | 부여 CC 태그 | State.CrowdControl.Stun |
| CCDuration | 초 | 1.5 |
| GroggyBuildup | 보스 그로기 누적량 | 15 |
| ThreatMultiplier | 어그로 배율 (기본 1.0). 데이터: Combat.ThreatMultiplier | 3.0 |
| ChainNext | 연계 2단계 SkillId | |
| Prerequisite | 선행 스킬 (SkillId:Lv) | |
| bSuperArmor | 시전 중 슈퍼아머 | false |
| Montage | 몽타주 경로 | |
| Notes | 비고 | |

## 2. 클래스별 스킬 표

### 2.1 디펜더 (Defender) — 탱커 / 주 자원 기력 / 기본 무기 Weapon.Type.Sword + Weapon.Type.Shield
| SkillId | Name | Type | Role | Delivery | DamageType | Coefficient | Cost | Cooldown | CCTag / Duration | GroggyBuildup | ThreatMultiplier | ChainNext | Notes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Def_A_ShieldBash | 방패 밀치기 | Active | Aggro/CC | Melee | Physical | 1.0 / 1.15 / 1.3 / 1.45 / 1.6 | 15 기력 | 8 (레벨당 -0.5) | 강한 경직 | 8 | 4.0 | Def_A_ShieldSlash | 구현 2026-12-01. 최대 5. 모션 임시(방패 돌진을 제자리로) |
| Def_A_ShieldSlash | 밀쳐 베기 | Active | Damage | Melee | Physical | 1.6 / 1.8 / 2.0 / 2.2 / 2.4 | 15 기력 | 2 | | 4 | 2.0 | | 구현 2026-12-01. 최대 5. 방패 밀치기 다음에만, 선행 방패 밀치기 1. 모션 임시(평타 3타) |
| Def_A_ShieldDash | 방패 돌진 | Active | Mobility/CC | Melee | Physical | 1.2 / 1.4 / 1.6 | 20 / 19 / 18 기력 | 12 / 11 / 10 | Stun / 1.0 / 1.2 / 1.5 | 10 | 3.0 | | 구현 2026-12-01. 검방패 필요. 보스는 기절 없이 그로기만 |
| Def_A_GiantShield | 거대 수호의 방패 | Active | Buff | Self | None | | 25 기력 | 25 / 23 / 21 | | | | | 구현 2026-12-01. 최대 3. 4 / 5 / 6초 제자리, 앞에서 오는 피해와 등 뒤 6m 좌우 60도 아군 피해 50 / 60 / 70% 감소. 회피하면 끝. 모션 없음 |
| Def_A_EarthJudgment | 대지의 심판 | Active | CC | Self | Physical | 1.4 / 1.6 / 1.8 / 2.0 / 2.2 | 25 기력 | 16 (레벨당 -0.5) | Knockdown / | 15 | 2.0 | | 구현 2026-12-01. 최대 5. 주변 5m. 모션 임시(평타 4타) |
| Def_A_TauntingShout | 도발의 외침 | Active | Aggro | Self | None | | 15 기력 | 14 / 13 / 12 | | | | | 구현 2026-12-01. 최대 3. 도발 10m, 5 / 5.5 / 6초. 몽타주 없음(즉시) |
| Def_A_IronStance | 철벽 자세 | Active | Sustain | Self | None | | 20 기력 | 30 / 28 / 26 | | | | | 구현 2026-12-01. 최대 3. 6초, 막아낸 피해의 30 / 40 / 50% 회복(한 번에 최대 체력 10%). 몽타주 없음(즉시) |
| Def_A_Neutralize | 무력화 | Active | Debuff | Melee | Physical | 1.3 / 1.5 / 1.7 | 20 기력 | 18 / 17 / 16 | | 25 | 4.0 | | 구현 2026-12-01. 최대 3. 적 공격력 10 / 15 / 20% 감소 5초(보스 포함). 모션 임시(평타 4타) |
| Def_A_Intercept | 가로채기 | Active | Utility | Melee | None | | 20 기력 | 20 / 18 / 16 | | | | | 구현 2026-12-01. 최대 3. 12m 안 가장 가까운 아군 앞으로 0.25초 만에 이동, 3 / 3.5 / 4초 피해 절반을 대신 받음, 그 아군을 노리던 적 도발. 혼자면 사용 불가. 모션 임시 |
| Def_CB_ShieldBastion | 방패 장벽 전개 | ComboBreaker | Sustain | Self | None | | 30 기력 | 60 / 55 / 50 | Knockback / | | | | 구현 2026-12-01. 최대 3. 넘어짐·경직·기절 중 사용, 0.5초 무적, 4m 밀쳐 냄(보스 제외), 3 / 3.5 / 4초 앞 공격 모두 막음. 모션 임시(패링) |
| Def_P_ShieldMastery | 방패 숙련 | Passive | Sustain | | | | | | | | | | 구현 2026-12-01. 최대 5. 최대 체력 +2 / 4 / 6 / 8 / 10% |
| Def_P_ParryMastery | 패링 숙련 | Passive | | | | | | | | | | | 구현 2026-12-01. 최대 3. 패링 시간 +0.03 / 0.06 / 0.1초, 보스 패링 그로기 +10 / 20 / 30% |
| Def_P_Steadfast | 굳건함 | Passive | | | | | | | | | | | 구현 2026-12-01. 최대 3. 가드 기력 소모 -10 / 20 / 30% |
| Def_P_Counter | 반격 | Passive | | | | | | | | | | | 구현 2026-12-01. 최대 3. 패링 후 3초 안의 다음 공격 스킬 피해 +20 / 35 / 50% |
| Def_P_Tenacity | 끈질김 | Passive | | | | | | | | | | | 구현 2026-12-01. 최대 1. 죽을 피해를 체력 1로 버티고 1초 무적 (쿨 5분) |
| Def_A_LastStand | 불퇴 (가칭) | Ultimate | Sustain/Aggro | Self | None | | 40 기력 | 120 / 110 / 100 | | | | | 구현 2026-12-01. 최대 3, 20레벨부터. 8 / 9 / 10초 받는 피해 50% 감소(10m 아군 20%), 10m 도발 5초. 모션 없음 |

### 2.2 버서커 (Berserker) — 근접 딜러 / 주 자원 기력(일부 체력) / 기본 무기 Weapon.Type.GreatSword
| SkillId | Name | Type | Role | Delivery | DamageType | Coefficient | Cost | Cooldown | CCTag / Duration | GroggyBuildup | ThreatMultiplier | ChainNext | Notes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Ber_A_Crush | 분쇄 | Active | Damage/CC | Melee | Physical | 1.8 / 2.0 / 2.2 / 2.4 / 2.6 | 20 기력 (레벨당 -1) | 15 (레벨당 -1) | Knockdown / | 5 | | Ber_A_ChainStrike | 구현됨 |
| Ber_A_ChainStrike | 파쇄 | Active | Damage | Melee | Physical | 1.8 / 2.2 / 2.6 / 3.0 / 3.4 | 20 기력 (레벨당 -1) | 2 | | | | | 구현됨. 연계 2단계 (단독 사용 불가) |
| Ber_A_OverlordCharge | 패왕 돌진 | Active | Mobility | Melee | Physical | | | | | | | | |
| Ber_A_DodgeAttack | 회피공격 | Active | Mobility | Melee | Physical | 1.2 / 1.4 / 1.6 | 15 기력 | 6 | | | | | 구현됨. 초반 무적 |
| Ber_A_LeapSlam | 도약 강타 | Active | Damage/CC | Melee | Physical | 2.4 / 3.0 / 3.6 / 4.2 / 4.8 | 35 기력 (레벨당 -1) | 20 | Knockdown / | | | | 구현됨. 분노 중에만 사용 |
| Ber_A_SpinningAnnihilation | 참마대회전 | Active | Damage | Melee | Physical | | | | | | | | Movement.CastWalk |
| Ber_A_Smash | 강타 | Active | Damage | Melee | Physical | | | | | | | | |
| Ber_A_Berserk | 격노 | Active | Buff | Self | None | | 30 기력 | 60 / 55 / 50 | | | | | 구현됨. 분노 돌입 + 자신과 10m 안 아군 공격력 10% (10 / 12 / 15초). 받는 피해 증가는 미구현 |
| Ber_A_Tranquility | 평정 | Active | Sustain | Self | None | | 없음 | 32 / 31 / 30 | | | | | 구현됨. 기력 50 / 60 / 70 회복. 분노 중: 최대 HP 10 / 15 / 20% 회복 + 분노 해제 |
| Ber_A_Bloodthirst | 피의 갈망 | Active | Damage | Melee | Physical | | | | | | | | 역할 재검토 (자가 회복은 평정이 담당) |
| Ber_P_BloodJoy | 피의 환희(가칭) | Passive | Sustain | | | | | | | | | | 치명타 시 최대 HP 0.5~1% 확정 회복, 내부 쿨 1초 [제안] |
| Ber_A_Mad | 광란 | Ultimate | Damage | Melee | Physical | | | | | | | | |
| Ber_CB_GiantsLeap | 야수의 도약 | ComboBreaker | Sustain | Self | None | | | | | | | | |
| Ber_P_ExtremeFervor | (패시브) | Passive | | | | | | | | | | | Buff.Passive.Berserker.ExtremeFervor |
| Ber_P_Rage | 분노 | Passive | | | | | | | | | | | 구현됨. 타격 누적 또는 격노로 분노 돌입, 15초 치명타 +10% |
| Ber_P_RageMastery | 분노 숙련 | Passive | | | | | | | | | | | 구현됨. 분노에 필요한 적중 횟수 감소 |
| Ber_P_RageDuration | 지속적 분노 | Passive | | | | | | | | | | | 구현됨. 분노 시간 +5 / +10초 |
| Ber_P_WeaponMastery | 무기 숙련 | Passive | | | | | | | | | | | 구현됨. 물리 공격력 +2 / 4 / 6 / 8 / 10% (대검을 들었을 때만) |

### 2.3 어쌔신 (Assassin) — 근접 딜러 / 주 자원 기력 / 기본 무기 Weapon.Type.Dagger
| SkillId | Name | Type | Role | Delivery | DamageType | Coefficient | Cost | Cooldown | CCTag / Duration | GroggyBuildup | ThreatMultiplier | ChainNext | Notes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Asn_A_ShadowSlash | 그림자 베기 | Active | Damage | Melee | Physical | | | | | | | | |
| Asn_A_StealthAmbush | 은신 기습 | Active | Damage | Melee | Physical | | | | | | | | State.Stealth |
| Asn_P_Backstab | 배후 급습(가칭) | Passive | Sustain | | | | | | | | | | 백어택(후방 120°) 적중 시 확정 치명타 + 피해 일부 흡혈, 내부 쿨 [제안]. Event.BackAttack |
| Asn_A_PhantomStep | 환영 스텝 | Active | Mobility | Self | None | | | | | | | | I-Frame |
| Asn_A_ThousandBlades | 천 개의 칼날 | Ultimate | Damage | Melee | Physical | | | | | | | | |
| Asn_ [TBD] | | Active | | | | | | | | | | | 3~4개 추가 필요 |
| Asn_CB_ShadowSlip | 그림자 소멸 | ComboBreaker | Mobility | Self | None | | | | | | | | 공격자 배후 순간이동 |
| Asn_P_ShadowClone | (패시브) | Passive | | | | | | | | | | | Buff.Passive.Assassin.ShadowClone |

### 2.4 소서러 (Sorcerer) — 원거리 딜러 / 주 자원 도력 / 기본 무기 Weapon.Type.Talisman (부적)
| SkillId | Name | Type | Role | Delivery | DamageType | Coefficient | Cost | Cooldown | CCTag / Duration | GroggyBuildup | ThreatMultiplier | ChainNext | Notes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Sor_A_FireArrow | 화염 화살 | Active | Damage | A | Magical | | | | | | | | Element.Fire |
| Sor_A_ArcaneOrb | 비전 구체 | Active | Damage | B | Magical | | | | | | | | 확정 유도 |
| Sor_A_MeteorCasting | 메테오 | Active | Damage | C | Magical | | | | | | | | Element.Fire |
| Sor_A_Blink | 점멸 | Active | Mobility | Self | None | | | | | | | | |
| Sor_A_Apocalypse | 종말 | Ultimate | Damage | C | Magical | | | | | | | | |
| Sor_ [TBD] | | Active | | | | | | | | | | | 빙결 계열 등 3개 추가 필요 |
| Sor_CB_IceTomb | 얼음 감옥 | ComboBreaker | Sustain | Self | Magical | | | | Knockback / | | | | 무적 중 HP/MP 회복안은 보류 |
| Sor_P_ManaResonance | (패시브) | Passive | | | | | | | | | | | Buff.Passive.Sorcerer.ManaResonance |

### 2.5 아처 (Archer) — [클래스 설계 보류]
* 아래 표는 기존 태그 보존용이며 수치 작성 대상에서 제외.
| SkillId | Name | Type | Role | Delivery | DamageType | Coefficient | Cost | Cooldown | CCTag / Duration | GroggyBuildup | ThreatMultiplier | ChainNext | Notes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Arc_A_PiercingArrow | 관통 화살 | Active | Damage | A | Physical | | | | | | | | |
| Arc_A_PrecisionExplosive | 정밀 폭발 화살 | Active | Damage | A | Physical | | | | | | | | Element.Fire |
| Arc_A_BackflipShot | 백플립 사격 | Active | Mobility | A | Physical | | | | | | | | |
| Arc_A_ArrowRain | 화우의 세례 | Active | Damage | C | Physical | | | | | | | | |
| Arc_A_JustRelease | 저스트 릴리즈 | Active | Damage | A | Physical | | | | | | | | 타이밍 보너스 |
| Arc_ [TBD] | | Active | | | | | | | | | | | 덫/궁극기 등 추가 필요 |
| Arc_CB_VaultShot | 후방 폭발 사격 | ComboBreaker | Mobility | Self | Physical | | | | | | | | Debuff.Slow |
| Arc_P_WeakPointLock | (패시브) | Passive | | | | | | | | | | | Buff.Passive.Archer.WeakPointLock |
| Arc_P_NaturesBreath | 자연의 숨결 | Passive | Sustain | | | | | | | | | | 5초 지속 재생 [제안] |

### 2.6 클레릭 (Cleric) — 힐러/지원 / 주 자원 도력 / 기본 무기 Weapon.Type.Staff (석장)
| SkillId | Name | Type | Role | Delivery | DamageType | Coefficient | Cost | Cooldown | CCTag / Duration | GroggyBuildup | ThreatMultiplier | ChainNext | Notes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Clr_A_Heal | 치유 | Active | Heal | Self | None | | | | | | | | 자신 중심 범위힐 |
| Clr_A_Tranquility | 평온 | Active | Heal | Self | None | | | | | | | | 반경 지속힐 + 정화 |
| Clr_A_SanctuaryOfLife | 생명의 성역 | Active | Heal | C | None | | | | | | | | 지면 장판힐 |
| Clr_A_PurifyingLight | 정화의 빛 | Active | Damage | B | Magical | | | | | | | | Element.Holy |
| Clr_A_AngelWings | 천사의 날개 | Active | Mobility | Self | None | | | | | | | | |
| Clr_A_Aura | 오라 | Active | Buff | Self | None | | | | | | | | 반경 8~12m, 방어/기력/공격 토글 [제안] |
| Clr_A_GoddessBlessing | 여신의 축복 | Ultimate | Heal | Self | None | | | | | | | | 범위 부활 + 회복 |
| Clr_ [TBD] | | Active | | | | | | | | | | | 신성 딜 장판 등 |
| Clr_CB_HolyBarrier | 신의 가호 | ComboBreaker | Sustain | Self | None | | | | | | | | [보류] |
| Clr_P_ [TBD] | | Passive | | | | | | | | | | | 고유 패시브 확정 대기 |

## 3. 작성 체크리스트
* [ ] 클래스별 액티브/패시브 개수 기준 확정
* [ ] 클래스별 재질 마스터리 패시브 지정
* [ ] 모든 스킬 RequiredWeaponTags / HitReaction 입력
* [ ] 모든 스킬 Coefficient / Cost / Cooldown 1차 수치 입력
* [ ] 연계(ChainNext) 및 선행(Prerequisite) 관계 확정
* [ ] 클래스별 DPS 기대값 비교 (딜러 간 ±10% 이내 [제안])
* [ ] 스킬 이름 한글/영문 표기 통일

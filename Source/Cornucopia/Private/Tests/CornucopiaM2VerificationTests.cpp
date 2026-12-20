#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Character/BallisticProjectile.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/Abilities/GA_BlockParry.h"
#include "GAS/Abilities/GA_MeleeAttack.h"
#include "GAS/Abilities/GA_RangedBow.h"
#include "GAS/Abilities/GA_ThrowWeapon.h"
#include "GAS/Effects/ExecCalc_CombatDamage.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "GameplayEffect.h"
#include "Misc/App.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaM2TestFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

/**
 * Isolated headless UWorld harness with a solid ECC_WorldStatic floor box so movement,
 * melee sweeps, ballistic projectile traces, ground sticking, and GAS timers run identically
 * to live PIE without requiring a GUI viewport.
 */
struct FScopedM2TestWorld
{
	UWorld* World = nullptr;
	AActor* FloorActor = nullptr;

	FScopedM2TestWorld()
	{
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
		                            FName(TEXT("CornucopiaM2VerificationWorld")));
		check(World != nullptr);

		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);

		World->InitializeActorsForPlay(FURL());
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			WS->NotifyBeginPlay();
		}
		World->BeginPlay();

		// Spawn a wide ECC_WorldStatic ground plane (Z top surface at 0.0 cm)
		FActorSpawnParameters FloorParams;
		FloorParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		FloorActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector(0.0f, 0.0f, -50.0f),
		                                       FRotator::ZeroRotator, FloorParams);
		if (FloorActor)
		{
			UBoxComponent* FloorBox = NewObject<UBoxComponent>(FloorActor, TEXT("M2TestFloorBox"));
			FloorBox->InitBoxExtent(FVector(5000.0f, 5000.0f, 50.0f));
			FloorBox->SetCollisionObjectType(ECC_WorldStatic);
			FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
			FloorActor->SetRootComponent(FloorBox);
			FloorBox->RegisterComponent();
			FloorActor->SetActorLocation(FVector(0.0f, 0.0f, -50.0f));
		}

		TickWorld(0.05f, 0.016f);
	}

	~FScopedM2TestWorld()
	{
		if (World)
		{
			World->EndPlay(EEndPlayReason::Destroyed);
			World->DestroyWorld(/*bInformEngineOfWorld=*/false);
			if (GEngine)
			{
				GEngine->DestroyWorldContext(World);
			}
			World = nullptr;
		}
	}

	ATributeCharacter* SpawnTribute(const FVector& Location, const FRotator& Rotation, bool bIsDummy = false) const
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATributeCharacter* Tribute =
		    World->SpawnActor<ATributeCharacter>(ATributeCharacter::StaticClass(), Location, Rotation, SpawnParams);
		if (Tribute)
		{
			Tribute->SetIsTrainingDummy(bIsDummy);
			if (UCharacterMovementComponent* MoveComp = Tribute->GetCharacterMovement())
			{
				MoveComp->SetMovementMode(MOVE_Walking);
			}
		}
		return Tribute;
	}

	void TickWorld(float TotalSeconds, float StepSeconds = 0.016f) const
	{
		float Remaining = TotalSeconds;
		while (Remaining > KINDA_SMALL_NUMBER)
		{
			const float Dt = FMath::Min(StepSeconds, Remaining);
			FApp::SetDeltaTime(Dt);
			++GFrameCounter;
			World->Tick(LEVELTICK_All, Dt);
			Remaining -= Dt;
		}
	}
};

void ApplyOverrideScalarGE(UTributeAbilitySystemComponent* ASC, const FGameplayAttribute& Attribute, float Value)
{
	UGameplayEffect* OverrideGE = NewObject<UGameplayEffect>(GetTransientPackage(), NAME_None, RF_Transient);
	OverrideGE->DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayModifierInfo Mod;
	Mod.Attribute = Attribute;
	Mod.ModifierOp = EGameplayModOp::Override;
	Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Value));
	OverrideGE->Modifiers.Add(Mod);

	FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
	const FGameplayEffectSpec Spec(OverrideGE, Ctx, 1.0f);
	ASC->ApplyGameplayEffectSpecToSelf(Spec);
}

int32 CountActiveProjectiles(UWorld* World)
{
	int32 Count = 0;
	for (TActorIterator<ACornucopiaProjectile> It(World); It; ++It)
	{
		if (IsValid(*It))
		{
			++Count;
		}
	}
	return Count;
}

ACornucopiaProjectile* FindFirstProjectile(UWorld* World)
{
	for (TActorIterator<ACornucopiaProjectile> It(World); It; ++It)
	{
		if (IsValid(*It))
		{
			return *It;
		}
	}
	return nullptr;
}
} // namespace

// ============================================================================
// 1. GAS Vitals, Periodic Decay, Threshold Penalties & Untreated Water Rolls
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM2GASVitalsTest, "Cornucopia.M2.GASVitalsAndDecay", CornucopiaM2TestFlags)

bool FCornucopiaM2GASVitalsTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM2TestWorld Harness;
	ATributeCharacter* Tribute = Harness.SpawnTribute(FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator);
	TestNotNull(TEXT("Tribute spawned"), Tribute);
	if (!Tribute)
	{
		return false;
	}

	UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent();
	UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	TestNotNull(TEXT("ASC initialized"), ASC);
	TestNotNull(TEXT("AttributeSet initialized"), Attrs);
	if (!ASC || !Attrs)
	{
		return false;
	}

	// Verify all 9 §2.2 baseline vitals
	TestEqual(TEXT("Baseline Health == 100"), Attrs->GetHealth(), 100.0f, 0.01f);
	TestEqual(TEXT("Baseline Stamina == 100"), Attrs->GetStamina(), 100.0f, 0.01f);
	TestEqual(TEXT("Baseline Hydration == 100"), Attrs->GetHydration(), 100.0f, 0.01f);
	TestEqual(TEXT("Baseline Nutrition == 100"), Attrs->GetNutrition(), 100.0f, 0.01f);
	TestEqual(TEXT("Baseline BodyTemp == 37.0 C"), Attrs->GetBodyTemp(), 37.0f, 0.01f);
	TestEqual(TEXT("Baseline Poise == 100"), Attrs->GetPoise(), 100.0f, 0.01f);
	TestEqual(TEXT("Baseline BleedRate == 0"), Attrs->GetBleedRate(), 0.0f, 0.01f);
	TestEqual(TEXT("Baseline Toxicity == 0"), Attrs->GetToxicity(), 0.0f, 0.01f);
	TestEqual(TEXT("Baseline Encumbrance == 0"), Attrs->GetEncumbrance(), 0.0f, 0.01f);

	// Verify State.PodiumLocked pauses periodic vitals decay
	ASC->AddLooseGameplayTag(CornucopiaTags::State_PodiumLocked);
	Harness.TickWorld(1.0f);
	TestEqual(TEXT("Hydration paused under State.PodiumLocked"), Attrs->GetHydration(), 100.0f, 0.01f);
	TestEqual(TEXT("Nutrition paused under State.PodiumLocked"), Attrs->GetNutrition(), 100.0f, 0.01f);

	// Release podium lock and verify 0.25 s periodic vitals decay + BodyTemp convergence
	ASC->RemoveLooseGameplayTag(CornucopiaTags::State_PodiumLocked);
	Harness.TickWorld(2.1f);
	TestTrue(TEXT("Hydration decayed after 2 s unlocked"), Attrs->GetHydration() < 99.9f);
	TestTrue(TEXT("Nutrition decayed after 2 s unlocked"), Attrs->GetNutrition() < 99.9f);
	TestTrue(TEXT("BodyTemp converged toward ambient biome temperature"), Attrs->GetBodyTemp() < 37.0f);

	// §2.2 Low Nutrition (<25) reduces effective MaxStamina by 15% (100 -> 85)
	ASC->DebugSetVitalByName(FName(TEXT("Nutrition")), 20.0f);
	TestEqual(TEXT("Nutrition < 25 enforces 85.0 effective MaxStamina"), Attrs->GetEffectiveMaxStamina(), 85.0f, 0.01f);
	TestTrue(TEXT("Current Stamina clamped to 85.0 when Nutrition < 25"), Attrs->GetStamina() <= 85.01f);

	// Restore Nutrition and test Stamina exhaustion -> State.Exhausted (2.0 s) + Stamina regen after 1.2 s delay
	ASC->DebugSetVitalByName(FName(TEXT("Nutrition")), 100.0f);
	ASC->ApplyInstantVitalDelta(0.0f, -100.0f, 0.0f, 0.0f, 0.0f, 0.0f);
	TestEqual(TEXT("Stamina depleted to 0"), Attrs->GetStamina(), 0.0f, 0.01f);
	TestTrue(TEXT("Stamina == 0 grants State.Exhausted"), ASC->HasMatchingGameplayTag(CornucopiaTags::State_Exhausted));
	Harness.TickWorld(2.2f);
	TestFalse(TEXT("State.Exhausted clears after 2.0 s"), ASC->HasMatchingGameplayTag(CornucopiaTags::State_Exhausted));
	TestTrue(TEXT("Stamina regenerates after 1.2 s regen delay"), Attrs->GetStamina() > 10.0f);

	// §2.2 Bleed attrition DPS + natural bleed decay (-0.05/s) + State.Bleeding tag
	ASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	ASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 4.0f);
	TestTrue(TEXT("BleedRate > 0 grants State.Bleeding"), ASC->HasMatchingGameplayTag(CornucopiaTags::State_Bleeding));
	const float HealthBeforeBleed = Attrs->GetHealth();
	const float BleedBeforeTick = Attrs->GetBleedRate();
	Harness.TickWorld(1.1f);
	TestTrue(TEXT("Active Bleed drains Health via UExecCalc_VitalsAttrition"),
	         Attrs->GetHealth() < HealthBeforeBleed - 2.5f);
	TestTrue(TEXT("BleedRate decays naturally over time"), Attrs->GetBleedRate() < BleedBeforeTick);

	// §2.2 Toxicity (>20) grants State.Intoxicated, deals Toxicity*0.04 HP/s, and clears naturally (-0.25/s)
	ASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 0.0f);
	ASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	ASC->DebugSetVitalByName(FName(TEXT("Toxicity")), 50.0f);
	TestTrue(TEXT("Toxicity > 20 grants State.Intoxicated"),
	         ASC->HasMatchingGameplayTag(CornucopiaTags::State_Intoxicated));
	const float ToxBeforeTick = Attrs->GetToxicity();
	Harness.TickWorld(1.1f);
	TestTrue(TEXT("Toxicity > 20 drains Health"), Attrs->GetHealth() < 99.0f);
	TestTrue(TEXT("Toxicity clears naturally over time"), Attrs->GetToxicity() < ToxBeforeTick);

	// §2.2 Dehydration (Hydration == 0 -> 1.2 HP/s) & Starvation (Nutrition == 0 -> 0.75 HP/s)
	ASC->DebugSetVitalByName(FName(TEXT("Toxicity")), 0.0f);
	ASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	ASC->DebugSetVitalByName(FName(TEXT("Hydration")), 0.0f);
	ASC->DebugSetVitalByName(FName(TEXT("Nutrition")), 0.0f);
	Harness.TickWorld(1.1f);
	TestTrue(TEXT("Dehydration + Starvation drains Health"), Attrs->GetHealth() < 98.8f);

	// §2.2 Untreated water restores +30 Hydration and respects Standard24 vs QuarterQuell48 probabilities
	ASC->DebugSetVitalByName(FName(TEXT("Hydration")), 40.0f);
	ASC->DebugSetVitalByName(FName(TEXT("Toxicity")), 0.0f);
	const FWaterConsumptionResult StdWater = Tribute->ConsumeUntreatedWater();
	TestEqual(TEXT("Untreated water restores +30 Hydration"), StdWater.AppliedHydrationDelta, 30.0f, 0.01f);
	TestTrue(TEXT("Hydration increased after drinking"), Attrs->GetHydration() >= 69.0f);

	FBiomeEnvironmentSample EnvSample = ASC->SampleBiomeEnvironmentAtLocation(Tribute->GetActorLocation());
	TestTrue(TEXT("QuarterQuell toxic water chance >= Standard24 chance"),
	         EnvSample.QuarterQuellToxicWaterChance > EnvSample.StandardToxicWaterChance);

	// Lethal damage -> Health == 0, State.Dead, IsDead() == true
	ASC->ApplyDamageViaGAS(999.0f, CornucopiaTags::Damage_Hazard_Landmine, Tribute, Tribute);
	TestEqual(TEXT("Lethal damage reduces Health to 0"), Attrs->GetHealth(), 0.0f, 0.01f);
	TestTrue(TEXT("Lethal damage grants State.Dead"), ASC->HasMatchingGameplayTag(CornucopiaTags::State_Dead));
	TestTrue(TEXT("Tribute::IsDead() returns true"), Tribute->IsDead());

	return true;
}

// ============================================================================
// 2. Tribute Tokens: All 8 Bounded [0.85, 1.15] Passive GEs & Single-Stack Guard (#5)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM2TributeTokensTest, "Cornucopia.M2.TributeTokensAndStackingGuard",
                                 CornucopiaM2TestFlags)

bool FCornucopiaM2TributeTokensTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM2TestWorld Harness;
	ATributeCharacter* Tribute = Harness.SpawnTribute(FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator);
	TestNotNull(TEXT("Tribute spawned"), Tribute);
	if (!Tribute)
	{
		return false;
	}

	UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent();
	UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	UTributeTokenComponent* TokenComp = Tribute->GetTokenComponent();
	TestNotNull(TEXT("TokenComponent present"), TokenComp);
	if (!ASC || !Attrs || !TokenComp)
	{
		return false;
	}

	const TArray<FNamedTributeTokenEntry> AllTokens = UTributeTokenComponent::GetAvailableTokens();
	TestEqual(TEXT("Exact 8 Tribute Tokens loaded from DT_TributeTokens"), AllTokens.Num(), 8);

	const TArray<FName> AllTokenAttrNames = {
	    FName(TEXT("BowDrawStaminaCost")), FName(TEXT("SprintStaminaCost")),    FName(TEXT("IncomingBleedRate")),
	    FName(TEXT("CraftDurationScale")), FName(TEXT("HydrationDrainRate")),   FName(TEXT("CrouchNoiseRadius")),
	    FName(TEXT("PoiseRegenRate")),     FName(TEXT("IncomingToxicityRate")),
	};

	// Verify every single one of the 8 Tribute Tokens
	for (const FNamedTributeTokenEntry& Entry : AllTokens)
	{
		const bool bEquipped = Tribute->EquipTributeToken(Entry.TokenId);
		TestTrue(FString::Printf(TEXT("EquipTributeToken('%s') succeeded"), *Entry.TokenId.ToString()), bEquipped);
		TestEqual(FString::Printf(TEXT("EquippedTokenId == %s"), *Entry.TokenId.ToString()),
		          TokenComp->GetEquippedTokenId(), Entry.TokenId);
		TestEqual(FString::Printf(TEXT("TokenTagCount == 1 for %s"), *Entry.TokenId.ToString()),
		          ASC->GetEquippedTokenTagCount(), 1);
		TestTrue(FString::Printf(TEXT("ASC owns %s tag"), *Entry.Row.TokenTag.ToString()),
		         ASC->HasMatchingGameplayTag(Entry.Row.TokenTag));
		TestEqual(FString::Printf(TEXT("StackCount == 1 for %s"), *Entry.TokenId.ToString()),
		          TokenComp->GetActiveTokenStackCount(), 1);
		TestTrue(FString::Printf(TEXT("Diegetic charm attached for %s"), *Entry.TokenId.ToString()),
		         TokenComp->IsCharmVisualAttached());

		const FGameplayAttribute TargetAttr =
		    UTributeAttributeSet::FindTokenTargetAttributeByName(Entry.Row.TargetAttribute);
		TestTrue(FString::Printf(TEXT("TargetAttribute '%s' resolved"), *Entry.Row.TargetAttribute.ToString()),
		         TargetAttr.IsValid());

		const float ExpectedScalar =
		    UTributeTokenComponent::ComputeClampedModifierScalar(Entry.Row.ModifierOp, Entry.Row.ModifierMagnitude);
		const float ActualScalar = TargetAttr.GetNumericValue(Attrs);
		TestEqual(FString::Printf(TEXT("%s scalar matches %.2f"), *Entry.TokenId.ToString(), ExpectedScalar),
		          ActualScalar, ExpectedScalar, 0.002f);
		TestTrue(FString::Printf(TEXT("%s scalar within strict [0.85, 1.15]"), *Entry.TokenId.ToString()),
		         ActualScalar >= 0.85f - KINDA_SMALL_NUMBER && ActualScalar <= 1.15f + KINDA_SMALL_NUMBER);
		const float DeltaAbs = FMath::Abs(ActualScalar - 1.0f);
		TestTrue(FString::Printf(TEXT("%s magnitude within strict [5%%, 15%%]"), *Entry.TokenId.ToString()),
		         DeltaAbs >= 0.05f - 0.001f && DeltaAbs <= 0.15f + 0.001f);

		// Confirm non-target token attributes remain neutral (1.0)
		for (const FName& OtherAttrName : AllTokenAttrNames)
		{
			if (OtherAttrName != Entry.Row.TargetAttribute)
			{
				const FGameplayAttribute OtherAttr =
				    UTributeAttributeSet::FindTokenTargetAttributeByName(OtherAttrName);
				TestEqual(FString::Printf(TEXT("Non-target %s stays 1.0 when %s equipped"), *OtherAttrName.ToString(),
				                          *Entry.TokenId.ToString()),
				          OtherAttr.GetNumericValue(Attrs), 1.0f, 0.002f);
			}
		}
	}

	// §1.5 Failure Mode #5: Verify single-stack guard rejects duplicate ApplyToken without stacking
	TestTrue(TEXT("Equip TOK_MockingjayPin for stacking guard check"),
	         Tribute->EquipTributeToken(FName(TEXT("TOK_MockingjayPin"))));
	bool bDuplicateAllowed = true;
	{
		TGuardValue<bool> SuppressEnsureErrors(FAutomationTestBase::bSuppressLogErrors, true);
		TGuardValue<bool> SuppressEnsureWarnings(FAutomationTestBase::bSuppressLogWarnings, true);
		AddExpectedError(TEXT("Ensure condition failed: ExistingTokenTagCount == 0"),
		                 EAutomationExpectedErrorFlags::Contains, 0);
		bDuplicateAllowed = TokenComp->ApplyToken(FName(TEXT("TOK_CoalCharm")));
	}
	TestFalse(TEXT("Duplicate ApplyToken() blocked when TokenTagCount > 0"), bDuplicateAllowed);
	TestEqual(TEXT("TokenTagCount remains strictly 1 after blocked duplicate"), ASC->GetEquippedTokenTagCount(), 1);
	TestEqual(TEXT("Active stack count remains strictly 1"), TokenComp->GetActiveTokenStackCount(), 1);
	TestEqual(TEXT("Original TOK_MockingjayPin remains equipped"), TokenComp->GetEquippedTokenId(),
	          FName(TEXT("TOK_MockingjayPin")));

	// Verify static clamping helper bounds extreme magnitudes into [0.85, 1.15] and [5%, 15%]
	TestEqual(TEXT("Clamp -0.50 -> 0.85"),
	          UTributeTokenComponent::ComputeClampedModifierScalar(FName(TEXT("Multiply")), -0.50f), 0.85f, 0.001f);
	TestEqual(TEXT("Clamp +0.50 -> 1.15"),
	          UTributeTokenComponent::ComputeClampedModifierScalar(FName(TEXT("Multiply")), 0.50f), 1.15f, 0.001f);
	TestEqual(TEXT("Clamp -0.01 -> 0.95"),
	          UTributeTokenComponent::ComputeClampedModifierScalar(FName(TEXT("Multiply")), -0.01f), 0.95f, 0.001f);
	TestEqual(TEXT("Clamp +0.01 -> 1.05"),
	          UTributeTokenComponent::ComputeClampedModifierScalar(FName(TEXT("Multiply")), 0.01f), 1.05f, 0.001f);

	// Remove token cleanly and verify neutral reset
	TokenComp->RemoveEquippedToken();
	TestEqual(TEXT("TokenTagCount == 0 after removal"), ASC->GetEquippedTokenTagCount(), 0);
	TestEqual(TEXT("StackCount == 0 after removal"), TokenComp->GetActiveTokenStackCount(), 0);
	TestEqual(TEXT("BowDrawStaminaCost reset to 1.0"), Attrs->GetBowDrawStaminaCost(), 1.0f, 0.001f);

	// Verify UTributeAttributeSet hard-clamps rogue GEs attempting to push token scalars outside [0.85, 1.15]
	ApplyOverrideScalarGE(ASC, UTributeAttributeSet::GetIncomingBleedRateAttribute(), 0.25f);
	TestEqual(TEXT("Rogue GE 0.25 clamped to 0.85"), Attrs->GetIncomingBleedRate(), 0.85f, 0.001f);
	ApplyOverrideScalarGE(ASC, UTributeAttributeSet::GetIncomingBleedRateAttribute(), 2.50f);
	TestEqual(TEXT("Rogue GE 2.50 clamped to 1.15"), Attrs->GetIncomingBleedRate(), 1.15f, 0.001f);

	return true;
}

// ============================================================================
// 3. 5-Archetype Combat, Directional Sweeps, 180 ms Parry, Poise Break & 45 ms Hit-Stop
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM2CombatTest, "Cornucopia.M2.CombatFiveArchetypesParryHitStop",
                                 CornucopiaM2TestFlags)

bool FCornucopiaM2CombatTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM2TestWorld Harness;
	ATributeCharacter* Attacker = Harness.SpawnTribute(FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, false);
	ATributeCharacter* Dummy = Harness.SpawnTribute(FVector(130.0f, 0.0f, 96.0f), FRotator(0.0f, 180.0f, 0.0f), true);
	TestNotNull(TEXT("Attacker spawned"), Attacker);
	TestNotNull(TEXT("Dummy spawned"), Dummy);
	if (!Attacker || !Dummy)
	{
		return false;
	}

	UTributeAbilitySystemComponent* AttackerASC = Attacker->GetTributeAbilitySystemComponent();
	UTributeAttributeSet* AttackerAttrs = Attacker->GetTributeAttributeSet();
	UTributeAbilitySystemComponent* DummyASC = Dummy->GetTributeAbilitySystemComponent();
	UTributeAttributeSet* DummyAttrs = Dummy->GetTributeAttributeSet();

	// 1. Verify all 5 weapon archetypes equip cleanly with valid DT_Items parameters
	struct FArchetypeCheck
	{
		FName ItemId;
		ECornucopiaWeaponArchetype ExpectedArchetype;
	};
	const FArchetypeCheck AllFive[] = {
	    {FName(TEXT("WPN_CombatKnife")), ECornucopiaWeaponArchetype::CombatKnife},
	    {FName(TEXT("WPN_HuntingSpear")), ECornucopiaWeaponArchetype::Spear},
	    {FName(TEXT("WPN_Hatchet")), ECornucopiaWeaponArchetype::Hatchet},
	    {FName(TEXT("WPN_RecurveBow")), ECornucopiaWeaponArchetype::RecurveBow},
	    {FName(TEXT("WPN_ImprovisedSling")), ECornucopiaWeaponArchetype::ImprovisedSling},
	};
	for (const FArchetypeCheck& Check : AllFive)
	{
		TestTrue(FString::Printf(TEXT("Equip %s"), *Check.ItemId.ToString()),
		         Attacker->EquipWeaponById(Check.ItemId, /*bGrantStarterAmmo=*/true));
		TestEqual(FString::Printf(TEXT("Archetype matches for %s"), *Check.ItemId.ToString()),
		          Attacker->GetEquippedWeaponArchetype(), Check.ExpectedArchetype);
		TestTrue(FString::Printf(TEXT("BaseDamage > 0 for %s"), *Check.ItemId.ToString()),
		         Attacker->GetEquippedWeaponRow().BaseDamage > 0.0f);
	}

	// 2. Combat Knife directional light combo (LeftToRight / RightToLeft) + 6-substep sweep + 30 ms hit-stop
	Attacker->EquipWeaponById(FName(TEXT("WPN_CombatKnife")), false);
	DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Poise")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 0.0f);

	TestTrue(TEXT("Knife Light Attack #1 activated"), Attacker->RequestMeleeAttack(/*bHeavy=*/false));
	const EMeleeSwingDirection Dir1 = Attacker->GetMeleeSwingDirection();
	TestEqual(TEXT("Knife Light #1 starts with natural RightToLeft forehand slash"), static_cast<uint8>(Dir1),
	          static_cast<uint8>(EMeleeSwingDirection::RightToLeft));

	bool bObservedLightHitStop = false;
	for (int32 Step = 0; Step < 45; ++Step)
	{
		Harness.TickWorld(0.015f, 0.015f);
		if (Attacker->CustomTimeDilation < 0.2f && Dummy->CustomTimeDilation < 0.2f)
		{
			bObservedLightHitStop = true;
		}
	}
	TestTrue(TEXT("Knife Light sweep dealt HP damage to dummy"), DummyAttrs->GetHealth() < 100.0f);
	TestTrue(TEXT("Knife Light sweep applied bleed to dummy"), DummyAttrs->GetBleedRate() > 0.0f);
	TestTrue(TEXT("Knife Light triggered 0.08x hit-stop on attacker & dummy"), bObservedLightHitStop);
	TestEqual(TEXT("Hit-stop restored CustomTimeDilation to 1.0"), Attacker->CustomTimeDilation, 1.0f, 0.01f);

	// Combo alternation check
	AttackerASC->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);
	TestTrue(TEXT("Knife Light Attack #2 activated"), Attacker->RequestMeleeAttack(/*bHeavy=*/false));
	const EMeleeSwingDirection Dir2 = Attacker->GetMeleeSwingDirection();
	TestEqual(TEXT("Knife Light #2 alternates to LeftToRight"), static_cast<uint8>(Dir2),
	          static_cast<uint8>(EMeleeSwingDirection::LeftToRight));
	Harness.TickWorld(0.75f);

	// 3. Hunting Spear Thrust swing at 200 cm spear reach
	Dummy->SetActorLocation(FVector(200.0f, 0.0f, 96.0f));
	DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Poise")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 0.0f);
	Attacker->EquipWeaponById(FName(TEXT("WPN_HuntingSpear")), false);
	AttackerASC->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);
	TestTrue(TEXT("Spear Light Thrust activated"), Attacker->RequestMeleeAttack(/*bHeavy=*/false));
	TestEqual(TEXT("Spear uses Thrust swing direction"), static_cast<uint8>(Attacker->GetMeleeSwingDirection()),
	          static_cast<uint8>(EMeleeSwingDirection::Thrust));
	Harness.TickWorld(0.75f);
	TestTrue(TEXT("Spear Thrust reached and damaged dummy at 200 cm"), DummyAttrs->GetHealth() < 100.0f);

	// 4. Hatchet Heavy Overhead attack: 1.75x HP, 2.2x Poise, 45 ms hit-stop & Guard Break on non-parried Block
	Dummy->SetActorLocation(FVector(135.0f, 0.0f, 96.0f));
	DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Poise")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 0.0f);
	Attacker->EquipWeaponById(FName(TEXT("WPN_Hatchet")), false);
	AttackerASC->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);

	// Put dummy into sustained State.Blocking (past 180 ms parry window)
	TestTrue(TEXT("Dummy holds block"), Dummy->RequestBlockParry(/*bTapParryOnly=*/false));
	Harness.TickWorld(0.25f);
	TestTrue(TEXT("Dummy is in State.Blocking"), Dummy->IsBlocking());
	TestFalse(TEXT("Dummy 180 ms parry window expired"), Dummy->IsParryWindowActive());

	// First verify Light Attack is mitigated to 0.25x & 0 bleed while blocking
	const float HpBeforeBlockedLight = DummyAttrs->GetHealth();
	const FCombatDamageResult BlockedLightRes = DummyASC->ApplyCombatDamageViaGAS(
	    32.0f, CornucopiaTags::Damage_Melee_Light, Attacker, Attacker, 42.0f, 2.8f, 0.0f, FName(TEXT("spine_02")));
	TestTrue(TEXT("Light attack against State.Blocking flagged bWasBlocked"), BlockedLightRes.bWasBlocked);
	TestEqual(TEXT("Blocked light attack deals 0.25x HP damage (8.0)"), HpBeforeBlockedLight - DummyAttrs->GetHealth(),
	          8.0f, 0.05f);
	TestEqual(TEXT("Blocked light attack applies 0 bleed"), DummyAttrs->GetBleedRate(), 0.0f, 0.01f);

	// Now swing real Hatchet Heavy Overhead against blocking dummy -> breaks block, deals 1.75x HP, 2.2x Poise, 45 ms
	// hit-stop (give dummy 250 HP headroom so an overhead head cleave doesn't eliminate it before Poise/Parry checks)
	DummyAttrs->SetMaxHealth(250.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 250.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Poise")), 100.0f);
	TestTrue(TEXT("Hatchet Heavy Overhead activated"), Attacker->RequestMeleeAttack(/*bHeavy=*/true));
	TestEqual(TEXT("Heavy attack uses Overhead swing direction"),
	          static_cast<uint8>(Attacker->GetMeleeSwingDirection()),
	          static_cast<uint8>(EMeleeSwingDirection::Overhead));

	bool bObservedHeavyHitStop = false;
	for (int32 Step = 0; Step < 75; ++Step)
	{
		Harness.TickWorld(0.015f, 0.015f);
		if (FMath::IsNearlyEqual(Attacker->CustomTimeDilation, ATributeCharacter::HitStopTimeDilation, 0.01f) &&
		    FMath::IsNearlyEqual(Dummy->CustomTimeDilation, ATributeCharacter::HitStopTimeDilation, 0.01f))
		{
			bObservedHeavyHitStop = true;
		}
	}
	TestFalse(TEXT("Heavy attack broke dummy State.Blocking"), Dummy->IsBlocking());
	TestTrue(TEXT("Heavy attack dealt >= 50 HP damage (1.75x)"), (250.0f - DummyAttrs->GetHealth()) >= 50.0f);
	TestTrue(TEXT("Heavy attack dealt >= 90 Poise damage (2.2x)"), DummyAttrs->GetPoise() <= 10.0f);
	TestTrue(TEXT("Heavy attack triggered 45 ms 0.08x hit-stop on both"), bObservedHeavyHitStop);
	DummyAttrs->SetMaxHealth(100.0f);

	// 5. Universal 180 ms Parry Window: 0 HP dmg, -100% attacker Poise, 1.2 s stagger, +22 defender Stamina, 65 ms
	// hit-stop
	Harness.TickWorld(0.5f); // Clear parry re-trigger cooldown (0.35 s)
	DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Stamina")), 50.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Poise")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 0.0f);
	AttackerASC->DebugSetVitalByName(FName(TEXT("Poise")), 100.0f);
	AttackerASC->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);

	TestTrue(TEXT("Dummy triggers 180 ms tap parry"), Dummy->RequestBlockParry(/*bTapParryOnly=*/true));
	TestTrue(TEXT("Dummy enters State.ParryWindow immediately"), Dummy->IsParryWindowActive());

	const FCombatDamageResult ParryRes = DummyASC->ApplyCombatDamageViaGAS(
	    32.0f, CornucopiaTags::Damage_Melee_Heavy, Attacker, Attacker, 92.4f, 3.5f, 0.0f, FName(TEXT("spine_02")));
	TestTrue(TEXT("Melee strike into 180 ms ParryWindow flagged bWasParried"), ParryRes.bWasParried);
	TestEqual(TEXT("Parry deals 0 HP damage"), DummyAttrs->GetHealth(), 100.0f, 0.01f);
	TestEqual(TEXT("Parry applies 0 bleed"), DummyAttrs->GetBleedRate(), 0.0f, 0.01f);
	TestEqual(TEXT("Parry restores +22 defender Stamina (50 -> 72)"), DummyAttrs->GetStamina(), 72.0f, 0.5f);
	TestEqual(TEXT("Parry reduces attacker Poise by -100% to 0"), AttackerAttrs->GetPoise(), 0.0f, 0.01f);
	TestTrue(TEXT("Parry applies State.ParryStaggered to attacker"), Attacker->IsParryStaggered());
	TestTrue(TEXT("Parry applies State.PoiseBroken to attacker"), Attacker->IsPoiseBroken());
	TestEqual(TEXT("Parry triggers 0.08x hit-stop on attacker"), Attacker->CustomTimeDilation,
	          ATributeCharacter::HitStopTimeDilation, 0.01f);
	TestEqual(TEXT("Parry triggers 0.08x hit-stop on defender"), Dummy->CustomTimeDilation,
	          ATributeCharacter::HitStopTimeDilation, 0.01f);

	// Wait for 1.2 s stagger + 1.4 s poise-break clear
	Harness.TickWorld(1.5f);
	TestFalse(TEXT("Attacker State.ParryStaggered clears after 1.2 s"), Attacker->IsParryStaggered());
	TestFalse(TEXT("Attacker State.PoiseBroken clears after 1.4 s"), Attacker->IsPoiseBroken());

	// 6. Poise Break 1.5x melee vulnerability verification
	DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Poise")), 10.0f);
	const FCombatDamageResult BreakRes = DummyASC->ApplyCombatDamageViaGAS(
	    20.0f, CornucopiaTags::Damage_Melee_Light, Attacker, Attacker, 30.0f, 0.0f, 0.0f, FName(TEXT("spine_02")));
	TestTrue(TEXT("Poise depletion triggers bCausedPoiseBreak"), BreakRes.bCausedPoiseBreak);
	TestTrue(TEXT("Dummy enters State.PoiseBroken"), Dummy->IsPoiseBroken());

	const float HpBeforeVulnerableHit = DummyAttrs->GetHealth();
	DummyASC->ApplyCombatDamageViaGAS(20.0f, CornucopiaTags::Damage_Melee_Light, Attacker, Attacker, 0.0f, 0.0f, 0.0f,
	                                  FName(TEXT("spine_02")));
	TestEqual(TEXT("Poise-broken dummy takes exact 1.5x melee damage (30.0)"),
	          HpBeforeVulnerableHit - DummyAttrs->GetHealth(), 30.0f, 0.05f);

	// 7. Dodge i-frames evade melee damage completely
	Harness.TickWorld(1.5f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	DummyASC->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);
	TestTrue(TEXT("Dummy activates Dodge"), Dummy->RequestDodge());
	TestTrue(TEXT("Dummy enters State.Dodging"), Dummy->IsDodging());
	const FCombatDamageResult DodgeRes = DummyASC->ApplyCombatDamageViaGAS(
	    36.0f, CornucopiaTags::Damage_Melee_Heavy, Attacker, Attacker, 50.0f, 3.0f, 0.0f, FName(TEXT("head")));
	TestTrue(TEXT("Attack during State.Dodging flagged bWasDodged"), DodgeRes.bWasDodged);
	TestEqual(TEXT("Dodged attack deals 0 HP damage"), DummyAttrs->GetHealth(), 100.0f, 0.01f);

	return true;
}

// ============================================================================
// 4. Ballistic Drop, Bone-Zone Multipliers (2.2x / 1.0x / 0.70x) & 100% Recovery
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM2BallisticsTest, "Cornucopia.M2.BallisticsBoneZonesAndRecovery",
                                 CornucopiaM2TestFlags)

bool FCornucopiaM2BallisticsTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM2TestWorld Harness;
	ATributeCharacter* Shooter = Harness.SpawnTribute(FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, false);
	ATributeCharacter* Dummy = Harness.SpawnTribute(FVector(800.0f, 0.0f, 96.0f), FRotator(0.0f, 180.0f, 0.0f), true);
	TestNotNull(TEXT("Shooter spawned"), Shooter);
	TestNotNull(TEXT("Dummy spawned"), Dummy);
	if (!Shooter || !Dummy)
	{
		return false;
	}

	UTributeAbilitySystemComponent* DummyASC = Dummy->GetTributeAbilitySystemComponent();
	UTributeAttributeSet* DummyAttrs = Dummy->GetTributeAttributeSet();

	// 1. Verify deterministic kinematic gravity drop matches z(t) = z0 - 0.5 * 980 * t^2
	const FVector StartLoc(0.0f, 0.0f, 500.0f);
	const FVector LaunchVel(UGA_RangedBow::BowFullSpeedCmPerSec, 0.0f, 0.0f);
	const TArray<FVector> PreviewPts =
	    ACornucopiaProjectile::ComputeTrajectoryPreviewPoints(StartLoc, LaunchVel, 1.0f, 0.10f, 10);
	TestEqual(TEXT("Preview generated 11 points"), PreviewPts.Num(), 11);
	// At t = 1.0 s (index 10): expected drop = 0.5 * 980 * 1^2 = 490 cm -> Z = 10 cm
	TestEqual(TEXT("Ballistic trajectory drop at t=1.0 s is exact -490 cm"), PreviewPts[10].Z, 10.0, 0.5);

	// Verify bone-zone multiplier table explicitly
	TestEqual(TEXT("Head bone multiplier == 2.2x"), UExecCalc_CombatDamage::GetBoneZoneMultiplier(FName(TEXT("head"))),
	          2.2f, 0.001f);
	TestEqual(TEXT("Torso bone multiplier == 1.0x"),
	          UExecCalc_CombatDamage::GetBoneZoneMultiplier(FName(TEXT("spine_02"))), 1.0f, 0.001f);
	TestEqual(TEXT("Limb bone multiplier == 0.70x"),
	          UExecCalc_CombatDamage::GetBoneZoneMultiplier(FName(TEXT("thigh_r"))), 0.70f, 0.001f);

	// 2. Live ACornucopiaProjectile bone-zone hit detection against dummy capsule (Head / Torso / Limb)
	const float DummyCenterZ = static_cast<float>(Dummy->GetActorLocation().Z);
	const float CapsuleHalfH = Dummy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float ArrowBaseDmg = 44.0f;

	auto FireTestArrowAtZ = [&](float TargetZ, float ExpectedDamage, const TCHAR* ZoneLabel) -> ACornucopiaProjectile*
	{
		DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
		DummyASC->DebugSetVitalByName(FName(TEXT("Poise")), 100.0f);
		DummyASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 0.0f);

		const FVector MuzzleLoc(500.0f, 0.0f, TargetZ);
		const FTransform SpawnXform(FRotator::ZeroRotator, MuzzleLoc);
		ACornucopiaProjectile* Arrow = Harness.World->SpawnActorDeferred<ACornucopiaProjectile>(
		    ACornucopiaProjectile::StaticClass(), SpawnXform, Shooter, Shooter,
		    ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Arrow)
		{
			return nullptr;
		}

		FCornucopiaProjectileLaunchParams Params;
		Params.SourceItemId = FName(TEXT("AMMO_Arrow"));
		Params.WeaponArchetype = ECornucopiaWeaponArchetype::RecurveBow;
		Params.DamageTag = CornucopiaTags::Damage_Ballistic_Arrow;
		Params.LaunchVelocity = FVector(UGA_RangedBow::BowFullSpeedCmPerSec, 0.0f, 0.0f);
		Params.GravityScale = 0.0f; // Flat shot for exact height-zone hit verification
		Params.BaseDamage = ArrowBaseDmg;
		Params.PoiseDamage = 22.0f;
		Params.BleedApplyRate = 2.2f;
		Params.bRecoverable = true;
		Params.InstigatorActor = Shooter;
		Params.DamageCauserActor = Shooter;
		Arrow->InitializeProjectile(Params);
		Arrow->FinishSpawning(SpawnXform);

		Harness.TickWorld(0.12f, 0.01f);

		const float ActualDmg = 100.0f - DummyAttrs->GetHealth();
		TestTrue(FString::Printf(TEXT("Arrow [%s] impacted & stuck in target"), ZoneLabel), Arrow->IsStuck());
		TestEqual(FString::Printf(TEXT("Arrow [%s] dealt %.1f HP damage"), ZoneLabel, ExpectedDamage), ActualDmg,
		          ExpectedDamage, 0.25f);
		return Arrow;
	};

	// Head zone: top 22% (Z = CenterZ + 0.72 * HalfHeight) -> 44 * 2.2 = 96.8
	ACornucopiaProjectile* HeadArrow =
	    FireTestArrowAtZ(DummyCenterZ + CapsuleHalfH * 0.72f, ArrowBaseDmg * 2.2f, TEXT("Head 2.2x"));
	TestNotNull(TEXT("Head arrow spawned"), HeadArrow);

	// Verify 100% recovery of arrow embedded in target tribute
	const int32 ArrowsBeforeTargetRecover = Shooter->GetAmmoCount(FName(TEXT("AMMO_Arrow")));
	if (HeadArrow)
	{
		TestTrue(TEXT("Arrow embedded in target is recoverable"), HeadArrow->IsRecoverable());
		TestTrue(TEXT("Recover arrow from target"), HeadArrow->TryRecoverByTribute(Shooter));
		TestEqual(TEXT("Arrow ammo increased by +1 after target recovery"),
		          Shooter->GetAmmoCount(FName(TEXT("AMMO_Arrow"))), ArrowsBeforeTargetRecover + 1);
	}

	// Torso zone: center (Z = CenterZ) -> 44 * 1.0 = 44.0
	if (ACornucopiaProjectile* TorsoArrow = FireTestArrowAtZ(DummyCenterZ, ArrowBaseDmg * 1.0f, TEXT("Torso 1.0x")))
	{
		TorsoArrow->Destroy();
	}

	// Limb zone: lower 38% (Z = CenterZ - 0.55 * HalfHeight) -> 44 * 0.70 = 30.8
	if (ACornucopiaProjectile* LimbArrow =
	        FireTestArrowAtZ(DummyCenterZ - CapsuleHalfH * 0.55f, ArrowBaseDmg * 0.70f, TEXT("Limb 0.70x")))
	{
		LimbArrow->Destroy();
	}

	// 3. Full Recurve Bow draw/release GAS ability + terrain stick + 100% arrow recovery
	Shooter->EquipWeaponById(FName(TEXT("WPN_RecurveBow")), /*bGrantStarterAmmo=*/true);
	const int32 InitialArrows = Shooter->GetAmmoCount(FName(TEXT("AMMO_Arrow")));
	TestTrue(TEXT("Shooter has starter arrows"), InitialArrows > 0);
	const float InitialStamina = Shooter->GetTributeAttributeSet()->GetStamina();

	Shooter->HandlePrimaryAttackPressed();
	TestTrue(TEXT("Bow draw enters State.BowDrawing"), Shooter->IsBowDrawing());
	TestEqual(TEXT("Bow draw transitions camera to BowADS"), static_cast<uint8>(Shooter->GetCameraMode()),
	          static_cast<uint8>(ETributeCameraMode::BowADS));

	Harness.TickWorld(1.20f, 0.02f);
	TestTrue(TEXT("Full draw reaches DrawAlpha >= 0.99"), Shooter->GetBowDrawAlpha() >= 0.99f);
	TestTrue(TEXT("Bow draw drains Stamina"), Shooter->GetTributeAttributeSet()->GetStamina() < InitialStamina - 4.0f);

	Shooter->HandlePrimaryAttackReleased();
	TestEqual(TEXT("Bow release consumed 1 arrow"), Shooter->GetAmmoCount(FName(TEXT("AMMO_Arrow"))),
	          InitialArrows - 1);
	TestTrue(TEXT("Bow release spawned ACornucopiaProjectile"), CountActiveProjectiles(Harness.World) >= 1);

	// Step projectile through live gravity drop until it hits the terrain floor
	ACornucopiaProjectile* BowArrow = FindFirstProjectile(Harness.World);
	const double ArrowStartZ = BowArrow ? BowArrow->GetActorLocation().Z : 0.0;
	Harness.TickWorld(0.15f, 0.015f);
	if (BowArrow && !BowArrow->IsStuck())
	{
		TestTrue(TEXT("Live bow arrow drops under 1.0x gravity"), BowArrow->GetActorLocation().Z < ArrowStartZ);
	}
	Harness.TickWorld(0.60f, 0.015f);
	TestTrue(TEXT("Live bow arrow impacted & stuck in terrain/target"), BowArrow && BowArrow->IsStuck());
	if (BowArrow)
	{
		TestTrue(TEXT("Stuck bow arrow is recoverable"), BowArrow->IsRecoverable());
		TestTrue(TEXT("100% recovery restores arrow ammo count"), BowArrow->TryRecoverByTribute(Shooter));
		TestEqual(TEXT("Arrow ammo fully restored to pre-shot count"), Shooter->GetAmmoCount(FName(TEXT("AMMO_Arrow"))),
		          InitialArrows);
	}

	// 4. Improvised Sling draw/release ballistic check (non-recoverable stone)
	Shooter->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);
	Shooter->EquipWeaponById(FName(TEXT("WPN_ImprovisedSling")), /*bGrantStarterAmmo=*/true);
	const int32 InitialStones = Shooter->GetAmmoCount(FName(TEXT("AMMO_SlingStone")));
	Shooter->HandlePrimaryAttackPressed();
	Harness.TickWorld(0.90f, 0.02f);
	Shooter->HandlePrimaryAttackReleased();
	TestEqual(TEXT("Sling release consumed 1 stone"), Shooter->GetAmmoCount(FName(TEXT("AMMO_SlingStone"))),
	          InitialStones - 1);
	ACornucopiaProjectile* SlingStone = FindFirstProjectile(Harness.World);
	TestNotNull(TEXT("Sling spawned ACornucopiaProjectile"), SlingStone);
	Harness.TickWorld(0.60f, 0.015f);
	if (SlingStone && IsValid(SlingStone))
	{
		TestFalse(TEXT("Sling stone is non-recoverable per DT_Items"), SlingStone->IsRecoverable());
		SlingStone->Destroy();
	}

	// 5. Thrown Hunting Spear (3400 cm/s) + terrain stick + 100% inventory recovery
	Shooter->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);
	UInventoryComponent* Inv = Shooter->GetInventoryComponent();
	TestNotNull(TEXT("InventoryComponent present"), Inv);
	TestTrue(TEXT("Add WPN_HuntingSpear to inventory"), Inv->AddItemSimple(FName(TEXT("WPN_HuntingSpear")), 1, true));
	TestTrue(TEXT("Equip WPN_HuntingSpear"), Shooter->EquipWeaponById(FName(TEXT("WPN_HuntingSpear")), false));
	TestTrue(TEXT("RequestThrowWeapon activated for Spear"), Shooter->RequestThrowWeapon());

	// Tick past 0.18 s throw windup + flight into ground/target
	Harness.TickWorld(0.22f, 0.015f);
	TestEqual(TEXT("Thrown Spear removed from inventory during flight"),
	          Inv->GetItemCount(FName(TEXT("WPN_HuntingSpear"))), 0);
	ACornucopiaProjectile* ThrownSpear = FindFirstProjectile(Harness.World);
	TestNotNull(TEXT("Thrown Spear projectile spawned"), ThrownSpear);
	if (ThrownSpear)
	{
		TestEqual(TEXT("Thrown Spear launch speed matches 3400 cm/s"),
		          static_cast<float>(ThrownSpear->GetCurrentVelocity().Size()),
		          UGA_ThrowWeapon::SpearThrowSpeedCmPerSec, 150.0f);
	}
	Harness.TickWorld(0.80f, 0.015f);
	TestTrue(TEXT("Thrown Spear stuck in terrain/target"), ThrownSpear && ThrownSpear->IsStuck());
	if (ThrownSpear)
	{
		TestTrue(TEXT("Stuck Spear is 100% recoverable"), ThrownSpear->IsRecoverable());
		TestTrue(TEXT("Recovering Spear succeeds"), ThrownSpear->TryRecoverByTribute(Shooter));
		TestEqual(TEXT("Recovered Spear returned to inventory"), Inv->GetItemCount(FName(TEXT("WPN_HuntingSpear"))), 1);
	}

	return true;
}

// ============================================================================
// 5. Inventory Weight/Encumbrance Penalties & Survival Item Consumption
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM2InventoryTest, "Cornucopia.M2.InventoryEncumbranceAndConsumables",
                                 CornucopiaM2TestFlags)

bool FCornucopiaM2InventoryTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM2TestWorld Harness;
	ATributeCharacter* Tribute = Harness.SpawnTribute(FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, false);
	TestNotNull(TEXT("Tribute spawned"), Tribute);
	if (!Tribute)
	{
		return false;
	}

	UInventoryComponent* Inv = Tribute->GetInventoryComponent();
	UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent();
	UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	UCharacterMovementComponent* MoveComp = Tribute->GetCharacterMovement();
	TestNotNull(TEXT("InventoryComponent present"), Inv);
	if (!Inv || !ASC || !Attrs || !MoveComp)
	{
		return false;
	}

	// Verify full 29-row DT_Items catalog loads cleanly
	TMap<FName, FItemDataRow> AllItems;
	UInventoryComponent::LoadAllItemRows(AllItems);
	TestEqual(TEXT("All 29 DT_Items rows loaded"), AllItems.Num(), 29);

	// 1. Baseline Unencumbered (0 / 30 kg -> Jog = 430 cm/s, Sprint = 640 cm/s)
	TestEqual(TEXT("Baseline MaxWeightKg == 30.0"), Inv->GetMaxWeightKg(), 30.0f, 0.01f);
	TestFalse(TEXT("Baseline IsEncumbered == false"), Inv->IsEncumbered());
	TestFalse(TEXT("Baseline IsOverloaded == false"), Inv->IsOverloaded());
	Harness.TickWorld(1.0f);
	TestEqual(TEXT("Unencumbered Jog speed == 430 cm/s"), MoveComp->MaxWalkSpeed, ATributeCharacter::JogSpeedCmPerSec,
	          2.0f);

	// 2. Push weight into >75% (22.5..29.9 kg) using real inventory items -> -15% speed penalty
	int32 AddedQty = 0;
	// 5 x MAT_HardwoodBranch (0.8 kg = 4.0) + 2 x WPN_HuntingSpear (2.1 kg) etc. Let's add exact known items:
	// 1x WPN_HuntingSpear (2.1) + 1x WPN_Machete (1.7) + 1x WPN_ImprovisedSpear (1.6) + 1x WPN_Hatchet (1.45) +
	// 1x WPN_RecurveBow (1.3) + 6x MAT_HardwoodBranch (4.8) + 2x CONS_WaterPurified (1.8) + 2x CONS_WaterUntreated
	// (1.8)
	// + 3x CONS_RationPack (1.65) + 2x TRAP_Snare (1.4) + 16x AMMO_SlingStone (1.92) + 8x MAT_Cordage (1.2) +
	// 8x MAT_FlintShard (0.96) + 8x MAT_ClothScrap (0.8) = 24.48 kg (> 22.5 kg = 81.6%)
	const TPair<FName, int32> HeavyLoadout[] = {
	    {FName(TEXT("WPN_HuntingSpear")), 1},    {FName(TEXT("WPN_Machete")), 1},
	    {FName(TEXT("WPN_ImprovisedSpear")), 1}, {FName(TEXT("WPN_Hatchet")), 1},
	    {FName(TEXT("WPN_RecurveBow")), 1},      {FName(TEXT("MAT_HardwoodBranch")), 6},
	    {FName(TEXT("CONS_WaterPurified")), 2},  {FName(TEXT("CONS_WaterUntreated")), 2},
	    {FName(TEXT("CONS_RationPack")), 3},     {FName(TEXT("TRAP_Snare")), 2},
	    {FName(TEXT("AMMO_SlingStone")), 16},    {FName(TEXT("MAT_Cordage")), 8},
	    {FName(TEXT("MAT_FlintShard")), 8},      {FName(TEXT("MAT_ClothScrap")), 8},
	};
	for (const TPair<FName, int32>& Pair : HeavyLoadout)
	{
		Inv->AddItem(Pair.Key, Pair.Value, AddedQty, /*bAutoAssignQuickSlot=*/true, /*bAutoEquipIfUnarmed=*/false,
		             /*bIgnoreWeightLimit=*/false);
	}

	TestTrue(TEXT("Heavy loadout exceeds 75% weight (>22.5 kg)"), Inv->GetCurrentWeightKg() > 22.5f);
	TestTrue(TEXT("Heavy loadout below 100% weight (<30.0 kg)"), Inv->GetCurrentWeightKg() < 30.0f);
	TestTrue(TEXT("IsEncumbered() == true at >75%"), Inv->IsEncumbered());
	TestFalse(TEXT("IsOverloaded() == false below 100%"), Inv->IsOverloaded());
	TestEqual(TEXT("AttributeSet::Encumbrance synced to InventoryComponent"), Attrs->GetEncumbrance(),
	          Inv->GetCurrentWeightKg(), 0.05f);

	Harness.TickWorld(1.2f);
	const float ExpectedEncumberedJog = ATributeCharacter::JogSpeedCmPerSec * 0.85f;
	TestEqual(TEXT(">75% Encumbrance enforces -15% Jog speed (365.5 cm/s)"), MoveComp->MaxWalkSpeed,
	          ExpectedEncumberedJog, 3.0f);

	// 3. Push weight to 100% (30.0 kg) -> -35% speed penalty & Sprint disabled
	Tribute->SetEncumbranceKg(30.0f);
	TestEqual(TEXT("EncumbranceRatio == 1.0 at 30 kg"), Tribute->GetEncumbranceRatio(), 1.0f, 0.001f);
	Tribute->HandleSprintStarted();
	Harness.TickWorld(1.2f);
	TestFalse(TEXT("Sprint disabled at 100% encumbrance"), Tribute->IsSprinting());
	const float ExpectedOverloadedJog = ATributeCharacter::JogSpeedCmPerSec * 0.65f;
	TestEqual(TEXT("100% Encumbrance enforces -35% Jog speed (279.5 cm/s)"), MoveComp->MaxWalkSpeed,
	          ExpectedOverloadedJog, 3.0f);
	Tribute->HandleSprintCompleted();

	// 4. Add GEAR_TacticalPack (+8 kg capacity -> 38.0 kg MaxEncumbrance)
	TestTrue(TEXT("Add GEAR_TacticalPack"),
	         Inv->AddItem(FName(TEXT("GEAR_TacticalPack")), 1, AddedQty, false, false, true));
	TestEqual(TEXT("GEAR_TacticalPack raises MaxWeightKg to 38.0 kg"), Inv->GetMaxWeightKg(), 38.0f, 0.01f);
	TestEqual(TEXT("AttributeSet::MaxEncumbrance synced to 38.0 kg"), Attrs->GetMaxEncumbrance(), 38.0f, 0.01f);
	TestFalse(TEXT("Encumbrance drops below 75% with Tactical Pack"), Inv->IsEncumbered());

	// 5. Verify UGA_ConsumeItem (Bandage clears 100% BleedRate & restores +22 HP; Antidote clears Toxicity)
	ASC->DebugSetVitalByName(FName(TEXT("Health")), 50.0f);
	ASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 5.0f);
	TestTrue(TEXT("State.Bleeding active before bandage"), ASC->HasMatchingGameplayTag(CornucopiaTags::State_Bleeding));
	TestTrue(TEXT("Add MED_Bandage"), Inv->AddItem(FName(TEXT("MED_Bandage")), 1, AddedQty, true, false, true));
	TestTrue(TEXT("RequestConsumeItem(MED_Bandage) activated"),
	         Tribute->RequestConsumeItem(FName(TEXT("MED_Bandage"))));
	TestTrue(TEXT("State.Consuming active while bandaging"),
	         ASC->HasMatchingGameplayTag(CornucopiaTags::State_Consuming));
	Harness.TickWorld(1.30f, 0.02f);
	TestEqual(TEXT("Bandage consumed from inventory"), Inv->GetItemCount(FName(TEXT("MED_Bandage"))), 0);
	TestEqual(TEXT("Bandage cleared 100% BleedRate"), Attrs->GetBleedRate(), 0.0f, 0.01f);
	TestFalse(TEXT("State.Bleeding cleared after bandage"),
	          ASC->HasMatchingGameplayTag(CornucopiaTags::State_Bleeding));
	TestTrue(TEXT("Bandage restored HP (+22 minus brief tick bleed)"), Attrs->GetHealth() >= 65.0f);

	ASC->DebugSetVitalByName(FName(TEXT("Toxicity")), 60.0f);
	TestTrue(TEXT("State.Intoxicated active before antidote"),
	         ASC->HasMatchingGameplayTag(CornucopiaTags::State_Intoxicated));
	TestTrue(TEXT("Add MED_AntidoteVial"),
	         Inv->AddItem(FName(TEXT("MED_AntidoteVial")), 1, AddedQty, true, false, true));
	TestTrue(TEXT("RequestConsumeItem(MED_AntidoteVial) activated"),
	         Tribute->RequestConsumeItem(FName(TEXT("MED_AntidoteVial"))));
	Harness.TickWorld(0.90f, 0.02f);
	TestEqual(TEXT("Antidote cleared Toxicity to 0"), Attrs->GetToxicity(), 0.0f, 0.01f);
	TestFalse(TEXT("State.Intoxicated cleared after antidote"),
	          ASC->HasMatchingGameplayTag(CornucopiaTags::State_Intoxicated));

	return true;
}

// ============================================================================
// 6. Non-Pausing Field Crafting (All 6 Recipes, Token Scale & Cancellation Rules)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM2CraftingTest, "Cornucopia.M2.FieldCraftingRecipesAndCancellation",
                                 CornucopiaM2TestFlags)

bool FCornucopiaM2CraftingTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM2TestWorld Harness;
	ATributeCharacter* Tribute = Harness.SpawnTribute(FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, false);
	TestNotNull(TEXT("Tribute spawned"), Tribute);
	if (!Tribute)
	{
		return false;
	}

	UInventoryComponent* Inv = Tribute->GetInventoryComponent();
	UCraftingComponent* CraftComp = Tribute->GetCraftingComponent();
	UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent();
	TestNotNull(TEXT("CraftingComponent present"), CraftComp);
	if (!Inv || !CraftComp || !ASC)
	{
		return false;
	}

	const TArray<FNamedCraftRecipeEntry>& AllRecipes = CraftComp->GetAvailableRecipes();
	TestEqual(TEXT("All 6 DT_CraftRecipes loaded"), AllRecipes.Num(), 6);

	// 1. Verify TOK_WovenCord (-14% CraftDurationScale = 0.86) scales effective duration
	TestEqual(TEXT("Baseline RCP_Bandage duration == 2.50 s"),
	          CraftComp->GetEffectiveCraftDuration(FName(TEXT("RCP_Bandage"))), 2.50f, 0.01f);
	TestTrue(TEXT("Equip TOK_WovenCord"), Tribute->EquipTributeToken(FName(TEXT("TOK_WovenCord"))));
	TestEqual(TEXT("TOK_WovenCord scales RCP_Bandage duration to 2.15 s (-14%)"),
	          CraftComp->GetEffectiveCraftDuration(FName(TEXT("RCP_Bandage"))), 2.15f, 0.02f);
	Tribute->GetTokenComponent()->RemoveEquippedToken();

	// 2. Verify fire-source requirement on RCP_BoiledWater
	int32 AddedQty = 0;
	Inv->AddItem(FName(TEXT("CONS_WaterUntreated")), 1, AddedQty, false, false, true);
	Inv->AddItem(FName(TEXT("MAT_HardwoodBranch")), 1, AddedQty, false, false, true);
	FString BlockedReason;
	TestFalse(TEXT("RCP_BoiledWater blocked without fire proximity or flint"),
	          CraftComp->CanCraftRecipe(FName(TEXT("RCP_BoiledWater")), BlockedReason));
	ASC->SetThermalModifiers(0.0f, 5.0f);
	TestTrue(TEXT("RCP_BoiledWater allowed near fire source"),
	         CraftComp->CanCraftRecipe(FName(TEXT("RCP_BoiledWater")), BlockedReason));
	Inv->RemoveItem(FName(TEXT("CONS_WaterUntreated")), 1);
	Inv->RemoveItem(FName(TEXT("MAT_HardwoodBranch")), 1);

	// 3. Craft ALL 6 recipes live in real time without pausing the world
	for (const FNamedCraftRecipeEntry& Recipe : AllRecipes)
	{
		if (!Recipe.Row.Ingredient1Id.IsNone() && Recipe.Row.Ingredient1Count > 0)
		{
			Inv->AddItem(Recipe.Row.Ingredient1Id, Recipe.Row.Ingredient1Count, AddedQty, false, false, true);
		}
		if (!Recipe.Row.Ingredient2Id.IsNone() && Recipe.Row.Ingredient2Count > 0)
		{
			Inv->AddItem(Recipe.Row.Ingredient2Id, Recipe.Row.Ingredient2Count, AddedQty, false, false, true);
		}

		const int32 OutputBefore = Inv->GetItemCount(Recipe.Row.OutputItemId);
		const bool bStarted = CraftComp->StartCraftingRecipe(Recipe.RecipeId);
		TestTrue(FString::Printf(TEXT("StartCraftingRecipe('%s') succeeded"), *Recipe.RecipeId.ToString()), bStarted);
		TestTrue(FString::Printf(TEXT("IsCrafting() active for %s"), *Recipe.RecipeId.ToString()),
		         CraftComp->IsCrafting());
		TestTrue(FString::Printf(TEXT("State.Crafting tag granted for %s"), *Recipe.RecipeId.ToString()),
		         ASC->HasMatchingGameplayTag(CornucopiaTags::State_Crafting));
		TestFalse(TEXT("Field crafting never pauses UWorld"), Harness.World->IsPaused());

		const float Duration = CraftComp->GetEffectiveCraftDuration(Recipe.RecipeId);
		Harness.TickWorld(Duration + 0.15f, 0.025f);

		TestFalse(FString::Printf(TEXT("%s completed cleanly"), *Recipe.RecipeId.ToString()), CraftComp->IsCrafting());
		TestFalse(FString::Printf(TEXT("State.Crafting cleared after %s"), *Recipe.RecipeId.ToString()),
		          ASC->HasMatchingGameplayTag(CornucopiaTags::State_Crafting));
		TestEqual(FString::Printf(TEXT("%s produced exact OutputQuantity (%d)"), *Recipe.RecipeId.ToString(),
		                          Recipe.Row.OutputQuantity),
		          Inv->GetItemCount(Recipe.Row.OutputItemId), OutputBefore + Recipe.Row.OutputQuantity);

		// Clean output so inventory never hits MaxStack across repeated checks
		Inv->RemoveItem(Recipe.Row.OutputItemId, Recipe.Row.OutputQuantity);
	}

	// 4. Verify Cancellation Rules (damage & dodge) preserve ingredients without consuming them
	Inv->AddItem(FName(TEXT("MAT_ClothScrap")), 2, AddedQty, false, false, true);
	Inv->AddItem(FName(TEXT("MAT_MedicinalHerb")), 1, AddedQty, false, false, true);
	const int32 BandagesBeforeCancel = Inv->GetItemCount(FName(TEXT("MED_Bandage")));

	// 4a. Cancel on incoming damage
	TestTrue(TEXT("Start RCP_Bandage for damage-cancel test"),
	         CraftComp->StartCraftingRecipe(FName(TEXT("RCP_Bandage"))));
	Harness.TickWorld(0.40f, 0.02f);
	TestTrue(TEXT("Craft in progress before damage"), CraftComp->IsCrafting());
	ASC->ApplyDamageViaGAS(5.0f, CornucopiaTags::Damage_Melee_Light, Tribute, Tribute);
	Harness.TickWorld(0.05f, 0.025f);
	TestFalse(TEXT("Craft cancelled cleanly on incoming damage"), CraftComp->IsCrafting());
	TestFalse(TEXT("State.Crafting cleared on cancel"), ASC->HasMatchingGameplayTag(CornucopiaTags::State_Crafting));
	TestEqual(TEXT("Damage cancel preserved MAT_ClothScrap x2"), Inv->GetItemCount(FName(TEXT("MAT_ClothScrap"))), 2);
	TestEqual(TEXT("Damage cancel preserved MAT_MedicinalHerb x1"), Inv->GetItemCount(FName(TEXT("MAT_MedicinalHerb"))),
	          1);
	TestEqual(TEXT("Damage cancel produced 0 Bandages"), Inv->GetItemCount(FName(TEXT("MED_Bandage"))),
	          BandagesBeforeCancel);

	// 4b. Cancel on Dodge
	ASC->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);
	TestTrue(TEXT("Start RCP_Bandage for dodge-cancel test"),
	         CraftComp->StartCraftingRecipe(FName(TEXT("RCP_Bandage"))));
	Harness.TickWorld(0.30f, 0.02f);
	TestTrue(TEXT("Dodge activates during craft"), Tribute->RequestDodge());
	Harness.TickWorld(0.05f, 0.025f);
	TestFalse(TEXT("Craft cancelled cleanly on Dodge"), CraftComp->IsCrafting());
	TestEqual(TEXT("Dodge cancel preserved MAT_ClothScrap x2"), Inv->GetItemCount(FName(TEXT("MAT_ClothScrap"))), 2);
	TestEqual(TEXT("Dodge cancel preserved MAT_MedicinalHerb x1"), Inv->GetItemCount(FName(TEXT("MAT_MedicinalHerb"))),
	          1);

	return true;
}

// ============================================================================
// 8. Full Arsenal: 5 new melee weapons + Slingshot + Blowgun/Poison Dart toxicity (GAS combat)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaArsenalMeleeTest, "Cornucopia.Arsenal.NewMeleeWeaponsEquipAndHit",
                                 CornucopiaM2TestFlags)

bool FCornucopiaArsenalMeleeTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM2TestWorld Harness;
	ATributeCharacter* Attacker = Harness.SpawnTribute(FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, false);
	ATributeCharacter* Dummy = Harness.SpawnTribute(FVector(135.0f, 0.0f, 96.0f), FRotator(0.0f, 180.0f, 0.0f), true);
	TestNotNull(TEXT("Attacker spawned"), Attacker);
	TestNotNull(TEXT("Dummy spawned"), Dummy);
	if (!Attacker || !Dummy)
	{
		return false;
	}
	UTributeAbilitySystemComponent* AttackerASC = Attacker->GetTributeAbilitySystemComponent();
	UTributeAbilitySystemComponent* DummyASC = Dummy->GetTributeAbilitySystemComponent();
	UTributeAttributeSet* DummyAttrs = Dummy->GetTributeAttributeSet();
	DummyAttrs->SetMaxHealth(250.0f);

	struct FMeleeCheck
	{
		const TCHAR* ItemId;
		ECornucopiaWeaponArchetype Archetype;
		float DummyX;
	};
	const FMeleeCheck Checks[] = {
	    {TEXT("WPN_ArenaSword"), ECornucopiaWeaponArchetype::Hatchet, 135.0f},
	    {TEXT("WPN_Sickle"), ECornucopiaWeaponArchetype::CombatKnife, 135.0f},
	    {TEXT("WPN_BattleAxe"), ECornucopiaWeaponArchetype::Hatchet, 135.0f},
	    {TEXT("WPN_SpikedMace"), ECornucopiaWeaponArchetype::Hatchet, 135.0f},
	    {TEXT("WPN_Trident"), ECornucopiaWeaponArchetype::Spear, 200.0f},
	};

	for (const FMeleeCheck& Check : Checks)
	{
		const FName Id(Check.ItemId);
		TestTrue(FString::Printf(TEXT("Equip %s"), Check.ItemId), Attacker->EquipWeaponById(Id, false));
		TestEqual(FString::Printf(TEXT("%s equipped id"), Check.ItemId), Attacker->GetEquippedWeaponId(), Id);
		TestEqual(FString::Printf(TEXT("%s archetype"), Check.ItemId), Attacker->GetEquippedWeaponArchetype(),
		          Check.Archetype);
		TestTrue(FString::Printf(TEXT("%s is in inventory/hotbar"), Check.ItemId),
		         Attacker->GetInventoryComponent() && Attacker->GetInventoryComponent()->HasItem(Id, 1));

		Dummy->SetActorLocation(FVector(Check.DummyX, 0.0f, 96.0f));
		DummyASC->DebugSetVitalByName(FName(TEXT("Health")), 250.0f);
		DummyASC->DebugSetVitalByName(FName(TEXT("Poise")), 100.0f);
		DummyASC->DebugSetVitalByName(FName(TEXT("BleedRate")), 0.0f);
		AttackerASC->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);
		Harness.TickWorld(1.0f);

		const float HpBefore = DummyAttrs->GetHealth();
		TestTrue(FString::Printf(TEXT("%s light attack activated"), Check.ItemId), Attacker->RequestMeleeAttack(false));
		Harness.TickWorld(0.9f, 0.015f);
		TestTrue(FString::Printf(TEXT("%s dealt HP damage"), Check.ItemId), DummyAttrs->GetHealth() < HpBefore);
		if (Attacker->GetEquippedWeaponRow().BleedApplyRate >= 2.0f)
		{
			TestTrue(FString::Printf(TEXT("%s applied bleed"), Check.ItemId), DummyAttrs->GetBleedRate() > 0.0f);
		}
		Harness.TickWorld(1.0f);
	}

	// Data-driven balance identity checks
	FName CanonId;
	FItemDataRow Sickle, Knife, Mace, Axe, Sword, Machete, Trident, Spear;
	UInventoryComponent::ResolveItemRow(FName(TEXT("WPN_Sickle")), CanonId, Sickle);
	UInventoryComponent::ResolveItemRow(FName(TEXT("WPN_CombatKnife")), CanonId, Knife);
	UInventoryComponent::ResolveItemRow(FName(TEXT("WPN_SpikedMace")), CanonId, Mace);
	UInventoryComponent::ResolveItemRow(FName(TEXT("WPN_BattleAxe")), CanonId, Axe);
	UInventoryComponent::ResolveItemRow(FName(TEXT("WPN_ArenaSword")), CanonId, Sword);
	UInventoryComponent::ResolveItemRow(FName(TEXT("WPN_Machete")), CanonId, Machete);
	UInventoryComponent::ResolveItemRow(FName(TEXT("WPN_Trident")), CanonId, Trident);
	UInventoryComponent::ResolveItemRow(FName(TEXT("WPN_HuntingSpear")), CanonId, Spear);
	TestTrue(TEXT("Sickle has higher bleed than Combat Knife"), Sickle.BleedApplyRate > Knife.BleedApplyRate);
	TestTrue(TEXT("Sickle swings faster (lower stamina) than Machete"), Sickle.StaminaCost < Machete.StaminaCost);
	TestTrue(TEXT("Spiked Mace has the highest poise damage"),
	         Mace.PoiseDamage > Axe.PoiseDamage && Mace.PoiseDamage > Sword.PoiseDamage);
	TestTrue(TEXT("Spiked Mace has minimal bleed"), Mace.BleedApplyRate < 1.0f);
	TestTrue(TEXT("Battle Axe has the highest melee damage"), Axe.BaseDamage > Machete.BaseDamage);
	TestTrue(TEXT("Trident has long reach, bleed and poise above the Hunting Spear"),
	         Trident.RangeMeters > Spear.RangeMeters && Trident.BleedApplyRate > Spear.BleedApplyRate &&
	             Trident.PoiseDamage > Spear.PoiseDamage);
	TestTrue(TEXT("Trident is throwable and recoverable"), Trident.bThrowable && Trident.bRecoverable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaArsenalRangedTest, "Cornucopia.Arsenal.SlingshotBlowgunAndToxicity",
                                 CornucopiaM2TestFlags)

bool FCornucopiaArsenalRangedTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM2TestWorld Harness;
	ATributeCharacter* Shooter = Harness.SpawnTribute(FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, false);
	ATributeCharacter* Dummy = Harness.SpawnTribute(FVector(800.0f, 0.0f, 96.0f), FRotator(0.0f, 180.0f, 0.0f), true);
	TestNotNull(TEXT("Shooter spawned"), Shooter);
	TestNotNull(TEXT("Dummy spawned"), Dummy);
	if (!Shooter || !Dummy)
	{
		return false;
	}
	UTributeAttributeSet* DummyAttrs = Dummy->GetTributeAttributeSet();
	UTributeAbilitySystemComponent* ShooterASC = Shooter->GetTributeAbilitySystemComponent();

	// ---- Profiles: Slingshot faster than Leather Sling; Blowgun silent, flat, fast
	const UGA_RangedBow::FRangedWeaponProfile Sling = UGA_RangedBow::ResolveRangedProfile(
	    FName(TEXT("WPN_ImprovisedSling")), ECornucopiaWeaponArchetype::ImprovisedSling);
	const UGA_RangedBow::FRangedWeaponProfile Slingshot =
	    UGA_RangedBow::ResolveRangedProfile(FName(TEXT("WPN_Slingshot")), ECornucopiaWeaponArchetype::ImprovisedSling);
	const UGA_RangedBow::FRangedWeaponProfile Blowgun =
	    UGA_RangedBow::ResolveRangedProfile(FName(TEXT("WPN_Blowgun")), ECornucopiaWeaponArchetype::ImprovisedSling);
	const UGA_RangedBow::FRangedWeaponProfile Bow =
	    UGA_RangedBow::ResolveRangedProfile(FName(TEXT("WPN_RecurveBow")), ECornucopiaWeaponArchetype::RecurveBow);
	TestTrue(TEXT("Slingshot launches faster than Leather Sling"),
	         Slingshot.FullSpeedCmPerSec > Sling.FullSpeedCmPerSec);
	TestTrue(TEXT("Slingshot charges faster than Leather Sling"), Slingshot.FullDrawSeconds < Sling.FullDrawSeconds);
	TestTrue(TEXT("Blowgun dart is faster and flatter than arrows"),
	         Blowgun.FullSpeedCmPerSec > Bow.FullSpeedCmPerSec * 0.85f && Blowgun.GravityScale < 0.25f);
	TestTrue(TEXT("Blowgun hearing noise is a fraction of bow noise"),
	         Blowgun.NoiseRadiusCm < Bow.NoiseRadiusCm * 0.15f && Blowgun.NoiseLoudness < 0.3f);

	// ---- Slingshot equips, grants stones, fires
	TestTrue(TEXT("Equip WPN_Slingshot"), Shooter->EquipWeaponById(FName(TEXT("WPN_Slingshot")), true));
	TestEqual(TEXT("Slingshot uses AMMO_SlingStone"), Shooter->GetRequiredAmmoId(), FName(TEXT("AMMO_SlingStone")));
	const int32 Stones = Shooter->GetAmmoCount(FName(TEXT("AMMO_SlingStone")));
	TestTrue(TEXT("Slingshot starter stones granted"), Stones > 0);
	Shooter->HandlePrimaryAttackPressed();
	Harness.TickWorld(0.7f, 0.02f);
	Shooter->HandlePrimaryAttackReleased();
	TestEqual(TEXT("Slingshot consumed one stone"), Shooter->GetAmmoCount(FName(TEXT("AMMO_SlingStone"))), Stones - 1);
	TestTrue(TEXT("Slingshot spawned a projectile"), CountActiveProjectiles(Harness.World) >= 1);
	Harness.TickWorld(1.0f, 0.02f);
	for (TActorIterator<ACornucopiaProjectile> It(Harness.World); It; ++It)
	{
		It->Destroy();
	}

	// ---- Blowgun + poison dart
	ShooterASC->DebugSetVitalByName(FName(TEXT("Stamina")), 100.0f);
	TestTrue(TEXT("Equip WPN_Blowgun"), Shooter->EquipWeaponById(FName(TEXT("WPN_Blowgun")), true));
	TestEqual(TEXT("Blowgun uses AMMO_PoisonDart"), Shooter->GetRequiredAmmoId(), FName(TEXT("AMMO_PoisonDart")));
	const int32 Darts = Shooter->GetAmmoCount(FName(TEXT("AMMO_PoisonDart")));
	TestTrue(TEXT("Blowgun starter darts granted"), Darts > 0);

	DummyAttrs->SetToxicity(0.0f);
	const float HpBefore = DummyAttrs->GetHealth();
	Shooter->HandlePrimaryAttackPressed();
	Harness.TickWorld(0.6f, 0.02f);
	Shooter->HandlePrimaryAttackReleased();
	TestEqual(TEXT("Blowgun consumed one dart"), Shooter->GetAmmoCount(FName(TEXT("AMMO_PoisonDart"))), Darts - 1);

	ACornucopiaProjectile* Dart = FindFirstProjectile(Harness.World);
	TestNotNull(TEXT("Blowgun spawned a dart projectile"), Dart);
	if (Dart)
	{
		TestEqual(TEXT("Dart source item id"), Dart->GetSourceItemId(), FName(TEXT("AMMO_PoisonDart")));
		TestTrue(TEXT("Dart carries Toxicity payload"), Dart->GetToxicityApply() > 0.0f);
	}
	Harness.TickWorld(0.6f, 0.01f);
	const float DartHpLoss = HpBefore - DummyAttrs->GetHealth();
	TestTrue(TEXT("Dart direct HP hit is low (<= 12)"), DartHpLoss > 0.0f && DartHpLoss <= 12.0f);
	TestTrue(TEXT("Dart hit applied GAS Toxicity buildup"), DummyAttrs->GetToxicity() > 0.0f);

	// ---- Antidote counterplay
	FName CanonId;
	FItemDataRow Antidote, DartRow;
	UInventoryComponent::ResolveItemRow(FName(TEXT("MED_AntidoteVial")), CanonId, Antidote);
	UInventoryComponent::ResolveItemRow(FName(TEXT("AMMO_PoisonDart")), CanonId, DartRow);
	TestTrue(TEXT("Antidote cures more toxicity than a single dart delivers"),
	         -Antidote.ToxicityDelta > DartRow.ToxicityDelta);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

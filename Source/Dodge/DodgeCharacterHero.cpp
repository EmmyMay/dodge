// Character select (25 Dec 2026): what each hero does (see DodgeHero.h for the roster and Docs/Scoring.md, "Heroes").
//
// James is the character the game was built around, so he needs nothing here but his flow (in the score) and his kicks.
// Kaede's iaido and Tsuki's rewind step live here, with the parts every hero shares: her mesh (James's, tinted, while
// hers is not imported), the new acrobatic clips and what is measured from them, and Kaede's katana and saya.

#include "DodgeCharacter.h"

#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "DodgePlayerController.h"
#include "DodgePlayerOutfit.h"
#include "DodgeProjectile.h"
#include "DodgeRetargetAnimInstance.h"
#include "DodgeShadowClone.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Retargeter/IKRetargeter.h"

namespace
{
	const FName HeroMoveSlot(TEXT("DefaultSlot"));
	/** James's run (cm/s); each hero's is this times her RunScale. */
	constexpr float JamesRunSpeed = 750.f;
	/** The steel of Kaede's cut, and Tsuki's foxfire. */
	const FLinearColor Steel(0.8f, 0.88f, 1.f);
	const FLinearColor Foxfire(0.36f, 0.68f, 1.f);

	// ---- What is measured from the new clips (they are whole Mixamo takes, baked in place) ----
	struct FClipMeasure
	{
		bool bValid = false;
		/** Off the floor and back: the lowest foot rises 20 cm over the clip's floor, and comes back within 10. */
		bool bFlight = false;
		float TakeOff = 0.f;
		float TouchDown = 0.f;
		/** The kick: the highest foot 45 cm or more over the floor (padded a little either side). */
		bool bKick = false;
		float KickStart = 0.f;
		float KickEnd = 0.f;
		/** Low: the hips under 62% of their standing height (the slide of a sprint and slide). */
		bool bLow = false;
		float LowStart = 0.f;
		float LowEnd = 0.f;
		/** The swing: the right hand moving at 35% of its fastest or more, around its fastest. */
		bool bSwing = false;
		float SwingStart = 0.f;
		float SwingEnd = 0.f;
		/** The hand nearest the left hip (the hilt, for the draw), in the clip's first 60%. */
		float Hilt = -1.f;
		float Length = 0.f;
	};

	FTransform ClipBoneInComponent(const UAnimSequence* Sequence, const FReferenceSkeleton& Skeleton, int32 Bone, double Time)
	{
		FTransform Result = FTransform::Identity;
		const FAnimExtractContext Context(Time);
		for (int32 Index = Bone; Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
		{
			FTransform Local;
			Sequence->GetBoneTransform(Local, FSkeletonPoseBoneIndex(Index), Context, false);
			Result = Result * Local;
		}
		return Result;
	}

	/** The run of samples around Peak where Test holds: its first and last index. */
	template <typename TTest>
	void SpanAround(int32 Peak, int32 Count, TTest Test, int32& OutFirst, int32& OutLast)
	{
		OutFirst = Peak;
		OutLast = Peak;
		while (OutFirst > 0 && Test(OutFirst - 1))
		{
			--OutFirst;
		}
		while (OutLast < Count - 1 && Test(OutLast + 1))
		{
			++OutLast;
		}
	}

	const FClipMeasure& MeasureClip(const UAnimSequenceBase* Clip)
	{
		static TMap<FString, FClipMeasure> Cache;
		static const FClipMeasure None;
		const UAnimSequence* Sequence = Cast<UAnimSequence>(Clip);
		if (!Sequence || !Sequence->GetSkeleton())
		{
			return None;
		}
		const FString Key = Sequence->GetPathName();
		if (const FClipMeasure* Found = Cache.Find(Key))
		{
			return *Found;
		}
		FClipMeasure& Out = Cache.Add(Key);
		const FReferenceSkeleton& Skeleton = Sequence->GetSkeleton()->GetReferenceSkeleton();
		const int32 FootL = Skeleton.FindBoneIndex(TEXT("foot_l"));
		const int32 FootR = Skeleton.FindBoneIndex(TEXT("foot_r"));
		const int32 Pelvis = Skeleton.FindBoneIndex(TEXT("pelvis"));
		const int32 HandR = Skeleton.FindBoneIndex(TEXT("hand_r"));
		const int32 ThighL = Skeleton.FindBoneIndex(TEXT("thigh_l"));
		const float Length = Sequence->GetPlayLength();
		if (FootL == INDEX_NONE || FootR == INDEX_NONE || Pelvis == INDEX_NONE || HandR == INDEX_NONE || ThighL == INDEX_NONE || Length <= 0.f)
		{
			return Out;
		}
		constexpr float Step = 1.f / 60.f;
		const int32 Count = FMath::Max(2, FMath::FloorToInt(Length / Step) + 1);
		TArray<float> Low, High, Hips, HandSpeed, HiltGap;
		Low.SetNum(Count);
		High.SetNum(Count);
		Hips.SetNum(Count);
		HandSpeed.SetNum(Count);
		HiltGap.SetNum(Count);
		FVector LastHand = FVector::ZeroVector;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Time = FMath::Min(Index * Step, Length);
			const float L = ClipBoneInComponent(Sequence, Skeleton, FootL, Time).GetLocation().Z;
			const float R = ClipBoneInComponent(Sequence, Skeleton, FootR, Time).GetLocation().Z;
			Low[Index] = FMath::Min(L, R);
			High[Index] = FMath::Max(L, R);
			Hips[Index] = ClipBoneInComponent(Sequence, Skeleton, Pelvis, Time).GetLocation().Z;
			const FVector Hand = ClipBoneInComponent(Sequence, Skeleton, HandR, Time).GetLocation();
			HandSpeed[Index] = Index == 0 ? 0.f : FVector::Dist(Hand, LastHand) / Step;
			LastHand = Hand;
			HiltGap[Index] = FVector::Dist(Hand, ClipBoneInComponent(Sequence, Skeleton, ThighL, Time).GetLocation());
		}
		HandSpeed[0] = Count > 1 ? HandSpeed[1] : 0.f;
		auto At = [Step, Length](int32 Index) { return FMath::Min(Index * Step, Length); };
		Out.bValid = true;
		Out.Length = Length;

		float Floor = Low[0];
		float Standing = Hips[0];
		int32 HighestFoot = 0, LowestHips = 0, FastestHand = 0;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Floor = FMath::Min(Floor, Low[Index]);
			Standing = FMath::Max(Standing, Hips[Index]);
			HighestFoot = High[Index] > High[HighestFoot] ? Index : HighestFoot;
			LowestHips = Hips[Index] < Hips[LowestHips] ? Index : LowestHips;
			FastestHand = HandSpeed[Index] > HandSpeed[FastestHand] ? Index : FastestHand;
		}
		// The flight: the first time both feet leave the floor, to the first time one is back on it.
		for (int32 Index = 0; Index < Count && !Out.bFlight; ++Index)
		{
			if (Low[Index] > Floor + 20.f)
			{
				for (int32 Down = Index + 1; Down < Count; ++Down)
				{
					if (Low[Down] < Floor + 10.f)
					{
						if (At(Down) - At(Index) >= 0.15f)
						{
							Out.bFlight = true;
							Out.TakeOff = At(Index);
							Out.TouchDown = At(Down);
						}
						break;
					}
				}
			}
		}
		int32 First = 0, Last = 0;
		if (High[HighestFoot] > Floor + 45.f)
		{
			SpanAround(HighestFoot, Count, [&](int32 I) { return High[I] > Floor + 45.f; }, First, Last);
			Out.bKick = true;
			Out.KickStart = FMath::Max(0.f, At(First) - 0.2f);
			Out.KickEnd = FMath::Min(Length, At(Last) + 0.25f);
		}
		if (Hips[LowestHips] < Standing * 0.62f)
		{
			SpanAround(LowestHips, Count, [&](int32 I) { return Hips[I] < Standing * 0.62f; }, First, Last);
			Out.bLow = true;
			Out.LowStart = FMath::Max(0.f, At(First) - 0.15f);
			Out.LowEnd = FMath::Min(Length, At(Last) + 0.2f);
		}
		if (HandSpeed[FastestHand] > 50.f)
		{
			const float Fast = HandSpeed[FastestHand] * 0.35f;
			SpanAround(FastestHand, Count, [&](int32 I) { return HandSpeed[I] > Fast; }, First, Last);
			Out.bSwing = true;
			Out.SwingStart = At(First);
			Out.SwingEnd = At(Last);
		}
		int32 Nearest = 0;
		for (int32 Index = 0; Index < FMath::Max(1, FMath::FloorToInt(Count * 0.6f)); ++Index)
		{
			Nearest = HiltGap[Index] < HiltGap[Nearest] ? Index : Nearest;
		}
		Out.Hilt = At(Nearest);
		UE_LOG(LogTemp, Display, TEXT("Dodge clip measure: %s %.2fs: flight %s %.2f-%.2f, kick %s %.2f-%.2f, low %s %.2f-%.2f, swing %s %.2f-%.2f, hilt %.2f"),
			*Sequence->GetName(), Length, Out.bFlight ? TEXT("yes") : TEXT("no"), Out.TakeOff, Out.TouchDown,
			Out.bKick ? TEXT("yes") : TEXT("no"), Out.KickStart, Out.KickEnd, Out.bLow ? TEXT("yes") : TEXT("no"), Out.LowStart, Out.LowEnd,
			Out.bSwing ? TEXT("yes") : TEXT("no"), Out.SwingStart, Out.SwingEnd, Out.Hilt);
		return Out;
	}
}

// ---- Clips -----------------------------------------------------------------------------------

void ADodgeCharacter::LoadHeroClips()
{
	auto Load = [](const TCHAR* Name) -> UAnimSequenceBase*
	{
		return LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Dodge/Animations/%s.%s"), Name, Name), nullptr,
			LOAD_NoWarn | LOAD_Quiet);
	};
	CorkscrewEvadeAnimation = Load(TEXT("A_Dodge_CorkscrewEvade"));
	RunFlipAnimation = Load(TEXT("A_Dodge_RunFlip"));
	FrontFlipKickAnimation = Load(TEXT("A_Dodge_FrontFlipKick"));
	StandBackflipAnimation = Load(TEXT("A_Dodge_StandBackflip"));
	BackslideAnimation = Load(TEXT("A_Dodge_Backslide"));
	KickAnimations.Reset();
	for (const TCHAR* Name : { TEXT("A_Dodge_Martelo"), TEXT("A_Dodge_Chapa"), TEXT("A_Dodge_Queshada") })
	{
		if (UAnimSequenceBase* Clip = Load(Name))
		{
			KickAnimations.Add(Clip);
		}
	}
	KaedeDrawAnimation = Load(TEXT("A_Kaede_Draw"));
	KaedeSheatheAnimation = Load(TEXT("A_Kaede_Sheathe"));
	KaedeCutOutAnimation = Load(TEXT("A_Kaede_CutOut"));
	KaedeCutInAnimation = Load(TEXT("A_Kaede_CutIn"));
	// An airborne variant with no flight in it would float: it is left out.
	for (TObjectPtr<UAnimSequenceBase>* Air : { &CorkscrewEvadeAnimation, &RunFlipAnimation, &FrontFlipKickAnimation, &StandBackflipAnimation })
	{
		if (*Air && !MeasureClip(*Air).bFlight)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: %s has no flight in it; left out of the moves"), *(*Air)->GetName());
			*Air = nullptr;
		}
	}
	if (BackslideAnimation && !MeasureClip(BackslideAnimation).bLow)
	{
		UE_LOG(LogTemp, Warning, TEXT("Dodge: A_Dodge_Backslide has no low slide in it; left out of the moves"));
		BackslideAnimation = nullptr;
	}
	for (UAnimSequenceBase* Clip : { KaedeDrawAnimation.Get(), KaedeSheatheAnimation.Get(), KaedeCutOutAnimation.Get(), KaedeCutInAnimation.Get() })
	{
		if (Clip)
		{
			MeasureClip(Clip);
		}
	}
	for (const TObjectPtr<UAnimSequenceBase>& Clip : KickAnimations)
	{
		MeasureClip(Clip);
	}
	auto Kind = [](const UAnimSequenceBase* Clip) { return Clip ? TEXT("yes") : TEXT("no"); };
	UE_LOG(LogTemp, Display, TEXT("Dodge acrobatics: corkscrew evade %s, running flip %s, front flip kick %s, standing backflip %s, back slide %s, kicks %d, Kaede's sword %s/%s/%s/%s"),
		Kind(CorkscrewEvadeAnimation), Kind(RunFlipAnimation), Kind(FrontFlipKickAnimation), Kind(StandBackflipAnimation),
		Kind(BackslideAnimation), KickAnimations.Num(), Kind(KaedeDrawAnimation), Kind(KaedeCutOutAnimation), Kind(KaedeSheatheAnimation),
		Kind(KaedeCutInAnimation));
}

bool ADodgeCharacter::GetMeasuredFlight(const UAnimSequenceBase* Clip, float& OutTakeOff, float& OutTouchDown)
{
	const FClipMeasure& Measure = MeasureClip(Clip);
	if (!Measure.bFlight)
	{
		return false;
	}
	OutTakeOff = Measure.TakeOff;
	OutTouchDown = Measure.TouchDown;
	return true;
}

bool ADodgeCharacter::GetMeasuredKick(const UAnimSequenceBase* Clip, float& OutStart, float& OutEnd)
{
	const FClipMeasure& Measure = MeasureClip(Clip);
	OutStart = Measure.KickStart;
	OutEnd = Measure.KickEnd;
	return Measure.bKick && OutEnd > OutStart;
}

bool ADodgeCharacter::GetMeasuredLow(const UAnimSequenceBase* Clip, float& OutStart, float& OutEnd)
{
	const FClipMeasure& Measure = MeasureClip(Clip);
	OutStart = Measure.LowStart;
	OutEnd = Measure.LowEnd;
	return Measure.bLow && OutEnd > OutStart;
}

bool ADodgeCharacter::PickVariant(int32 Slot, UAnimSequenceBase* Clip)
{
	// Kaede flips less: she has none of the new aerials.
	if (!Clip || Hero == EDodgeHero::Kaede)
	{
		return false;
	}
	const uint32 Bit = 1u << Slot;
	VariantToggles ^= Bit;
	return (VariantToggles & Bit) == 0; // Every other time: the usual clip first.
}

bool ADodgeCharacter::UseKaedeFlip()
{
	if (Hero != EDodgeHero::Kaede)
	{
		return true;
	}
	if (KaedeFlipCooldownRemaining > 0.f)
	{
		return false;
	}
	KaedeFlipCooldownRemaining = DodgeHero::KaedeFlipCooldown;
	return true;
}

// ---- The hero ---------------------------------------------------------------------------------

UIKRetargeter* ADodgeCharacter::GetHeroRetargeter() const
{
	return HeroRetargeter;
}

UMaterialInterface* ADodgeCharacter::GetHeroOverlay() const
{
	return bHeroStandIn ? HeroTint.Get() : nullptr;
}

void ADodgeCharacter::ApplyHero(EDodgeHero NewHero)
{
	const FDodgeHeroInfo& Info = DodgeHero::Get(NewHero);
	const FDodgeHeroInfo& James = DodgeHero::Get(EDodgeHero::James);
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Info.MeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UIKRetargeter* Retargeter = Mesh ? LoadObject<UIKRetargeter>(nullptr, Info.RetargeterPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	bool bStandIn = false;
	if (!Mesh || !Retargeter)
	{
		if (NewHero != EDodgeHero::James)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge hero: %s's mesh or retargeter is not imported yet (%s); James's mesh stands in, tinted"),
				Info.Name, Mesh ? Info.RetargeterPath : Info.MeshPath);
		}
		Mesh = LoadObject<USkeletalMesh>(nullptr, James.MeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		Retargeter = LoadObject<UIKRetargeter>(nullptr, James.RetargeterPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		bStandIn = NewHero != EDodgeHero::James;
	}
	const bool bChanged = !bHeroApplied || Hero != NewHero;
	const bool bMeshChanged = Mesh && (Skin->GetSkeletalMeshAsset() != Mesh || (HeroRetargeter && HeroRetargeter != Retargeter));
	Hero = NewHero;
	bHeroApplied = true;
	bHeroStandIn = bStandIn;
	HeroRetargeter = Retargeter;
	if (bMeshChanged)
	{
		// A new anim instance, so its proxy is made again with this mesh's retargeter (GetHeroRetargeter).
		Skin->SetSkeletalMeshAsset(Mesh);
		Skin->SetAnimInstanceClass(nullptr);
		Skin->SetAnimInstanceClass(UDodgeRetargetAnimInstance::StaticClass());
	}

	// The stand-in: James's body with her colour washed over it as a soft rim, so the select screen and the arena can
	// tell the heroes apart before their own meshes come.
	UMaterialInterface* OldTint = HeroTint;
	if (bStandIn && !HeroTint)
	{
		if (UMaterialInterface* Energy = DodgeFX::EnergyMaterial())
		{
			HeroTint = UMaterialInstanceDynamic::Create(Energy, this);
			OldTint = nullptr;
		}
	}
	if (HeroTint)
	{
		HeroTint->SetVectorParameterValue(TEXT("Color"), Info.Color);
		HeroTint->SetScalarParameterValue(TEXT("Glow"), 0.55f);
		HeroTint->SetScalarParameterValue(TEXT("Fade"), 0.7f);
		HeroTint->SetScalarParameterValue(TEXT("RimPower"), 2.2f);
		HeroTint->SetScalarParameterValue(TEXT("Core"), 0.1f);
	}
	UMaterialInterface* Current = Skin->GetOverlayMaterial();
	if (Current == nullptr || (OldTint && Current == OldTint) || (HeroTint && Current == HeroTint))
	{
		Skin->SetOverlayMaterial(bStandIn ? HeroTint.Get() : nullptr);
	}
	if (HeadbandTails)
	{
		HeadbandTails->SetSuppressed(NewHero != EDodgeHero::James);
	}

	// Lives: a fresh round (or practice) starts full; a change mid-round (never offered) could only take some away.
	MaxLives = FMath::Max(1, Info.MaxLives);
	const ADodgeGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	if (!GameMode || GameMode->IsWaitingToStart() || GameMode->IsPractice())
	{
		Lives = MaxLives;
	}
	else
	{
		Lives = FMath::Min(Lives, MaxLives);
	}
	DefaultMaxWalkSpeed = JamesRunSpeed * Info.RunScale;
	if (!IsPerformingMove())
	{
		GetCharacterMovement()->MaxWalkSpeed = DefaultMaxWalkSpeed;
	}
	RewindTrail.Reset();
	RewindCooldownRemaining = 0.f;
	KaedeFlipCooldownRemaining = 0.f;
	UpdateProps();
	if (bChanged)
	{
		UE_LOG(LogTemp, Display, TEXT("Dodge hero: %s, %s (%s mesh), %d lives, run %.0f cm/s"), Info.Name, Info.Title,
			bStandIn ? TEXT("stand-in") : TEXT("own"), MaxLives, DefaultMaxWalkSpeed);
	}
}

void ADodgeCharacter::SetPreviewTurn(bool bOn)
{
	if (bOn == bPreviewTurn)
	{
		return;
	}
	bPreviewTurn = bOn;
	if (bOn)
	{
		PreviewBaseYaw = GetActorRotation().Yaw;
	}
	else
	{
		SetActorRotation(FRotator(0.f, PreviewBaseYaw, 0.f));
	}
}

// ---- Kaede's katana and saya -------------------------------------------------------------------

void ADodgeCharacter::UpdateProps()
{
	const bool bKaede = Hero == EDodgeHero::Kaede;
	if (bKaede && !Saya)
	{
		UStaticMesh* SayaMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Dodge/HeroProps/SM_Saya.SM_Saya"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UStaticMesh* KatanaMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Dodge/HeroProps/SM_Katana.SM_Katana"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!SayaMesh || !KatanaMesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge hero: Kaede's props are not imported yet (/Game/Dodge/HeroProps/SM_Katana, SM_Saya); she draws an unseen blade"));
		}
		auto Make = [this](const TCHAR* Name, UStaticMesh* Mesh)
		{
			UStaticMeshComponent* Prop = NewObject<UStaticMeshComponent>(this, Name);
			Prop->SetStaticMesh(Mesh);
			Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Prop->SetGenerateOverlapEvents(false);
			Prop->SetupAttachment(Skin);
			Prop->RegisterComponent();
			return Prop;
		};
		Saya = Make(TEXT("HeroSaya"), SayaMesh);
		Katana = Make(TEXT("HeroKatana"), KatanaMesh);
	}
	if (!Saya || !Katana)
	{
		return;
	}
	// A socket on her own mesh wins (the assets fork names them); else the mannequin's bones, whose pose hers copies.
	if (Skin->DoesSocketExist(DodgeHero::SayaSocket))
	{
		Saya->AttachToComponent(Skin, FAttachmentTransformRules::SnapToTargetNotIncludingScale, DodgeHero::SayaSocket);
		Saya->SetRelativeTransform(FTransform::Identity);
	}
	else
	{
		Saya->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, DodgeHero::SayaHipBone);
		Saya->SetRelativeTransform(DodgeHero::SayaAtHip());
	}
	SetKatanaInHand(bKatanaInHand);
	Saya->SetVisibility(bKaede && Saya->GetStaticMesh());
	Katana->SetVisibility(bKaede && Katana->GetStaticMesh());
}

void ADodgeCharacter::SetKatanaInHand(bool bInHand)
{
	bKatanaInHand = bInHand;
	if (!Katana || !Saya)
	{
		return;
	}
	if (!bInHand)
	{
		Katana->AttachToComponent(Saya, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		Katana->SetRelativeTransform(DodgeHero::KatanaInSaya());
	}
	else if (Skin->DoesSocketExist(DodgeHero::KatanaSocket))
	{
		Katana->AttachToComponent(Skin, FAttachmentTransformRules::SnapToTargetNotIncludingScale, DodgeHero::KatanaSocket);
		Katana->SetRelativeTransform(FTransform::Identity);
	}
	else
	{
		Katana->AttachToComponent(GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, DodgeHero::KatanaHandBone);
		Katana->SetRelativeTransform(DodgeHero::KatanaInHand());
	}
}

// ---- Each frame --------------------------------------------------------------------------------

void ADodgeCharacter::TickHero(float DeltaSeconds)
{
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	// The session's pick: the select screen (and practice's HERO row) change it while nothing is under way.
	if (!bDead && !IsPerformingMove() && GameMode && (GameMode->IsWaitingToStart() || GameMode->IsPractice()))
	{
		const EDodgeHero Wanted = DodgeHero::GetSession(this);
		if (!bHeroApplied || Wanted != Hero)
		{
			ApplyHero(Wanted);
		}
	}
	if (bPreviewTurn && !IsPerformingMove())
	{
		AddActorWorldRotation(FRotator(0.f, 26.f * DeltaSeconds, 0.f));
	}
	KaedeFlipCooldownRemaining = FMath::Max(0.f, KaedeFlipCooldownRemaining - DeltaSeconds);
	RewindCooldownRemaining = FMath::Max(0.f, RewindCooldownRemaining - DeltaSeconds);

	// Kaede: the art button held readies the stance (again, if still held once she has resheathed); let go, she draws.
	const bool bArtHeld = HeroArtHeldFrame != 0 && GFrameCounter - HeroArtHeldFrame <= 1;
	if (Hero == EDodgeHero::Kaede && !bDead)
	{
		if (bArtHeld && CurrentMove != EDodgeMove::Iaido)
		{
			TryIaidoReady();
		}
		else if (!bArtHeld && CurrentMove == EDodgeMove::Iaido && IaidoPhase == EIaido::Ready)
		{
			ReleaseIaido();
		}
	}
	// The props are seen when she is.
	if (Saya && Katana)
	{
		const bool bShown = Hero == EDodgeHero::Kaede && Skin->IsVisible() && !Skin->bHiddenInGame;
		Saya->SetVisibility(bShown && Saya->GetStaticMesh());
		Katana->SetVisibility(bShown && Katana->GetStaticMesh());
	}

	// Tsuki: where she has been over the last moments (game time, so Focus slows it as it slows her).
	if (Hero == EDodgeHero::Tsuki && !bDead)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		FRewindSample& Sample = RewindTrail.AddDefaulted_GetRef();
		Sample.Time = Now;
		Sample.Feet = GetFeetLocation();
		Sample.Yaw = GetActorRotation().Yaw;
		int32 Old = 0;
		while (Old < RewindTrail.Num() && Now - RewindTrail[Old].Time > DodgeHero::RewindSeconds + 0.5f)
		{
			++Old;
		}
		if (Old > 0)
		{
			RewindTrail.RemoveAt(0, Old, EAllowShrinking::No);
		}
	}
}

void ADodgeCharacter::HoldHeroArt()
{
	HeroArtHeldFrame = GFrameCounter;
}

void ADodgeCharacter::PressHeroArt()
{
	if (Hero == EDodgeHero::Tsuki)
	{
		TryRewind();
	}
	else if (Hero == EDodgeHero::Kaede)
	{
		HoldHeroArt();
	}
}

void ADodgeCharacter::SteerHeroArt(const FVector& Input)
{
	HeroSteer = Input;
	HeroSteerFrame = GFrameCounter;
}

float ADodgeCharacter::GetHeroArtCooldown01() const
{
	if (Hero == EDodgeHero::Tsuki)
	{
		return FMath::Clamp(RewindCooldownRemaining / DodgeHero::RewindCooldown, 0.f, 1.f);
	}
	if (Hero == EDodgeHero::Kaede && CurrentMove == EDodgeMove::Iaido && IaidoPhase != EIaido::Ready)
	{
		const float Total = DodgeHero::IaidoCutSeconds + DodgeHero::IaidoSheatheSeconds;
		const float Done = (IaidoPhase == EIaido::Cut ? 0.f : DodgeHero::IaidoCutSeconds) + IaidoPhaseTime;
		return FMath::Clamp(1.f - Done / Total, 0.f, 1.f);
	}
	return 0.f;
}

// ---- Kaede's iaido ------------------------------------------------------------------------------

bool ADodgeCharacter::IaidoCanCut(const FVector& Body, const FVector& Forward, const FVector& Weapon, float Radius, EDodgeProjectileType Type)
{
	if (Type == EDodgeProjectileType::Fuma)
	{
		return false; // As tall as she is: no single draw parts it.
	}
	const FVector To = Weapon - Body;
	if (To.Z < -110.f || To.Z > 120.f)
	{
		return false; // From the ankles to a hand above her head.
	}
	const FVector Flat(To.X, To.Y, 0.f);
	const float Distance = Flat.Size();
	if (Distance - Radius > DodgeHero::IaidoReach)
	{
		return false;
	}
	if (Distance < 1.f)
	{
		return true;
	}
	return FVector::DotProduct(Flat / Distance, Forward.GetSafeNormal2D()) >= FMath::Cos(FMath::DegreesToRadians(DodgeHero::IaidoHalfArc));
}

float ADodgeCharacter::SecondsToBody(const FVector& Body, const FVector& Weapon, const FVector& Velocity, float Radius)
{
	const FVector ToBody = Body - Weapon;
	const float Distance = ToBody.Size();
	if (Distance < 1.f)
	{
		return 0.f;
	}
	const float Closing = FVector::DotProduct(Velocity, ToBody / Distance);
	if (Closing <= 1.f)
	{
		return 1.e6f;
	}
	constexpr float BodyRadius = 35.f;
	return FMath::Max(0.f, Distance - Radius - BodyRadius) / Closing;
}

bool ADodgeCharacter::IsIaidoReady() const
{
	return CurrentMove == EDodgeMove::Iaido && IaidoPhase == EIaido::Ready;
}

bool ADodgeCharacter::IsIaidoRecovering() const
{
	return CurrentMove == EDodgeMove::Iaido && IaidoPhase != EIaido::Ready;
}

bool ADodgeCharacter::TryIaidoReady()
{
	if (Hero != EDodgeHero::Kaede || bDead || GetCharacterMovement()->IsFalling() || !ReleaseLightMove() || IsPerformingMove())
	{
		return false;
	}
	MoveAnimationOverride = nullptr;
	// She plants her feet (on the Ice Skates too: the stance stops her dead).
	GetCharacterMovement()->Velocity *= FVector(0.f, 0.f, 1.f);
	StartMove(EDodgeMove::Iaido, 1000.f, GetActorForwardVector()); // Ended by hand (UpdateIaido).
	GetCharacterMovement()->bOrientRotationToMovement = false;
	IaidoPhase = EIaido::Ready;
	IaidoPhaseTime = 0.f;
	IaidoBlades = 0;
	IaidoPerfectBlades = 0;
	bIaidoScored = true;
	// The right hand goes to the hilt at her left hip and stays there: the draw clip up to its hilt moment, held.
	if (KaedeDrawAnimation && KaedeDrawAnimation->GetPlayLength() > 0.f)
	{
		const FClipMeasure& Measure = MeasureClip(KaedeDrawAnimation);
		const float Hilt = Measure.Hilt > 0.f ? Measure.Hilt : KaedeDrawAnimation->GetPlayLength() * 0.35f;
		MoveMontage = PlayMoveClip(KaedeDrawAnimation, FMath::Clamp(Hilt / 0.2f, 0.5f, 3.f), 0.f, 0.08f, 0.2f);
		bMoveUsesAnimation = MoveMontage.IsValid();
	}
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::ClothLight, 0.5f, 0.9f);
	return true;
}

void ADodgeCharacter::ReleaseIaido()
{
	if (CurrentMove != EDodgeMove::Iaido || IaidoPhase != EIaido::Ready)
	{
		return;
	}
	IaidoPhase = EIaido::Cut;
	IaidoPhaseTime = 0.f;
	IaidoBlades = 0;
	IaidoPerfectBlades = 0;
	bIaidoScored = false;
	IaidoCutAt = GetActorLocation() + GetActorForwardVector() * 120.f;
	SetKatanaInHand(true);
	// The cut itself: the outward slash, from just before the hand's fastest to its end, in a fifth of a second.
	if (KaedeCutOutAnimation && KaedeCutOutAnimation->GetPlayLength() > 0.f)
	{
		const FClipMeasure& Measure = MeasureClip(KaedeCutOutAnimation);
		const float Length = KaedeCutOutAnimation->GetPlayLength();
		const float Start = Measure.bSwing ? FMath::Max(0.f, Measure.SwingStart - 0.05f) : 0.f;
		const float End = Measure.bSwing ? Measure.SwingEnd : Length;
		MoveMontage = PlayMoveClip(KaedeCutOutAnimation, FMath::Clamp((End - Start) / (DodgeHero::IaidoCutSeconds * 0.7f), 0.5f, 3.5f),
			Start, 0.04f, 0.2f);
		bMoveUsesAnimation = MoveMontage.IsValid();
	}
	// The edge: a bright line along the arc at chest height, and a ring of cold light at her feet.
	const FVector Body = GetActorLocation();
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	// Eleven points of light swept from her left to her right, the middle ones brightest, and a cold light on the spot.
	const FLinearColor Edge(1.7f, 1.85f, 2.2f); // Brighter than white: the edge's line must read in daylight.
	for (int32 Index = -10; Index <= 10; ++Index)
	{
		const float T = Index / 10.f;
		const FVector Along = Forward.RotateAngleAxis(DodgeHero::IaidoHalfArc * T, FVector::UpVector);
		const float Size = FMath::Lerp(40.f, 18.f, FMath::Abs(T));
		DodgeFX::Flash(this, Body + Along * (DodgeHero::IaidoReach * 0.7f) + FVector(0.f, 0.f, 30.f - 14.f * T), Edge, Size, 0.3f);
	}
	DodgeFX::Sparks(this, Body + Forward * DodgeHero::IaidoReach * 0.6f + FVector(0.f, 0.f, 30.f), Forward, Steel, 14, 650.f, 0.6f);
	DodgeFX::LightFlash(this, Body + Forward * 120.f + FVector(0.f, 0.f, 60.f), Steel, 45.f, 450.f, 0.25f);
	DodgeFX::Shockwave(this, GetFeetLocation() + FVector(0.f, 0.f, 3.f), FVector::UpVector, DodgeHero::Get(EDodgeHero::Kaede).Color,
		DodgeHero::IaidoReach, 0.3f, 3.5f, 0.6f);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.9f, 1.45f);
	PlayMoveFoley(0.5f, 0.5f);
	IaidoSweep(0.f);
}

void ADodgeCharacter::IaidoSweep(float TimeSinceRelease)
{
	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	if (!GameMode)
	{
		return;
	}
	const FVector Body = GetActorLocation();
	const FVector Forward = GetActorForwardVector();
	// A copy: a cut weapon is destroyed or turned round, which may change the list.
	const TArray<TWeakObjectPtr<ADodgeProjectile>> Weapons = GameMode->GetProjectiles();
	for (const TWeakObjectPtr<ADodgeProjectile>& Entry : Weapons)
	{
		ADodgeProjectile* Weapon = Entry.Get();
		if (!Weapon || !Weapon->IsIncoming())
		{
			continue;
		}
		const EDodgeProjectileType Type = Weapon->GetType();
		const float Radius = ADodgeProjectile::GetRadius(Type);
		const FVector Where = Weapon->GetActorLocation();
		if (!IaidoCanCut(Body, Forward, Where, Radius, Type))
		{
			continue;
		}
		// A frozen blade (Still Water) is cut where it hangs, but there is no timing to it.
		const float Seconds = Weapon->IsFrozen() ? 1.e6f : SecondsToBody(Body, Where, Weapon->GetVelocity(), Radius);
		const bool bPerfect = TimeSinceRelease + Seconds <= DodgeHero::IaidoPerfectSeconds;
		++(bPerfect ? IaidoPerfectBlades : IaidoBlades);
		IaidoCutAt = Where;
		const FVector Out = (Where - Body).GetSafeNormal2D();
		DodgeFX::Sparks(this, Where, Out + FVector(0.f, 0.f, 0.4f), Steel, bPerfect ? 18 : 10, 900.f, 0.7f);
		DodgeFX::Flash(this, Where, bPerfect ? FLinearColor(1.f, 0.85f, 0.7f) : Steel, bPerfect ? 60.f : 40.f, 0.16f);
		ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Clang, Where, bPerfect ? 1.f : 0.8f, bPerfect ? 1.35f : 1.15f);
		if (HasKickBack())
		{
			// Her Kick Back: the return cut sends the blade home along the line it came (one charge each).
			--KickBackCharges;
			if (KickBackCharges <= 0)
			{
				KickBackRemaining = 0.f;
			}
			Weapon->KickBack(static_cast<int32>(EDodgeHero::Kaede));
		}
		else
		{
			Weapon->Shatter(Steel);
		}
	}
}

void ADodgeCharacter::UpdateIaido(float DeltaSeconds)
{
	IaidoPhaseTime += DeltaSeconds;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	// Rooted, whatever the floor.
	Movement->Velocity *= FVector(0.f, 0.f, 1.f);
	UAnimInstance* Animation = GetMesh()->GetAnimInstance();
	switch (IaidoPhase)
	{
	case EIaido::Ready:
	{
		if (MoveMontage.IsValid() && Animation && KaedeDrawAnimation)
		{
			const FClipMeasure& Measure = MeasureClip(KaedeDrawAnimation);
			const float Hilt = Measure.Hilt > 0.f ? Measure.Hilt : KaedeDrawAnimation->GetPlayLength() * 0.35f;
			if (Animation->Montage_GetPosition(MoveMontage.Get()) >= Hilt)
			{
				Animation->Montage_SetPlayRate(MoveMontage.Get(), 0.f);
			}
		}
		// She turns in place to the stick, never steps.
		if (GFrameCounter - HeroSteerFrame <= 1 && !HeroSteer.IsNearlyZero())
		{
			const float Wanted = HeroSteer.Rotation().Yaw;
			const float Now = GetActorRotation().Yaw;
			const float Delta = FMath::FindDeltaAngleDegrees(Now, Wanted);
			const float Step = FMath::Clamp(Delta, -DodgeHero::IaidoTurnRate * DeltaSeconds, DodgeHero::IaidoTurnRate * DeltaSeconds);
			SetActorRotation(FRotator(0.f, Now + Step, 0.f));
		}
		break;
	}
	case EIaido::Cut:
	{
		if (IaidoPhaseTime <= DodgeHero::IaidoEdgeSeconds)
		{
			IaidoSweep(IaidoPhaseTime);
		}
		else if (!bIaidoScored)
		{
			bIaidoScored = true;
			if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
			{
				GameMode->RegisterSteelCut(IaidoCutAt, IaidoPerfectBlades, true);
				GameMode->RegisterSteelCut(IaidoCutAt, IaidoBlades, false);
			}
			if (IaidoPerfectBlades > 0)
			{
				AddCameraTrauma(0.15f);
				if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
				{
					PlayerController->TriggerHitStop(0.05f);
				}
			}
		}
		if (IaidoPhaseTime >= DodgeHero::IaidoCutSeconds)
		{
			IaidoPhase = EIaido::Sheathe;
			IaidoPhaseTime = 0.f;
			if (KaedeSheatheAnimation && KaedeSheatheAnimation->GetPlayLength() > 0.f)
			{
				MoveMontage = PlayMoveClip(KaedeSheatheAnimation,
					FMath::Clamp(KaedeSheatheAnimation->GetPlayLength() / DodgeHero::IaidoSheatheSeconds, 0.5f, 3.f), 0.f, 0.1f, 0.2f);
			}
		}
		break;
	}
	case EIaido::Sheathe:
	{
		if (bKatanaInHand && IaidoPhaseTime >= DodgeHero::IaidoSheatheSeconds * 0.6f)
		{
			SetKatanaInHand(false);
			ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Clang, 0.3f, 1.8f); // The habaki meets the saya.
		}
		if (IaidoPhaseTime >= DodgeHero::IaidoSheatheSeconds)
		{
			EndMove(0.2f);
		}
		break;
	}
	}
}

// ---- Tsuki's rewind step -------------------------------------------------------------------------

int32 ADodgeCharacter::PickRewindSample(const TArray<FRewindSample>& Trail, double Now)
{
	for (int32 Index = Trail.Num() - 1; Index >= 0; --Index)
	{
		if (Now - Trail[Index].Time >= DodgeHero::RewindSeconds)
		{
			return Index;
		}
	}
	// Not a full second of trail yet (just after the start): most of one will do.
	return !Trail.IsEmpty() && Now - Trail[0].Time >= DodgeHero::RewindSeconds * 0.6f ? 0 : INDEX_NONE;
}

FVector ADodgeCharacter::GetRewindTarget(bool& bValid) const
{
	const int32 Index = PickRewindSample(RewindTrail, GetWorld()->GetTimeSeconds());
	bValid = Hero == EDodgeHero::Tsuki && Index != INDEX_NONE;
	return bValid ? RewindTrail[Index].Feet : GetFeetLocation();
}

float ADodgeCharacter::GetSecondsSinceRewind() const
{
	return static_cast<float>(GetWorld()->GetTimeSeconds() - LastRewindTime);
}

bool ADodgeCharacter::TryRewind()
{
	if (Hero != EDodgeHero::Tsuki || bDead || RewindCooldownRemaining > 0.f || CurrentMove == EDodgeMove::Stagger)
	{
		return false;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const int32 Index = PickRewindSample(RewindTrail, Now);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const FRewindSample Target = RewindTrail[Index];
	const FVector From = GetActorLocation();
	const FVector FromFeet = GetFeetLocation();

	// The fox leaves her shape behind in foxfire where she was, for a moment (a light only: no decoy).
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ADodgeShadowClone* Echo = GetWorld()->SpawnActor<ADodgeShadowClone>(ADodgeShadowClone::StaticClass(), Skin->GetComponentTransform(), Params))
	{
		Echo->Setup(Skin, From, 0.7f);
		Echo->SetColors(FLinearColor(0.02f, 0.05f, 0.14f), Foxfire, FLinearColor(0.12f, 0.22f, 0.45f));
	}
	if (IsPerformingMove())
	{
		EndMove(0.1f);
	}
	const float Half = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	SetActorLocationAndRotation(Target.Feet + FVector(0.f, 0.f, Half - 6.f), FRotator(0.f, Target.Yaw, 0.f), false, nullptr,
		ETeleportType::TeleportPhysics);
	GetCharacterMovement()->Velocity = FVector::ZeroVector;
	if (HeadbandTails)
	{
		HeadbandTails->ResetTails();
	}
	LastRewindTime = Now;
	RewindCooldownRemaining = DodgeHero::RewindCooldown;
	RewindTrail.Reset();

	// Foxfire at both ends: a cold flash and a ring where she left and where she lands.
	for (const FVector& Feet : { FromFeet, GetFeetLocation() })
	{
		DodgeFX::Flash(this, Feet + FVector(0.f, 0.f, 90.f), Foxfire, 80.f, 0.22f);
		DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 3.f), FVector::UpVector, Foxfire, 150.f, 0.35f, 3.f, 0.8f);
		DodgeFX::Motes(this, Feet + FVector(0.f, 0.f, 60.f), Foxfire, 10, 45.f, 120.f, 1.f, 0.7f);
	}
	DodgeFX::LightFlash(this, GetActorLocation(), Foxfire, 40.f, 400.f, 0.3f);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.8f, 1.6f);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::CloudStep, 0.6f, 0.8f);
	AddCameraKick((GetActorLocation() - From).GetSafeNormal2D(), 6.f, 1.5f);
	if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
	{
		PlayerController->Rumble(0.3f, 0.12f);
	}
	if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		GameMode->NoteRewind();
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge: REWIND STEP %.0f cm back to where she was %.2f s ago"),
		FVector::Dist2D(From, GetActorLocation()), Now - Target.Time);
	return true;
}

// ---- Kick-back for Kaede and Tsuki ----------------------------------------------------------------

void ADodgeCharacter::UseHeroKickBack(const FVector& WeaponLocation)
{
	const FVector ToWeapon = (WeaponLocation - GetActorLocation()).GetSafeNormal2D();
	if (Hero == EDodgeHero::Kaede)
	{
		// The return cut: an inward slash that turns the blade back along its line. Mid-move (the iaido too) the move
		// carries on and the blade is turned anyway.
		if (!IsPerformingMove() && KaedeCutInAnimation && KaedeCutInAnimation->GetPlayLength() > 0.f && !ToWeapon.IsNearlyZero())
		{
			const FClipMeasure& Measure = MeasureClip(KaedeCutInAnimation);
			const float Start = Measure.bSwing ? FMath::Max(0.f, Measure.SwingStart - 0.05f) : 0.f;
			const float End = Measure.bSwing ? FMath::Min(Measure.SwingEnd + 0.1f, KaedeCutInAnimation->GetPlayLength()) : KaedeCutInAnimation->GetPlayLength();
			const float Rate = FMath::Clamp((End - Start) / KickAnimationSeconds, 0.8f, 3.f);
			SetActorRotation(FRotator(0.f, ToWeapon.Rotation().Yaw, 0.f));
			if (PlayMoveClip(KaedeCutInAnimation, Rate, Start, 0.04f, 0.2f))
			{
				GetCharacterMovement()->bOrientRotationToMovement = false;
				KickFacingRemaining = (End - Start) / Rate;
				bKickClipWindowed = true;
				SetKatanaInHand(true);
			}
		}
		DodgeFX::Sparks(this, WeaponLocation, -ToWeapon + FVector(0.f, 0.f, 0.4f), Steel, 12, 800.f, 0.6f);
		DodgeFX::Flash(this, WeaponLocation, Steel, 45.f, 0.12f);
		return;
	}
	// Tsuki: no kick. Foxfire takes the blade out of the air at arm's length and carries it home (ADodgeProjectile's
	// return homes on the thrower); she keeps her feet and her run.
	DodgeFX::Flash(this, WeaponLocation, Foxfire, 70.f, 0.2f);
	DodgeFX::Motes(this, WeaponLocation, Foxfire, 12, 40.f, 80.f, 1.f, 0.6f);
	DodgeFX::Shockwave(this, WeaponLocation, -ToWeapon, Foxfire, 90.f, 0.25f, 3.f, 0.8f);
}

// ---- Self-test ------------------------------------------------------------------------------------

bool ADodgeCharacter::RunHeroSelfTest()
{
	bool bAll = true;
	auto Check = [&bAll](bool bOk, const TCHAR* What)
	{
		UE_LOG(LogTemp, Display, TEXT("DodgeHero: selftest %s: %s"), bOk ? TEXT("ok  ") : TEXT("FAIL"), What);
		bAll &= bOk;
	};
	const FVector Body(0.f, 0.f, 96.f);
	const FVector Ahead = FVector::ForwardVector;
	using EType = EDodgeProjectileType;
	Check(IaidoCanCut(Body, Ahead, Body + FVector(180.f, 0.f, 10.f), 20.f, EType::Shuriken), TEXT("iaido: a shuriken 1.8 m ahead is cut"));
	Check(IaidoCanCut(Body, Ahead, Body + FVector(100.f, 100.f, 60.f), 10.f, EType::Kunai), TEXT("iaido: a kunai 45 degrees off, head high: cut"));
	Check(!IaidoCanCut(Body, Ahead, Body + FVector(-150.f, 0.f, 0.f), 20.f, EType::Shuriken), TEXT("iaido: from behind: not cut"));
	Check(!IaidoCanCut(Body, Ahead, Body + FVector(80.f, 140.f, 0.f), 20.f, EType::Shuriken), TEXT("iaido: 60 degrees off: outside the arc"));
	Check(!IaidoCanCut(Body, Ahead, Body + FVector(150.f, 0.f, 0.f), 60.f, EType::Fuma), TEXT("iaido: a fuma is too big to cut"));
	Check(!IaidoCanCut(Body, Ahead, Body + FVector(320.f, 0.f, 0.f), 20.f, EType::Shuriken), TEXT("iaido: 3.2 m away: out of reach"));
	Check(!IaidoCanCut(Body, Ahead, Body + FVector(120.f, 0.f, 200.f), 20.f, EType::Shuriken), TEXT("iaido: high over her head: not cut"));
	Check(IaidoCanCut(Body, Ahead, Body + FVector(150.f, 0.f, -95.f), 25.f, EType::Skimmer), TEXT("iaido: a skimmer at her feet: cut"));
	Check(FMath::IsNearlyEqual(SecondsToBody(Body, Body + FVector(520.f, 0.f, 0.f), FVector(-1000.f, 0.f, 0.f), 20.f), 0.465f, 0.001f)
		&& SecondsToBody(Body, Body + FVector(300.f, 0.f, 0.f), FVector(1000.f, 0.f, 0.f), 20.f) > 1000.f,
		TEXT("iaido: seconds to the body (closing, and going away)"));

	TArray<FRewindSample> Trail;
	for (int32 Index = 0; Index <= 15; ++Index)
	{
		FRewindSample& Sample = Trail.AddDefaulted_GetRef();
		Sample.Time = 10.0 + Index * 0.1;
		Sample.Feet = FVector(Index * 50.f, 0.f, 0.f);
	}
	const int32 Picked = PickRewindSample(Trail, 11.5);
	Check(Picked == 5 && FMath::IsNearlyEqual(Trail[Picked].Feet.X, 250.f), TEXT("rewind: back to where she was a second ago"));
	TArray<FRewindSample> Short;
	Short.Add(Trail[13]);
	Short.Add(Trail[15]);
	Check(PickRewindSample(Short, 11.5) == INDEX_NONE && PickRewindSample(TArray<FRewindSample>(), 1.0) == INDEX_NONE,
		TEXT("rewind: not without most of a second behind her"));

	bool bDistinct = true;
	for (int32 A = 0; A < DodgeHero::Count; ++A)
	{
		for (int32 B = A + 1; B < DodgeHero::Count; ++B)
		{
			bDistinct &= FCString::Strcmp(DodgeHero::Get(DodgeHero::FromIndex(A)).Name, DodgeHero::Get(DodgeHero::FromIndex(B)).Name) != 0
				&& FCString::Strcmp(DodgeHero::Get(DodgeHero::FromIndex(A)).ReturnTitle, DodgeHero::Get(DodgeHero::FromIndex(B)).ReturnTitle) != 0;
		}
	}
	Check(bDistinct && !DodgeHero::Get(EDodgeHero::James).ArtName && DodgeHero::Get(EDodgeHero::Kaede).ArtName
		&& DodgeHero::Get(EDodgeHero::Tsuki).ArtName, TEXT("heroes: three, each named and with her own return; James has no art"));
	Check(!OutrunsHit(1.f, EDodgeMove::Iaido, false, false, 0.f, 1000.f), TEXT("Super Speed: Kaede rooted in her stance is hit"));

	// The new acrobatics, measured from their feet (only those imported; the numbers are logged as "Dodge clip measure").
	int32 Measured = 0;
	for (const TCHAR* Name : { TEXT("A_Dodge_RunFlip"), TEXT("A_Dodge_FrontFlipKick"), TEXT("A_Dodge_StandBackflip"), TEXT("A_Dodge_CorkscrewEvade") })
	{
		if (const UAnimSequenceBase* Clip = LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Dodge/Animations/%s.%s"), Name, Name),
			nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			float TakeOff = 0.f, TouchDown = 0.f;
			const bool bFlight = GetMeasuredFlight(Clip, TakeOff, TouchDown);
			Measured += bFlight && TouchDown > TakeOff && TouchDown <= Clip->GetPlayLength() ? 1 : 0;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("DodgeHero: %d of 4 new aerials measured with a flight"), Measured);
	return bAll;
}

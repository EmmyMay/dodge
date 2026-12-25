// The animation lab: a scripted run of every move with a screenshot every few frames, so the motion can be judged
// frame by frame without anyone at the keyboard. Development only; it does nothing unless -DodgeAnimLab is given.
//
//   -DodgeAnimLab                    every item below
//   -DodgeAnimLab=slide,flip,death   only these
//   -DodgeLabStride=2                a shot every 2nd frame (default 3; with -FPS=30, 3 is 10 shots a second)
//   -DodgeLabCam=side|game|front     side-on close camera (default), the game's own camera, or from the front
//   -DodgeLabCam=orbit:P:Y:D         any boom: pitch P, yaw Y (degrees), arm D cm (e.g. orbit:-6:-90:380 is a
//                                    close-up from his front at the start of most items, orbit:-6:90:380 his back)
//   -DodgeLabFixedCam                a still camera high over each item's path (not the arena items), so the floor
//                                    shows how far he goes: for comparing levels and footings
//   -DodgeLabDir=/abs/path           where the shots go (default Saved/AnimLab); also writes lab.csv there
//
// Run with -game -UseFixedTimeStep -FPS=30 (no -DodgeShowcase): game time per frame is then fixed, so the shots
// are evenly spaced however slowly the window renders.

#include "DodgeCharacter.h"

#include "DodgeGameMode.h"
#include "DodgeLauncher.h"
#include "DodgeProjectile.h"
#include "DodgeRetargetAnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "EngineUtils.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

struct FDodgeAnimLab
{
	TArray<FString> Items;
	int32 Item = -1;
	float Clock = 0.f;     // Seconds into the current item; negative while it is being set up.
	int32 Frame = 0;
	int32 Stride = 3;
	FString Camera;
	FString Dir;
	FString Csv;
	bool bStarted = false;
	bool bFixedCam = false;
	TWeakObjectPtr<ACameraActor> FixedCam;
};

namespace
{
	/** Every lab item, in order. Death is last: it ends the lab's use of the character. */
	const TCHAR* const LabItems[] = {
		TEXT("idle"), TEXT("runstop"), TEXT("turn"),
		TEXT("slide"), TEXT("roll"), TEXT("jump"), TEXT("flip"), TEXT("backflip"),
		TEXT("corkscrew"), TEXT("somf"), TEXT("somb"), TEXT("soms"), TEXT("cartwheel"),
		TEXT("flickf"), TEXT("flickb"), TEXT("flicks"), TEXT("escape"),
		TEXT("hurricane"), TEXT("crescent"), TEXT("butterfly"), TEXT("flipkick"), TEXT("hopback"),
		TEXT("kick"), TEXT("nearmiss"),
		// ---- 23 Dec 2026: the slips, the new combos, the taunt, the hard landing and the clips that are not moves ----
		TEXT("slipr"), TEXT("slipl"), TEXT("retreat"), TEXT("taunt"), TEXT("flipuppercut"), TEXT("bicycle"), TEXT("spinback"),
		TEXT("hardland"), TEXT("flinch"), TEXT("stance"), TEXT("bow"), TEXT("victory"),
		// ---- Standing dodges (hold L2): each move, the sway held into a glide, a chain, and the auto-pick against
		// each weapon thrown at him (the log says how close it came: "weapon passed, closest N cm") ----
		TEXT("standswayl"), TEXT("standswayr"), TEXT("standglidel"), TEXT("standglider"), TEXT("standholdl"),
		TEXT("standlean"), TEXT("standduck"), TEXT("standhop"), TEXT("standweave"), TEXT("standchain"),
		TEXT("standauto-kunai"), TEXT("standauto-kunaiback"), TEXT("standauto-shuriken"), TEXT("standauto-shurikenside"),
		TEXT("standauto-skimmer"), TEXT("standauto-fuma"),
		// ---- Hit reactions (feel pass): blows at different parts of the body, see the block in UpdateAnimLab ----
		TEXT("hitchest"), TEXT("hitshoulderl"), TEXT("hitshoulderr"), TEXT("hithead"), TEXT("hitback"), TEXT("hitsidel"),
		TEXT("hitsider"), TEXT("hitshinl"), TEXT("hitthighr"), TEXT("hitshield"),
		// ---- end hit reactions ----
		TEXT("hit"), TEXT("death"),
	};

	/** How long each item is recorded after its move starts (seconds of game time). */
	float LabLength(const FString& Name)
	{
		if (Name.StartsWith(TEXT("clip-")))
		{
			// clip-<AnimName>[-<seconds>]: any clip in /Game/Dodge/Animations played raw, to judge it before using it.
			TArray<FString> Bits;
			Name.ParseIntoArray(Bits, TEXT("-"));
			return Bits.Num() > 2 ? FCString::Atof(*Bits[2]) : 3.f;
		}
		if (Name == TEXT("death")) return 3.2f;
		if (Name == TEXT("runstop") || Name == TEXT("turn")) return 2.2f;
		if (Name == TEXT("idle")) return 1.5f;
		if (Name == TEXT("butterfly")) return 2.1f;
		if (Name == TEXT("hit") || Name.StartsWith(TEXT("hit"))) return 1.8f;
		if (Name == TEXT("foley")) return 11.f;
		if (Name == TEXT("nearmiss")) return 1.6f;
		if (Name == TEXT("ninja")) return 3.4f;
		if (Name == TEXT("perfect")) return 1.4f;
		if (Name.StartsWith(TEXT("body"))) return 1.3f;
		if (Name == TEXT("smoke")) return 3.f;
		if (Name == TEXT("ninjalook")) return 3.f;
		if (Name == TEXT("taunt") || Name == TEXT("hardland")) return 3.2f;
		if (Name == TEXT("flipuppercut")) return 2.6f;
		if (Name == TEXT("retreat") || Name == TEXT("stance")) return 2.4f;
		if (Name == TEXT("bow")) return 2.6f;
		if (Name == TEXT("victory")) return 4.6f;
		if (Name.StartsWith(TEXT("standauto"))) return 1.6f;
		if (Name.StartsWith(TEXT("standglide")) || Name == TEXT("standholdl")) return 2.f;
		if (Name == TEXT("standchain")) return 2.2f;
		// Snow and ice (23 Dec 2026): the stops after a slide or roll, on the ice, and the skates.
		if (Name == TEXT("slidestop") || Name == TEXT("rollstop") || Name == TEXT("iceslide") || Name == TEXT("iceroll")) return 2.6f;
		if (Name == TEXT("icestop")) return 2.2f;
		if (Name.StartsWith(TEXT("skate"))) return 3.6f;
		if (Name.StartsWith(TEXT("arena"))) return 0.6f;
		if (Name.StartsWith(TEXT("stand"))) return 1.3f;
		return 1.7f;
	}

	/** Items that run toward the move first, holding the stick the whole time, as a player would. */
	bool LabRunsIn(const FString& Name)
	{
		return Name == TEXT("slide") || Name == TEXT("roll") || Name == TEXT("flickf") || Name == TEXT("hurricane")
			|| Name == TEXT("runstop") || Name == TEXT("turn") || Name == TEXT("cartwheel") || Name == TEXT("crescent")
			|| Name.StartsWith(TEXT("bodyroll")) || Name.StartsWith(TEXT("bodyslide"))
			|| Name == TEXT("slidestop") || Name == TEXT("rollstop") || Name.StartsWith(TEXT("ice")) || Name.StartsWith(TEXT("skate"));
	}

	/** Level 2's first ice patch (DodgeSurface.cpp): the ice items run along its length, through its middle, in
	 *  toward the middle of the arena (out the other way, a long ice slide meets the wall). */
	FVector LabIceAxis()
	{
		const DodgeFooting::FIceShape& Shape = DodgeFooting::IceShapes()[0];
		const FVector Axis = FRotator(0.f, Shape.YawDegrees, 0.f).Vector();
		return (FVector(Shape.Centre, 0.f) | Axis) > 0.f ? -Axis : Axis;
	}
	FVector LabIceCentre()
	{
		const DodgeFooting::FIceShape& Shape = DodgeFooting::IceShapes()[0];
		return FVector(Shape.Centre, 0.f);
	}
	/** The skates items carve round a circle this big about the middle of the arena, anticlockwise from above. */
	constexpr float LabSkateRadius = 620.f;
}

void ADodgeCharacter::UpdateAnimLab(float RealDeltaSeconds)
{
	static const bool bWanted = FCommandLine::Get() && FCString::Stristr(FCommandLine::Get(), TEXT("-DodgeAnimLab")) != nullptr;
	if (!bWanted)
	{
		return;
	}
	if (!AnimLab.IsValid())
	{
		FString List;
		AnimLab = MakeShared<FDodgeAnimLab>();
		FParse::Value(FCommandLine::Get(), TEXT("DodgeAnimLab="), List, false);
		if (List.IsEmpty())
		{
			for (const TCHAR* Name : LabItems)
			{
				AnimLab->Items.Add(Name);
			}
		}
		else
		{
			List.ParseIntoArray(AnimLab->Items, TEXT(","));
		}
		FParse::Value(FCommandLine::Get(), TEXT("DodgeLabStride="), AnimLab->Stride);
		AnimLab->Stride = FMath::Max(1, AnimLab->Stride);
		if (!FParse::Value(FCommandLine::Get(), TEXT("DodgeLabCam="), AnimLab->Camera))
		{
			AnimLab->Camera = TEXT("side");
		}
		if (!FParse::Value(FCommandLine::Get(), TEXT("DodgeLabDir="), AnimLab->Dir))
		{
			AnimLab->Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("AnimLab"));
		}
		AnimLab->bFixedCam = FParse::Param(FCommandLine::Get(), TEXT("DodgeLabFixedCam"));
		IFileManager::Get().MakeDirectory(*AnimLab->Dir, true);
		AnimLab->Csv = TEXT("item,t,shot,move,falling,x,y,z,vx,vy,vz,yaw,footlx,footly,footlz,footrx,footry,footrz,pelvisz\n");
	}
	FDodgeAnimLab& Lab = *AnimLab;
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	if (!PlayerController || !GameMode)
	{
		return;
	}
	auto SetLabCamera = [this, &Lab]()
	{
		TArray<FString> Orbit;
		if (Lab.Camera.StartsWith(TEXT("orbit:")) && Lab.Camera.ParseIntoArray(Orbit, TEXT(":")) == 4)
		{
			SetCameraAngle(FCString::Atof(*Orbit[1]), FCString::Atof(*Orbit[2]));
			SetCameraDistance(FCString::Atof(*Orbit[3]), false);
		}
		else if (Lab.Camera == TEXT("game"))
		{
			SetCameraAngle(-40.f, 0.f);
			SetCameraDistance(1250.f, true);
		}
		else if (Lab.Camera == TEXT("front"))
		{
			SetCameraAngle(-10.f, 90.f);
			SetCameraDistance(700.f, false);
		}
		else
		{
			SetCameraAngle(-8.f, 0.f);
			SetCameraDistance(800.f, false);
		}
	};
	if (!Lab.bStarted)
	{
		Lab.bStarted = true;
		GameMode->SetTitleShownForShowcase(false); // No title card; the level never starts, so nothing is thrown.
		SetGodMode(true);
		SetLabCamera();
	}
	ADodgeLauncher* LabNinja = nullptr;
	for (TActorIterator<ADodgeLauncher> It(GetWorld()); It && !LabNinja; ++It)
	{
		LabNinja = *It;
	}

	// Game time, as the moves see it (fixed with -UseFixedTimeStep), so lab timings match the moves' own.
	const float Step = GetWorld()->GetDeltaSeconds() * CustomTimeDilation;
	const float Before = Lab.Clock;
	Lab.Clock += Step;

	const bool bNext = Lab.Item < 0 || Lab.Clock > LabLength(Lab.Items[Lab.Item]);
	if (bNext)
	{
		++Lab.Item;
		if (!Lab.Items.IsValidIndex(Lab.Item))
		{
			FFileHelper::SaveStringToFile(Lab.Csv, *(Lab.Dir / TEXT("lab.csv")));
			PlayerController->ConsoleCommand(TEXT("quit"));
			AnimLab->Item = Lab.Items.Num();
			return;
		}
		// Each item starts from a standstill at the same spot, facing +Y (screen right on the side camera).
		const FString& Name = Lab.Items[Lab.Item];
		const float RunIn = LabRunsIn(Name) ? 0.9f : 0.f;
		Lab.Clock = -0.7f - RunIn;
		if (IsPerformingMove())
		{
			EndMove();
		}
		if (Ambient != EAmbient::None)
		{
			StopAmbient(0.1f);
		}
		GetCharacterMovement()->StopMovementImmediately();
		// The skates items wear a pair for the whole item; every other item takes them off.
		if (ADodgeGameMode* SkatesMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
		{
			SkatesMode->ShowcaseSkates(Name.StartsWith(TEXT("skate")) ? LabLength(Name) + 2.f : 0.f);
		}
		const float StartY = Name == TEXT("somb") || Name == TEXT("flickb") || Name == TEXT("hopback") || Name == TEXT("flipkick")
			|| Name == TEXT("flipuppercut") || Name == TEXT("hardland") || Name == TEXT("retreat")
			|| Name == TEXT("standauto-kunaiback") ? 150.f : -350.f;
		SetActorLocation(FVector(0.f, StartY - RunIn * 600.f, GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		SetActorRotation(FRotator(0.f, 90.f, 0.f));
		if (Name.StartsWith(TEXT("ice")))
		{
			// Along the ice patch's length: the move starts 1.2 m before its middle.
			const FVector Axis = LabIceAxis();
			const FVector Start = LabIceCentre() - Axis * (120.f + 600.f * RunIn);
			SetActorLocation(FVector(Start.X, Start.Y, GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			SetActorRotation(FRotator(0.f, Axis.Rotation().Yaw, 0.f));
		}
		if (Name.StartsWith(TEXT("skate")))
		{
			// On the circle, south of the middle, heading east (round it anticlockwise).
			SetActorLocation(FVector(0.f, -LabSkateRadius, GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			SetActorRotation(FRotator::ZeroRotator);
		}
		SetLabCamera();
		if (Name.StartsWith(TEXT("arena")))
		{
			// The whole floor from high up behind the game camera (arena), or lower and nearer (arena2).
			SetCameraAngle(Name == TEXT("arena") ? -62.f : -34.f, 0.f);
			SetCameraDistance(Name == TEXT("arena") ? 3300.f : 2000.f, false);
			SetActorLocation(FVector(Name == TEXT("arena") ? 0.f : 250.f, 0.f, GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		}
		if (LabNinja && (Name.StartsWith(TEXT("ninja")) || Name == TEXT("smoke")))
		{
			// Stand in front of a ninja, the camera over the shoulder looking at it.
			const FVector Ninja = LabNinja->GetActorLocation();
			const FVector Out = (-Ninja).GetSafeNormal2D();
			const FVector Side = FVector::CrossProduct(FVector::UpVector, Out);
			const FVector Stand = Ninja + Out * 330.f + Side * 150.f;
			SetActorLocation(FVector(Stand.X, Stand.Y, GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			SetActorRotation(FRotator(0.f, (-Out).Rotation().Yaw, 0.f));
			SetCameraAngle(-6.f, (-Out).Rotation().Yaw - 12.f);
			SetCameraDistance(380.f, false);
		}
		if (Lab.bFixedCam)
		{
			// Still, high over where the item goes: from the run-in to past the end of a long slide, left to right.
			if (!Lab.FixedCam.IsValid())
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Lab.FixedCam = GetWorld()->SpawnActor<ACameraActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
				if (Lab.FixedCam.IsValid())
				{
					Lab.FixedCam->GetCameraComponent()->SetFieldOfView(60.f);
					Lab.FixedCam->GetCameraComponent()->bConstrainAspectRatio = false;
				}
			}
			if (Lab.FixedCam.IsValid() && !Name.StartsWith(TEXT("arena")))
			{
				const FVector Forward = GetActorForwardVector();
				// The stops are close in on where he plants (runstop and icestop); everything else sees the whole path.
				const bool bStop = Name == TEXT("runstop") || Name == TEXT("icestop");
				const FVector Focus = GetActorLocation() + Forward * (600.f * RunIn + (bStop ? 0.f : 450.f));
				const FRotator Look(bStop ? -50.f : -58.f, Forward.Rotation().Yaw - 90.f, 0.f);
				Lab.FixedCam->SetActorLocationAndRotation(Focus - Look.Vector() * (bStop ? 750.f : 2300.f), Look);
				PlayerController->SetViewTarget(Lab.FixedCam.Get());
			}
			else
			{
				PlayerController->SetViewTarget(this);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("DodgeAnimLab: %s"), *Name);
		return;
	}

	const FString& Name = Lab.Items[Lab.Item];
	const float T = Lab.Clock;
	auto Crossed = [Before, T](float At) { return Before < At && T >= At; };
	// +Y, or along the ice patch for the ice items, or round the circle for the skates.
	FVector Ahead = Name.StartsWith(TEXT("ice")) ? LabIceAxis() : FVector::RightVector;
	if (Name.StartsWith(TEXT("skate")))
	{
		const FVector Out = (GetActorLocation() * FVector(1.f, 1.f, 0.f)).GetSafeNormal();
		const float Off = (GetActorLocation().Size2D() - LabSkateRadius) / 250.f;
		Ahead = (FVector::CrossProduct(FVector::UpVector, Out) - Out * FMath::Clamp(Off, -0.6f, 0.6f)).GetSafeNormal();
	}

	// Hold the stick the way the item goes: through the run-in, the move and after it.
	if (LabRunsIn(Name) && T > -0.9f)
	{
		FVector Hold = Ahead;
		if ((Name == TEXT("runstop") || Name == TEXT("icestop") || Name == TEXT("slidestop") || Name == TEXT("rollstop")
			|| Name == TEXT("iceslide") || Name == TEXT("iceroll")) && T > 0.f)
		{
			Hold = FVector::ZeroVector; // Let go: the stop (after the slide or roll, its glide out).
		}
		if (Name == TEXT("skatestop") && T > 1.4f)
		{
			Hold = FVector::ZeroVector;
		}
		if (Name == TEXT("turn") && T > 0.f)
		{
			Hold = -Ahead; // Reverse: the turn.
		}
		if (!Hold.IsNearlyZero() && !IsSelfPropelled())
		{
			AddMovementInput(Hold, 1.f);
		}
	}

	if (Crossed(0.f))
	{
		if (Name == TEXT("slide") || Name == TEXT("slidestop") || Name == TEXT("iceslide")) TrySlide(Ahead);
		else if (Name == TEXT("roll") || Name == TEXT("rollstop") || Name == TEXT("iceroll")) TryRoll(Ahead);
		else if (Name == TEXT("jump") || Name == TEXT("flip") || Name == TEXT("backflip")) JumpOrFlip(Ahead);
		else if (Name == TEXT("corkscrew")) TryCorkscrew(FVector::ZeroVector);
		else if (Name == TEXT("somf")) TryCorkscrew(Ahead);
		else if (Name == TEXT("somb")) TryCorkscrew(-Ahead);
		else if (Name == TEXT("soms")) TryCorkscrew(FVector::ForwardVector);
		else if (Name == TEXT("cartwheel")) TryCartwheel(Ahead);
		else if (Name == TEXT("flickf")) TryFlick(Ahead);
		else if (Name == TEXT("flickb")) TryFlick(-Ahead);
		else if (Name == TEXT("flicks")) TryFlick(FVector::ForwardVector);
		else if (Name == TEXT("escape")) TryEscape();
		else if (Name == TEXT("hurricane")) TryCombo(EDodgeCombo::Hurricane, Ahead);
		else if (Name == TEXT("crescent")) TryCombo(EDodgeCombo::Crescent, Ahead);
		else if (Name == TEXT("butterfly")) TryCombo(EDodgeCombo::Butterfly, Ahead);
		else if (Name == TEXT("flipkick")) TryCombo(EDodgeCombo::FlipKick, Ahead);
		else if (Name == TEXT("hopback")) TryCombo(EDodgeCombo::HopBack, -Ahead);
		else if (Name == TEXT("kick")) { GiveKickBack(1, 5.f); UseKickBack(GetActorLocation() + FVector(-300.f, 0.f, 0.f)); }
		else if (Name == TEXT("hit")) ShowcaseHit(-Ahead * 1800.f, false);
		else if (Name == TEXT("death")) ShowcaseHit(Ahead * 1800.f, true);
		else if (Name == TEXT("nearmiss")) TryCorkscrew(Ahead);
		else if (Name == TEXT("slipr")) TrySlip(GetActorRightVector());
		else if (Name == TEXT("slipl")) TrySlip(-GetActorRightVector());
		else if (Name == TEXT("retreat")) TrySlip(-Ahead);
		else if (Name == TEXT("taunt")) TryTaunt();
		else if (Name == TEXT("flipuppercut")) TryCombo(EDodgeCombo::FlipUppercut, -Ahead);
		else if (Name == TEXT("bicycle")) TryCombo(EDodgeCombo::BicycleKick, Ahead);
		else if (Name == TEXT("spinback")) TryCombo(EDodgeCombo::SpinBackKick, Ahead);
		else if (Name == TEXT("hardland")) JumpOrFlip(FVector::ZeroVector); // Then the aerial backflip at the top (below).
		else if (Name == TEXT("flinch"))
		{
			const FVector From = GetActorLocation() + GetActorForwardVector() * 200.f + FVector(0.f, 0.f, 60.f);
			ReactToBlow(GetActorLocation() + GetActorForwardVector() * 15.f + FVector(0.f, 0.f, 60.f), -GetActorForwardVector(), 0.25f);
			PlayFlinch(From);
		}
		else if (Name == TEXT("bow")) PlayBow();
		else if (Name == TEXT("standswayl") || Name == TEXT("standholdl")) TryStandDodge(EDodgeStand::SwayLeft);
		else if (Name == TEXT("standswayr")) TryStandDodge(EDodgeStand::SwayRight);
		else if (Name == TEXT("standglidel")) TryStandDodge(EDodgeStand::GlideLeft, true);
		else if (Name == TEXT("standglider")) TryStandDodge(EDodgeStand::GlideRight, true);
		else if (Name == TEXT("standlean") || Name == TEXT("standchain")) TryStandDodge(EDodgeStand::LeanBack);
		else if (Name == TEXT("standduck")) TryStandDodge(EDodgeStand::Duck);
		else if (Name == TEXT("standhop")) TryStandDodge(EDodgeStand::Hop);
		else if (Name == TEXT("standweave")) TryStandDodge(EDodgeStand::LowWeave);
		else if (Name.StartsWith(TEXT("standauto-")))
		{
			// A weapon at the body at its own height and speed, 0.6 s out (the slow fuma 1 s); the auto-pick reads it (below).
			const FString Weapon = Name.Mid(10);
			EDodgeProjectileType Type = EDodgeProjectileType::Kunai;
			float Height = 150.f;
			float Offset = 0.f;
			FVector From = GetActorForwardVector();
			if (Weapon == TEXT("kunaiback")) { From = -From; }
			if (Weapon.StartsWith(TEXT("shuriken"))) { Type = EDodgeProjectileType::Shuriken; Height = 120.f; }
			if (Weapon == TEXT("shurikenside")) { Offset = 55.f; }
			if (Weapon == TEXT("skimmer")) { Type = EDodgeProjectileType::Skimmer; Height = 30.f; }
			if (Weapon == TEXT("fuma")) { Type = EDodgeProjectileType::Fuma; Height = 95.f; }
			const FVector Floor = GetFeetLocation() - FVector(0.f, 0.f, 6.f);
			const FVector Target = Floor + FVector(0.f, 0.f, Height) + GetActorRightVector() * Offset;
			const float Speed = ADodgeProjectile::GetBaseSpeed(Type);
			const FVector Start = Target + From * Speed * (Type == EDodgeProjectileType::Fuma ? 1.f : 0.6f);
			if (ADodgeProjectile* Shot = GetWorld()->SpawnActor<ADodgeProjectile>(ADodgeProjectile::StaticClass(), Start, FRotator::ZeroRotator))
			{
				Shot->Launch(Type, (Target - Start).GetSafeNormal() * Speed);
			}
		}
		else if (Name.StartsWith(TEXT("clip-")))
		{
			TArray<FString> Bits;
			Name.ParseIntoArray(Bits, TEXT("-"));
			const FString Path = FString::Printf(TEXT("/Game/Dodge/Animations/%s.%s"), *Bits[1], *Bits[1]);
			if (UAnimSequenceBase* Clip = LoadObject<UAnimSequenceBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				PlayMoveClip(Clip, 1.f, 0.f, 0.1f, 0.2f);
			}
			UE_LOG(LogTemp, Display, TEXT("DodgeAnimLab: raw clip %s %s"), *Path, *FString(LoadObject<UAnimSequenceBase>(nullptr, *Path) ? TEXT("playing") : TEXT("MISSING")));
		}
		else if (Name == TEXT("victory")) PlayVictoryPose();
		else if (Name == TEXT("perfect"))
		{
			// Duck under a shuriken thrown straight at the head: it skims over the ducked body.
			TryEscape();
			if (ADodgeProjectile* Shot = GetWorld()->SpawnActor<ADodgeProjectile>(ADodgeProjectile::StaticClass(),
				FVector(GetActorLocation().X - 1000.f, GetActorLocation().Y + 10.f, DodgeArena::FloorTopZ + 128.f), FRotator::ZeroRotator))
			{
				Shot->Launch(EDodgeProjectileType::Shuriken, FVector(2400.f, 0.f, 0.f));
			}
		}
	}
	// The controller cancels a jump whose button is not held (no one holds it in the lab), so jump by hand.
	// Standing dodges: the button held through the item (the stance squares up), the sway held into a glide, the
	// chain's next dodges pressed while the last is still committed, and the auto-pick pressed as a weapon nears.
	if (Name.StartsWith(TEXT("stand")) && T > -0.5f)
	{
		HoldStandMode();
		if (Name == TEXT("standholdl") && T >= 0.f && T < 0.75f)
		{
			SteerGlide(true);
		}
		if (Name == TEXT("standchain") && Crossed(0.3f)) TryStandDodge(EDodgeStand::SwayRight);
		if (Name == TEXT("standchain") && Crossed(0.6f)) TryStandDodge(EDodgeStand::Duck);
		if (Name == TEXT("standchain") && Crossed(1.1f)) TryStandDodge(EDodgeStand::SwayLeft);
		if (Name.StartsWith(TEXT("standauto-")) && Crossed(Name == TEXT("standauto-fuma") ? 0.25f : 0.3f))
		{
			const bool bPicked = TryStandDodgeAuto();
			UE_LOG(LogTemp, Display, TEXT("DodgeAnimLab: %s auto-pick %s: %s"), *Name, bPicked ? TEXT("started") : TEXT("NOTHING"),
				GetStandName(GetCurrentStand()));
		}
	}
	if (IsStandDodging() && Name.StartsWith(TEXT("stand")) && Lab.Frame % 3 == 0)
	{
		UE_LOG(LogTemp, Display, TEXT("DodgeAnimLab: %s t %.2f %s travel %.0f yaw %.0f"), *Name, T, GetStandName(GetCurrentStand()),
			GetStandTravel(), GetActorRotation().Yaw);
	}

	// The skates: a slide carved round the circle, a roll, and a hockey stop on the stand button.
	if (Crossed(1.f) && Name == TEXT("skateslide")) TrySlide(GetVelocity().GetSafeNormal2D());
	if (Crossed(1.f) && Name == TEXT("skateroll")) TryRoll(GetVelocity().GetSafeNormal2D());
	if (Name == TEXT("skatestop") && T > 1.4f && T < 2.6f)
	{
		HoldStandMode();
	}
	if (Name.StartsWith(TEXT("skate")) && Lab.Frame % 6 == 0 && T >= 0.f)
	{
		UE_LOG(LogTemp, Display, TEXT("DodgeAnimLab: %s t %.2f speed %.0f skating %d lean %.1f tuck %.1f"), *Name, T,
			GetVelocity().Size2D(), IsSkating() ? 1 : 0, LeanRoll, SkateTuck);
	}

	if (Crossed(0.38f) && Name == TEXT("hardland"))
	{
		TryFlick(-Ahead);
	}
	if (Crossed(0.04f) && (Name == TEXT("jump") || Name == TEXT("flip") || Name == TEXT("backflip") || Name == TEXT("hardland"))
		&& !GetCharacterMovement()->IsFalling())
	{
		LaunchCharacter(FVector(0.f, 0.f, GetCharacterMovement()->JumpZVelocity), false, true);
	}
	if (LabNinja && Name == TEXT("ninja") && Crossed(0.2f))
	{
		LabNinja->ChargeShot(EDodgeProjectileType::Shuriken, 1.f, 1.2f);
	}
	if (LabNinja && Name == TEXT("smoke") && Crossed(0.3f))
	{
		LabNinja->Stun(2.4f);
	}
	if (LabNinja && Name == TEXT("ninjalook") && T > 0.f)
	{
		// Run across in front of the ninja and back: its eyes, then its body, should follow.
		const FVector Across = FVector::CrossProduct(FVector::UpVector, (-LabNinja->GetActorLocation()).GetSafeNormal2D());
		AddMovementInput(T < 1.4f ? Across : -Across, 1.f);
	}
	if (Crossed(0.3f) && Name == TEXT("flip"))
	{
		JumpOrFlip(Ahead);
	}
	if (Crossed(0.3f) && Name == TEXT("backflip"))
	{
		JumpOrFlip(FVector::ZeroVector);
	}
	// Body-hit checks: shuriken across the body along +X. Each logs "weapon touched the body" or not.
	//   bodychest  straight through the chest              -> touches
	//   bodygraze  45 cm in front of the chest, at waist   -> misses (the old capsule caught it)
	//   bodyshin   through the shins                       -> touches
	//   bodyflip   waist height, under a front flip        -> misses, ideally bullet time
	//   bodyshield chest, with the shield up               -> touches the bubble (shield)
	if (Name.StartsWith(TEXT("body")))
	{
		const float Floor = DodgeArena::FloorTopZ;
		if (Crossed(0.f))
		{
			SetGodMode(true);
			ShieldRemaining = 0.f;
			if (Name == TEXT("bodyflip"))
			{
				JumpOrFlip(Ahead);
			}
			if (Name.StartsWith(TEXT("bodyroll")))
			{
				TryRoll(Ahead);
			}
			if (Name.StartsWith(TEXT("bodyslide")))
			{
				TrySlide(Ahead);
			}
			if (Name == TEXT("bodyshield"))
			{
				GiveShield(3.f);
			}
		}
		if (Crossed(0.04f) && Name == TEXT("bodyflip") && !GetCharacterMovement()->IsFalling())
		{
			LaunchCharacter(FVector(0.f, 0.f, GetCharacterMovement()->JumpZVelocity), false, true);
		}
		if (Crossed(0.3f) && Name == TEXT("bodyflip"))
		{
			JumpOrFlip(Ahead);
		}
		// bodyroll2 / bodyslide2 etc: the weapon reaches him later in the move (0.2, 0.35, 0.5 s in for 1, 2, 3).
		const bool bLow = Name.StartsWith(TEXT("bodyroll")) || Name.StartsWith(TEXT("bodyslide"));
		const int32 Variant = bLow ? FCString::Atoi(*Name.Right(1)) : 0;
		float LaunchAt = Name == TEXT("bodyflip") ? 0.12f : 0.05f;
		if (Variant > 0)
		{
			LaunchAt = 0.05f + 0.15f * Variant - 500.f / 1800.f;
		}
		if (Crossed(LaunchAt))
		{
			float Up = 140.f, Side = 0.f;
			if (Name == TEXT("bodygraze")) { Up = 100.f; Side = 45.f; }
			if (Name == TEXT("bodyshin")) { Up = 30.f; }
			if (Name == TEXT("bodyflip")) { Up = 95.f; Side = 140.f; }
			float Back = 900.f;
			if (bLow)
			{
				// Aimed at where he will be, at a real flight height: kunai 150, shuriken 120 (the "k" variants are kunai).
				Back = 500.f;
				Up = Name.Contains(TEXT("k")) && !Name.StartsWith(TEXT("bodyk")) ? 150.f : 120.f;
				Side = GetVelocity().Y * (Back / 1800.f) * (Variant > 1 ? 1.15f : 1.f);
			}
			UE_LOG(LogTemp, Display, TEXT("DodgeAnimLab: %s shuriken thrown"), *Name);
			if (ADodgeProjectile* Shot = GetWorld()->SpawnActor<ADodgeProjectile>(ADodgeProjectile::StaticClass(),
				FVector(GetActorLocation().X - Back, GetActorLocation().Y + Side, Floor + Up), FRotator::ZeroRotator))
			{
				Shot->Launch(EDodgeProjectileType::Shuriken, FVector(1800.f, 0.f, 0.f));
			}
		}
	}

	// ---- Hit reactions (feel pass) ----------------------------------------------------------------------------
	// A real hit (not god mode) at one part of the body, from one side, with the contact point a weapon would give.
	//   hitchest / hitshoulderl / hitshoulderr / hithead   from the front (the weapon travels toward his back)
	//   hitback                                            from behind
	//   hitsidel / hitsider                                from his left / right side
	//   hitshinl / hitthighr                               the left shin from the front, the right thigh from the side
	//   hitshield                                          the chest from the front, with the shield up (the flinch)
	//   hitfatal                                           the chest from the front, the last life (not in the default list)
	if (Name.StartsWith(TEXT("hit")) && Name != TEXT("hit"))
	{
		const FVector Forward = GetActorForwardVector();
		const FVector Right = GetActorRightVector();
		const USkeletalMeshComponent* Manny = GetMesh();
		auto BoneAt = [Manny](const TCHAR* Bone) { return Manny->GetBoneLocation(FName(Bone)); };
		if (Crossed(-0.6f) && Lab.Camera == TEXT("close"))
		{
			// -DodgeLabCam=close: a tight side-on view of the body, to see what the blow does to it.
			SetCameraAngle(-4.f, 0.f);
			SetCameraDistance(430.f, false);
		}
		if (Crossed(0.f))
		{
			FVector Contact = BoneAt(TEXT("spine_05")) + Forward * 14.f;
			FVector Travel = -Forward;
			if (Name == TEXT("hitshoulderl")) { Contact = BoneAt(TEXT("upperarm_l")) + Forward * 8.f; }
			if (Name == TEXT("hitshoulderr")) { Contact = BoneAt(TEXT("upperarm_r")) + Forward * 8.f; }
			if (Name == TEXT("hithead")) { Contact = BoneAt(TEXT("head")) + Forward * 10.f + FVector(0.f, 0.f, 6.f); }
			if (Name == TEXT("hitback")) { Contact = BoneAt(TEXT("spine_03")) - Forward * 14.f; Travel = Forward; }
			if (Name == TEXT("hitsidel")) { Contact = BoneAt(TEXT("spine_04")) - Right * 15.f; Travel = Right; }
			if (Name == TEXT("hitsider")) { Contact = BoneAt(TEXT("spine_04")) + Right * 15.f; Travel = -Right; }
			if (Name == TEXT("hitshinl")) { Contact = (BoneAt(TEXT("calf_l")) + BoneAt(TEXT("foot_l"))) * 0.5f + Forward * 7.f; }
			if (Name == TEXT("hitthighr")) { Contact = (BoneAt(TEXT("thigh_r")) + BoneAt(TEXT("calf_r"))) * 0.5f + Right * 9.f; Travel = -Right; }
			Lives = MaxLives;
			ShieldRemaining = 0.f;
			if (Name == TEXT("hitshield"))
			{
				GiveShield(3.f);
			}
			UE_LOG(LogTemp, Display, TEXT("DodgeAnimLab: %s at %.0f cm up"), *Name, Contact.Z - GetFeetLocation().Z);
			SetHitContact(Contact);
			ShowcaseHit(Travel * 1800.f, Name == TEXT("hitfatal"));
		}
		if (UDodgeRetargetAnimInstance* Reaction = Skin ? Cast<UDodgeRetargetAnimInstance>(Skin->GetAnimInstance()) : nullptr)
		{
			if (Lab.Frame % 3 == 0 && T >= 0.f && T < 1.2f)
			{
				UE_LOG(LogTemp, Display, TEXT("DodgeAnimLab: %s t %.2f react %.1f deg"), *Name, T,
					Reaction->GetHitReactionDegrees());
			}
		}
	}
	// foley (not in the default list): five big moves in a row, then rest, to check (with -DodgeLogFoley) that the
	// clothes swish at each start and peak, effort comes now and then, and the panting builds and then fades.
	if (Name == TEXT("foley"))
	{
		if (Crossed(0.f)) TryCombo(EDodgeCombo::Hurricane, Ahead);
		if (Crossed(1.4f)) TryFlick(-Ahead);
		if (Crossed(2.8f)) TryCorkscrew(Ahead);
		if (Crossed(4.0f)) TryCartwheel(-Ahead);
		if (Crossed(5.2f)) TryCombo(EDodgeCombo::Crescent, Ahead);
		if (Crossed(6.4f)) TryRoll(-Ahead);
	}
	// ---- end hit reactions ----

	if (Crossed(0.05f) && Name == TEXT("nearmiss"))
	{
		// A shuriken across the body's path at waist height, from the camera's side, just under the leap.
		if (ADodgeProjectile* Shot = GetWorld()->SpawnActor<ADodgeProjectile>(ADodgeProjectile::StaticClass(),
			GetActorLocation() + FVector(-900.f, 170.f, -40.f), FRotator::ZeroRotator))
		{
			Shot->Launch(EDodgeProjectileType::Shuriken, FVector(1800.f, 0.f, 0.f));
		}
	}

	// Shots from just before the move to the end of the item, every Stride frames.
	if (T >= -0.2f)
	{
		FString Shot;
		if (Lab.Frame % Lab.Stride == 0)
		{
			Shot = FString::Printf(TEXT("%s_%03d"), *Name, Lab.Frame / Lab.Stride);
			PlayerController->ConsoleCommand(FString::Printf(TEXT("HighResShot 1 filename=%s/%s.png"), *Lab.Dir, *Shot));
		}
		++Lab.Frame;
		const FVector At = GetActorLocation();
		const FVector Velocity = GetVelocity();
		const FVector FootL = GetMesh()->GetSocketLocation(TEXT("foot_l"));
		const FVector FootR = GetMesh()->GetSocketLocation(TEXT("foot_r"));
		const FVector Pelvis = GetMesh()->GetSocketLocation(TEXT("pelvis"));
		Lab.Csv += FString::Printf(TEXT("%s,%.3f,%s,%d,%d,%.1f,%.1f,%.1f,%.0f,%.0f,%.0f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f\n"),
			*Name, T, *Shot, static_cast<int32>(CurrentMove), GetCharacterMovement()->IsFalling() ? 1 : 0,
			At.X, At.Y, At.Z, Velocity.X, Velocity.Y, Velocity.Z, GetActorRotation().Yaw,
			FootL.X, FootL.Y, FootL.Z, FootR.X, FootR.Y, FootR.Z, Pelvis.Z);
	}
	else
	{
		Lab.Frame = 0;
	}
}

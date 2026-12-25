#include "DodgeCharacter.h"
#include "DodgeAutopilot.h"

#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "DodgePlayerController.h"
#include "DodgeSettings.h"
#include "DodgeProjectile.h"
#include "DodgeIcicle.h"
#include "DodgeLauncher.h"
#include "DodgePowerFX.h"
#include "EngineUtils.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "TimerManager.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DodgeRetargetAnimInstance.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "DodgePlayerOutfit.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Height of the mannequin's hips above its feet. Flips and rolls turn the body about this point. */
	constexpr float HipHeight = 96.f;
	const FName MoveSlot(TEXT("DefaultSlot"));

	/**
	 * Where each airborne clip leaves the floor and lands again, in seconds of the clip (read from its feet: the
	 * lowest foot rises past 20 cm, and comes back down to the floor). The clip is played so that its landing frame
	 * meets the real landing, however long the leap lasts, and its landing (the knees taking the weight) then plays
	 * on the floor.
	 */
	struct FClipFlight
	{
		const TCHAR* Name;
		float TakeOff;
		float TouchDown;
	};
	const FClipFlight ClipFlights[] = {
		{ TEXT("A_Dodge_Flip"),        0.10f, 0.95f },
		{ TEXT("A_Dodge_BackFlip"),    0.10f, 0.71f },
		{ TEXT("A_Dodge_Corkscrew"),   0.08f, 0.42f },
		{ TEXT("A_Dodge_TwistFlip"),   0.09f, 0.88f },
		{ TEXT("A_Dodge_StylishFlip"), 0.00f, 1.22f },
		{ TEXT("A_Dodge_Aerial"),      1.05f, 1.54f },
		{ TEXT("A_Dodge_Crescent"),    0.18f, 0.745f },
		{ TEXT("A_Dodge_FlipKick"),    0.19f, 1.09f },
		{ TEXT("A_Dodge_Hurricane"),   0.00f, 1.00f },
		// The backflip of "Back Flip To Uppercut" (window 1.3 to 3.42 s); after the touchdown he charges and punches.
		{ TEXT("A_Dodge_FlipUppercut"), 0.22f, 0.78f },
		// The standing tuck hop ("Jumping In Place", window 0.45 to 1.45 s): off the floor, knees up, down again.
		{ TEXT("A_Dodge_TuckHop"),     0.12f, 0.68f },
	};
	const FClipFlight* FindClipFlight(const UAnimSequenceBase* Clip)
	{
		if (!Clip)
		{
			return nullptr;
		}
		const FString Name = Clip->GetName();
		for (const FClipFlight& Flight : ClipFlights)
		{
			if (Name == Flight.Name)
			{
				return &Flight;
			}
		}
		return nullptr;
	}
	/** How far an airborne clip may be slowed or sped up to fit its leap: beyond this it would look floaty or frantic. */
	constexpr float MinAirRate = 0.5f;
	constexpr float MaxAirRate = 2.2f;
	/** How fast the landing (after the clip's touchdown frame) plays on the floor. */
	constexpr float LandingTailRate = 1.1f;
	/**
	 * A clip's drift (import report: cm in the mannequin's mesh space, X to the body's LEFT, Y forward; the mesh is
	 * turned -90 in the actor) as a world direction and distance, for a body facing Forward.
	 */
	FVector MeshDriftToWorld(const FVector& Forward, const FVector2D& Drift)
	{
		const FVector Ahead = Forward.GetSafeNormal2D();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Ahead);
		return -Right * Drift.X + Ahead * Drift.Y;
	}
	/** The moves with a variant (ADodgeCharacter::PickVariant), one bit each. */
	enum EVariantSlot : int32 { AirFlipSlot, FrontSomersaultSlot, BackSomersaultSlot, SideFlickSlot, SlideVariantSlot };
	/** A weapon passing this close (cm, surface to surface) while mid-move is a perfect dodge. */
	constexpr float PerfectDodgeGap = 45.f; // Same as the score's PerfectGap, so a perfect dodge is perfect everywhere.
}

ADodgeCharacter::ADodgeCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// Standard size for the UE5 mannequin: 84 cm wide, 192 cm tall.
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);

	// The character turns to face where it moves; the camera does not turn with it.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	Move->RotationRate = FRotator(0.f, 900.f, 0.f);
	Move->MaxWalkSpeed = 750.f;
	Move->MaxAcceleration = 4000.f;
	Move->BrakingDecelerationWalking = 4000.f;
	Move->GroundFriction = 8.f;
	Move->JumpZVelocity = 650.f;
	Move->GravityScale = 1.6f;
	Move->AirControl = 0.6f;
	// Rolling and sliding use crouching to make the capsule short.
	Move->GetNavAgentPropertiesRef().bCanCrouch = true;
	Move->SetCrouchedHalfHeight(LowHalfHeight);
	Move->MaxWalkSpeedCrouched = 300.f;

	// The mannequin and its animation blueprint, copied from the engine's Third Person template.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MannyMesh(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	static ConstructorHelpers::FClassFinder<UAnimInstance> MannyAnimation(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed"));
	static ConstructorHelpers::FObjectFinder<UAnimSequenceBase> FallPose(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jump/MM_Fall_Loop.MM_Fall_Loop"));

	USkeletalMeshComponent* Body = GetMesh();
	if (MannyMesh.Succeeded())
	{
		Body->SetSkeletalMeshAsset(MannyMesh.Object);
	}
	if (MannyAnimation.Succeeded())
	{
		Body->SetAnimInstanceClass(MannyAnimation.Class);
	}
	// The mesh's origin is at its feet and it faces +Y, so drop it to the capsule's base and turn it to face +X.
	Body->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -96.f), FRotator(0.f, -90.f, 0.f));
	Body->SetCollisionProfileName(TEXT("CharacterMesh"));
	GroundMovePose = FallPose.Object;

	// The mannequin does all the animating but is never drawn; the character on top of it copies its pose.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> PlayerMesh(TEXT("/Game/Dodge/Player/SK_Player.SK_Player"));
	Skin = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Skin"));
	Skin->SetupAttachment(Body);
	Skin->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Skin->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	Skin->SetAnimInstanceClass(UDodgeRetargetAnimInstance::StaticClass());
	if (PlayerMesh.Succeeded())
	{
		Skin->SetSkeletalMeshAsset(PlayerMesh.Object);
		Body->SetHiddenInGame(true);
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}
	// James's ninja-trial gi is in SK_Player itself (Tools/make_player_outfit.py); only the headband's two long
	// tails move on their own. They switch themselves off on a mesh without the outfit.
	HeadbandTails = CreateDefaultSubobject<UDodgeHeadbandTails>(TEXT("HeadbandTails"));
	HeadbandTails->SetupAttachment(Skin);

	// The shield power-up's bubble, hidden until it is picked up.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	ShieldBubble = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShieldBubble"));
	ShieldBubble->SetupAttachment(RootComponent);
	ShieldBubble->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShieldBubble->SetCastShadow(false);
	ShieldBubble->SetRelativeScale3D(FVector(2.3f));
	ShieldBubble->SetHiddenInGame(true);
	if (SphereMesh.Succeeded())
	{
		ShieldBubble->SetStaticMesh(SphereMesh.Object);
	}

	// High, angled camera so you can see what is coming from every side.
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->SetUsingAbsoluteRotation(true);
	// Close and low enough that the moves read; arrows at the screen's edge warn of throws from off-screen.
	CameraBoom->SetRelativeRotation(FRotator(CameraPitch, 0.f, 0.f));
	CameraBoom->TargetArmLength = CameraArm;
	CameraBoom->bDoCollisionTest = false;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 6.f;
	// The settings page in the pause menu previews camera styles live, so the arm must keep updating while paused.
	CameraBoom->PrimaryComponentTick.bTickEvenWhenPaused = true;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	Camera->bUsePawnControlRotation = false;
	Camera->FieldOfView = CameraFOV;
}

void ADodgeCharacter::BeginPlay()
{
	Super::BeginPlay();
	// The character copies the mannequin's finished pose, so it must update after it.
	Skin->AddTickPrerequisiteComponent(GetMesh());

	// The template's animation blueprint ends with a foot-IK control rig (CR_Mannequin_FootIK). The arena floor is
	// flat, so it adds nothing, and on low moves (duck, roll, slide) it bends the legs and lifts or sinks the feet.
	// Its node is turned off here by setting its Alpha to 0 (Blueprints cannot be edited from code).
	if (UAnimInstance* MannyAnimation = GetMesh()->GetAnimInstance())
	{
		for (TFieldIterator<FStructProperty> It(MannyAnimation->GetClass()); It; ++It)
		{
			if (!It->Struct->GetName().Contains(TEXT("AnimNode_ControlRig")))
			{
				continue;
			}
			void* Node = It->ContainerPtrToValuePtr<void>(MannyAnimation);
			if (FNumericProperty* Alpha = CastField<FNumericProperty>(It->Struct->FindPropertyByName(TEXT("Alpha"))))
			{
				Alpha->SetFloatingPointPropertyValue(Alpha->ContainerPtrToValuePtr<void>(Node), 0.0);
				UE_LOG(LogTemp, Display, TEXT("Dodge: foot IK node %s turned off"), *It->GetName());
			}
		}
	}

	Lives = MaxLives;

	// Real move animations are optional: add them at these paths and they replace the code-driven moves.
	auto LoadOptional = [](const TCHAR* Path) -> UAnimSequenceBase*
	{
		return LoadObject<UAnimSequenceBase>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	};
	if (!FlipAnimation)
	{
		FlipAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_Flip.A_Dodge_Flip"));
	}
	if (!RollAnimation)
	{
		RollAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_Roll.A_Dodge_Roll"));
	}
	if (!SlideAnimation)
	{
		SlideAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_Slide.A_Dodge_Slide"));
	}
	if (!BackFlipAnimation)
	{
		BackFlipAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_BackFlip.A_Dodge_BackFlip"));
	}
	if (!CorkscrewAnimation)
	{
		CorkscrewAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_Corkscrew.A_Dodge_Corkscrew"));
	}
	if (!CartwheelAnimation)
	{
		CartwheelAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_Cartwheel.A_Dodge_Cartwheel"));
	}
	// Measured 23 Dec 2026 (the hands planted on the floor slide toward mesh -X, so the body travels +X, which is the
	// mannequin's LEFT): Mixamo's "macaco" (A) goes to the left, its mirror (B) to the right.
	if (!SideFlipRightAnimation)
	{
		SideFlipRightAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_SideFlipB.A_Dodge_SideFlipB"));
	}
	if (!SideFlipLeftAnimation)
	{
		SideFlipLeftAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_SideFlipA.A_Dodge_SideFlipA"));
	}
	if (!TwistFlipAnimation)
	{
		TwistFlipAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_TwistFlip.A_Dodge_TwistFlip"));
	}
	if (!AerialBackFlipAnimation)
	{
		AerialBackFlipAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_StylishFlip.A_Dodge_StylishFlip"));
	}
	if (!AerialEvadeAnimation)
	{
		AerialEvadeAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_Aerial.A_Dodge_Aerial"));
	}
	if (!EscapeAnimation)
	{
		EscapeAnimation = LoadOptional(TEXT("/Game/Dodge/Animations/A_Dodge_EscapeA.A_Dodge_EscapeA"));
	}
	// Hit reactions and death falls, in the order front, back, left, right (the drift tables below match).
	HitAnimations.Reset();
	DeathAnimations.Reset();
	for (const TCHAR* Side : { TEXT("Front"), TEXT("Back"), TEXT("Left"), TEXT("Right") })
	{
		HitAnimations.Add(LoadOptional(*FString::Printf(TEXT("/Game/Dodge/Animations/A_Dodge_Hit%s.A_Dodge_Hit%s"), Side, Side)));
	}
	for (const TCHAR* Side : { TEXT("Backward"), TEXT("Forward"), TEXT("Left"), TEXT("Right") })
	{
		DeathAnimations.Add(LoadOptional(*FString::Printf(TEXT("/Game/Dodge/Animations/A_Dodge_Death%s.A_Dodge_Death%s"), Side, Side)));
	}
	ComboAnimations.Reset();
	// In EDodgeCombo order.
	for (const TCHAR* Clip : { TEXT("Hurricane"), TEXT("Crescent"), TEXT("ButterflyKick"), TEXT("FlipKick"), TEXT("HopBack"),
		TEXT("FlipUppercut"), TEXT("BicycleKick"), TEXT("SpinBackKick"), TEXT("Taunt") })
	{
		ComboAnimations.Add(LoadOptional(*FString::Printf(TEXT("/Game/Dodge/Animations/A_Dodge_%s.A_Dodge_%s"), Clip, Clip)));
	}
	check(ComboAnimations.Num() == static_cast<int32>(EDodgeCombo::Count));
	// The clips added on 23 Dec 2026 (see Tools/import_mixamo.py). Any that is missing leaves its moment as it was.
	auto LoadClip = [&LoadOptional](TObjectPtr<UAnimSequenceBase>& Into, const TCHAR* Name)
	{
		if (!Into)
		{
			Into = LoadOptional(*FString::Printf(TEXT("/Game/Dodge/Animations/%s.%s"), Name, Name));
		}
	};
	LoadClip(SlipRightAnimation, TEXT("A_Dodge_SlipRight"));
	LoadClip(SlipLeftAnimation, TEXT("A_Dodge_SlipLeft"));
	LoadClip(RetreatAnimation, TEXT("A_Dodge_Retreat"));
	LoadClip(HardLandingAnimation, TEXT("A_Dodge_HardLanding"));
	LoadClip(StanceAnimation, TEXT("A_Dodge_MmaIdle"));
	LoadClip(FlinchAnimation, TEXT("A_Dodge_Flinch"));
	LoadClip(BowAnimation, TEXT("A_Dodge_Bow"));
	LoadClip(VictoryAnimation, TEXT("A_Dodge_Victory"));
	// The standing dodges, in EDodgeStand order: the sways reuse the slips, both glides the moonwalk.
	StandAnimations.Reset();
	for (const TCHAR* Clip : { TEXT("SlipLeft"), TEXT("SlipRight"), TEXT("MoonwalkWalk"), TEXT("MoonwalkWalk"), TEXT("LeanBack"),
		TEXT("BobWeave"), TEXT("TuckHop"), TEXT("Esquiva3") })
	{
		StandAnimations.Add(LoadOptional(*FString::Printf(TEXT("/Game/Dodge/Animations/A_Dodge_%s.A_Dodge_%s"), Clip, Clip)));
	}
	check(StandAnimations.Num() == static_cast<int32>(EDodgeStand::Count));

	// Hits are tested on the mannequin's pose (GetBodyParts): rebuild the parts whenever its bones have moved, and make
	// every weapon tick after the pose, so it tests this frame's body rather than the last one's.
	BoneFinalizedHandle = GetMesh()->RegisterOnBoneTransformsFinalizedDelegate(
		FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateWeakLambda(this, [this]() { bBodyPoseChanged = true; }));
	for (TActorIterator<ADodgeProjectile> It(GetWorld()); It; ++It)
	{
		TickAfterPose(*It);
	}
	for (TActorIterator<ADodgeIcicle> It(GetWorld()); It; ++It)
	{
		TickAfterPose(*It);
	}
	ActorSpawnedHandle = GetWorld()->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateWeakLambda(this, [this](AActor* Spawned)
	{
		if (Cast<ADodgeProjectile>(Spawned) || Cast<ADodgeIcicle>(Spawned))
		{
			TickAfterPose(Spawned);
		}
	}));
	if (UMaterialInterface* Energy = DodgeFX::EnergyMaterial())
	{
		// An energy shell: a bright cyan rim round James, clear where you look through it.
		ShieldMaterial = UMaterialInstanceDynamic::Create(Energy, this);
		ShieldMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.25f, 0.8f, 1.f));
		ShieldMaterial->SetScalarParameterValue(TEXT("Glow"), 0.45f);
		ShieldMaterial->SetScalarParameterValue(TEXT("Fade"), 1.f);
		ShieldMaterial->SetScalarParameterValue(TEXT("RimPower"), 3.5f);
		ShieldMaterial->SetScalarParameterValue(TEXT("Core"), 0.02f);
		ShieldBubble->SetMaterial(0, ShieldMaterial);
	}
	auto Kind = [](const UAnimSequenceBase* Animation) { return Animation ? TEXT("real") : TEXT("procedural"); };
	UE_LOG(LogTemp, Display, TEXT("Dodge move animations: flip %s, roll %s, slide %s, backflip %s, corkscrew %s, cartwheel %s"),
		Kind(FlipAnimation), Kind(RollAnimation), Kind(SlideAnimation), Kind(BackFlipAnimation), Kind(CorkscrewAnimation),
		Kind(CartwheelAnimation));

	DefaultMaxAcceleration = GetCharacterMovement()->MaxAcceleration;
	DefaultMaxWalkSpeed = GetCharacterMovement()->MaxWalkSpeed;
	DefaultMaxWalkSpeedCrouched = GetCharacterMovement()->MaxWalkSpeedCrouched;

	// Character select (DodgeCharacterHero.cpp): the new acrobatics, then the hero picked for this session.
	LoadHeroClips();
	ApplyHero(DodgeHero::GetSession(this));

	// The score that builds with the waves (DodgeMusic.cpp).
	StartMusic();
}

FVector ADodgeCharacter::GetFeetLocation() const
{
	return GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 6.f);
}

// ---- Camera (settings + menus work: styles, shake strength, FOV offset, the title drift) ----------------

void ADodgeCharacter::SetCameraAngle(float Pitch, float Yaw)
{
	CameraPitch = Pitch;
	CameraYaw = Yaw;
	bCameraManual = true;
}

void ADodgeCharacter::SetCameraDistance(float Distance, bool bUseLag)
{
	CameraArm = Distance;
	CameraBoom->bEnableCameraLag = bUseLag;
	bCameraManual = true;
}

void ADodgeCharacter::ApplyCameraStyle(const FDodgeCameraStyleInfo& Style)
{
	CameraPitch = Style.Pitch;
	CameraArm = Style.Arm;
	CameraFOV = Style.FOV;
	CameraYaw = Style.Yaw;
	StyleMovePush = Style.MovePush;
	StyleDodgePush = Style.DodgePush;
	StyleLead = Style.Lead;
	StyleAimHeight = Style.AimHeight;
	StyleSide = Style.Side;
	CameraBoom->bEnableCameraLag = true;
	bCameraManual = false;
}

void ADodgeCharacter::TickCameraWhilePaused(float RealDeltaSeconds)
{
	if (const UWorld* World = GetWorld(); World && World->IsPaused())
	{
		UpdateCamera(RealDeltaSeconds);
	}
}

void ADodgeCharacter::AddCameraTrauma(float Amount)
{
	// The player's shake strength (off, low, normal, high) scales every shake.
	Amount *= UDodgeSettingsSubsystem::GetShakeScale(this);
	CameraTrauma = FMath::Clamp(CameraTrauma + Amount, 0.f, 1.f);
}

void ADodgeCharacter::AddCameraKick(const FVector& WorldDirection, float Centimetres, float FOVDegrees)
{
	// Jolts follow the shake strength too (gently: the high setting does not make them wild).
	const float Strength = FMath::Min(UDodgeSettingsSubsystem::GetShakeScale(this), 1.3f);
	Centimetres *= Strength;
	FOVDegrees *= Strength;
	// An impulse on a critically damped spring (natural frequency 16/s): it peaks at about Centimetres after 60 ms
	// and settles within a quarter of a second. Worked out in the camera's own frame (X toward the player).
	const FVector Local = CameraBoom->GetSocketTransform(USpringArmComponent::SocketName).InverseTransformVectorNoScale(
		WorldDirection.GetSafeNormal());
	KickVelocity += Local * Centimetres * 43.5f;
	FOVKickVelocity += FOVDegrees * 43.5f;
}

void ADodgeCharacter::UpdateCamera(float RealDeltaSeconds)
{
	const float Delta = FMath::Min(RealDeltaSeconds, 0.05f);

	// The player's camera style, taken again whenever the settings change (unless a showcase or the lab holds the
	// camera, or the level-clear camera is swinging round).
	const FDodgeSettingsData& Settings = UDodgeSettingsSubsystem::Get(this);
	const int32 Revision = UDodgeSettingsSubsystem::GetRevision(this);
	if (Revision != AppliedSettingsRevision)
	{
		AppliedSettingsRevision = Revision;
		if (!bCameraManual && !bVictoryCamera)
		{
			ApplyCameraStyle(UDodgeSettingsSubsystem::GetCameraStyle(Settings.GetCameraStyle()));
		}
	}
	const float FOVOffset = bCameraManual || bVictoryCamera ? 0.f : static_cast<float>(Settings.FieldOfViewOffset);

	// A slight push-in through every move, and a strong one, lower and tighter, in a dodge moment.
	MoveCameraPush = FMath::FInterpTo(MoveCameraPush, IsPerformingMove() ? 1.f : 0.f, Delta, 3.f);
	float Push = StyleMovePush * MoveCameraPush;
	if (const ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
	{
		Push = FMath::Max(Push, StyleDodgePush * PlayerController->GetDodgeCamBlend());
	}
	DeathCamBlend = FMath::FInterpTo(DeathCamBlend, bDead ? 1.f : 0.f, Delta, 0.9f);

	// The title screen's drift: low and wide, the player off to the right of the menu, the view swaying slowly
	// across the courtyard. Eased in and out over a second and a half, so going to the menu or the settings glides.
	const bool bWantTitle = bTitleCamera && !bCameraManual && !bVictoryCamera && !bDead;
	TitleCamBlend = FMath::Clamp(TitleCamBlend + (bWantTitle ? Delta : -Delta) / 1.5f, 0.f, 1.f);
	if (TitleCamBlend > 0.f)
	{
		TitleCamClock += Delta;
	}
	else
	{
		TitleCamClock = 0.f;
	}
	const float Title = TitleCamBlend * TitleCamBlend * (3.f - 2.f * TitleCamBlend);
	const float Sway = FMath::Sin(TitleCamClock * (2.f * PI / 56.f) - 0.6f);
	// The hero select page (25 Dec 2026): in closer and still, the hero on the right of the screen, turning on the spot.
	PreviewCamBlend = FMath::Clamp(PreviewCamBlend + (bPreviewTurn && bWantTitle ? Delta : -Delta) / 0.8f, 0.f, 1.f);
	const float Close = PreviewCamBlend * PreviewCamBlend * (3.f - 2.f * PreviewCamBlend);
	const float TitlePitch = FMath::Lerp(-11.f - 3.f * FMath::Sin(TitleCamClock * (2.f * PI / 37.f)), -5.f, Close);
	const float TitleYaw = FMath::Lerp(-14.f + 20.f * Sway, -18.f, Close);
	const float TitleArm = FMath::Lerp(1380.f + 120.f * FMath::Sin(TitleCamClock * (2.f * PI / 43.f) + 1.1f), 860.f, Close);
	const float TitleFOV = FMath::Lerp(44.f, 38.f, Close);
	const float TitleSide = FMath::Lerp(-250.f, -100.f, Close);
	const float TitleAim = FMath::Lerp(150.f, 105.f, Close);

	const float Pitch = FMath::Lerp(CameraPitch * (1.f - 0.4f * Push) * (1.f - 0.3f * DeathCamBlend), TitlePitch, Title);
	const float Yaw = CameraYaw + FMath::FindDeltaAngleDegrees(CameraYaw, TitleYaw) * Title;
	CameraBoom->SetRelativeRotation(FRotator(Pitch, Yaw, 0.f));
	CameraBoom->SocketOffset = FVector(0.f, FMath::Lerp(StyleSide, TitleSide, Title), 0.f);

	// What the camera follows: a point over the feet, not the capsule. Crouching into a roll or slide no longer drops
	// the view, and in a leap it rises only part of the way, so the height of a flip reads on screen instead of the
	// whole arena bobbing under it.
	const float FeetZ = GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (!bCameraGroundValid)
	{
		CameraGroundZ = FeetZ;
		bCameraGroundValid = true;
	}
	else if (!GetCharacterMovement()->IsFalling() || FeetZ < CameraGroundZ)
	{
		CameraGroundZ = FMath::FInterpTo(CameraGroundZ, FeetZ, Delta, 12.f);
	}
	const float Rise = FMath::Max(0.f, FeetZ - CameraGroundZ);
	const float AimHeight = FMath::Lerp(StyleAimHeight, TitleAim, Title);
	// Pushed in (a dodge moment), the view is tight: follow more of the rise so a leap stays in frame.
	const float PushIn = FMath::Clamp(Push, 0.f, 1.f);
	const float RiseFollow = 0.45f + 0.55f * PushIn;
	// High in a leap, the push-in holds back a little so the whole body fits.
	const float ArmPush = Push * (1.f - 0.4f * FMath::Clamp(Rise / 200.f, 0.f, 1.f));
	CameraBoom->TargetArmLength = FMath::Lerp(CameraArm * (1.f - 0.5f * ArmPush) * (1.f - 0.28f * DeathCamBlend), TitleArm, Title);
	const float FollowZ = CameraGroundZ + AimHeight + 60.f * PushIn + RiseFollow * Rise + 0.3f * FMath::Max(0.f, Rise - 150.f);

	// With follow lag on, lead a little the way the player runs: the lag alone would leave them trailing behind the
	// middle of the screen, with less room to see what is ahead.
	FVector Lead = FVector::ZeroVector;
	if (CameraBoom->bEnableCameraLag && !bDead)
	{
		Lead = GetVelocity().GetSafeNormal2D() * FMath::Min(GetVelocity().Size2D() * 0.12f * StyleLead, 120.f * StyleLead);
	}
	CameraLead = FMath::VInterpTo(CameraLead, Lead * (1.f - Title), Delta, 2.5f);
	CameraBoom->TargetOffset = FVector(CameraLead.X, CameraLead.Y, FollowZ - GetActorLocation().Z);

	// Shake: smooth noise, not random jitter, scaled by trauma squared. Kicks: a damped spring back to rest.
	ShakeClock += Delta;
	CameraTrauma = FMath::Max(0.f, CameraTrauma - 1.7f * Delta);
	const float Shake = FMath::Square(CameraTrauma);
	auto Noise = [this](float Seed) { return FMath::PerlinNoise1D(ShakeClock * 17.f + Seed); };
	const FRotator ShakeTurn(2.2f * Shake * Noise(11.3f), 2.2f * Shake * Noise(37.9f), 2.8f * Shake * Noise(71.1f));
	const FVector ShakeMove(0.f, 7.f * Shake * Noise(103.7f), 7.f * Shake * Noise(151.3f));
	constexpr float Stiffness = 256.f;
	constexpr float Damping = 32.f;
	KickVelocity += (-Stiffness * KickOffset - Damping * KickVelocity) * Delta;
	KickOffset += KickVelocity * Delta;
	FOVKickVelocity += (-Stiffness * FOVKick - Damping * FOVKickVelocity) * Delta;
	FOVKick += FOVKickVelocity * Delta;
	Camera->SetRelativeLocationAndRotation(ShakeMove + KickOffset, ShakeTurn);
	Camera->SetFieldOfView(FMath::Lerp(CameraFOV + FOVOffset - 12.f * Push, TitleFOV, Title) + FOVKick);

	// A breath of colour fringing on a perfect dodge, gone in a quarter of a second.
	FringeKick = FMath::Max(0.f, FringeKick - 12.f * Delta);
	Camera->PostProcessSettings.bOverride_SceneFringeIntensity = FringeKick > 0.01f;
	Camera->PostProcessSettings.SceneFringeIntensity = FringeKick;
}
// ---- End of camera ---------------------------------------------------------------------------------------

void ADodgeCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateAnimLab(static_cast<float>(FApp::GetDeltaTime()));
	UpdateCamera(static_cast<float>(FApp::GetDeltaTime()));

	if (GroundMoveCooldownRemaining > 0.f)
	{
		GroundMoveCooldownRemaining -= DeltaSeconds;
	}
	if (IsPerformingMove())
	{
		UpdateMove(DeltaSeconds);
	}
	TickStand(DeltaSeconds);
	// The hero's art and the session's pick (DodgeCharacterHero.cpp).
	TickHero(DeltaSeconds);

	// The floor underfoot (level 2's snow and ice, the Ice Skates) and Super Speed's faster run: DodgeCharacterSnow.cpp.
	UpdateFooting(DeltaSeconds);

	// A slide or roll kicks up a line of dust behind it.
	if ((CurrentMove == EDodgeMove::Slide || CurrentMove == EDodgeMove::Roll) && !GetCharacterMovement()->IsFalling())
	{
		SlideDustRemaining -= DeltaSeconds;
		if (SlideDustRemaining <= 0.f)
		{
			SlideDustRemaining = CurrentMove == EDodgeMove::Slide ? 0.05f : 0.09f;
			DodgeFX::Dust(this, GetFeetLocation(), 2, 110.f, CurrentMove == EDodgeMove::Slide ? 0.8f : 0.6f, -GetVelocity());
		}
	}

	UpdateSnowSpray(DeltaSeconds);
	UpdateLean(DeltaSeconds);
	UpdateAmbient(DeltaSeconds);
	UpdateWeaponWatch();
	UpdateFootsteps();
	UpdateFoley(DeltaSeconds);

	// The perfect dodge's hit-stop: the body holds for a moment, then picks up exactly where it was. If something else
	// changed the body's time scale meanwhile (Focus, the dodge moment), that wins and nothing is put back.
	if (FreezeRemaining > 0.f)
	{
		FreezeRemaining -= static_cast<float>(FApp::GetDeltaTime());
		if (FreezeRemaining <= 0.f && FMath::IsNearlyEqual(CustomTimeDilation, FrozenDilation))
		{
			CustomTimeDilation = DilationBeforeFreeze;
		}
	}

	if (InvulnerableRemaining > 0.f)
	{
		InvulnerableRemaining -= DeltaSeconds;
	}

	// Kick-back: the time runs out, the quick kick lets go of the facing, and a rare ember drifts off the feet
	// as a quiet reminder that the next weapon will be sent home.
	if (KickBackRemaining > 0.f)
	{
		KickBackRemaining = FMath::Max(0.f, KickBackRemaining - DeltaSeconds);
	}
	if (KickFacingRemaining > 0.f)
	{
		KickFacingRemaining -= DeltaSeconds;
		if (KickFacingRemaining <= 0.f && !IsPerformingMove())
		{
			GetCharacterMovement()->bOrientRotationToMovement = true;
			if (bKickClipWindowed)
			{
				// Only the kick (or Kaede's cut) of a longer take: the rest of it blends away.
				if (UAnimInstance* Animation = GetMesh()->GetAnimInstance())
				{
					Animation->StopSlotAnimation(0.2f, MoveSlot);
				}
			}
		}
		if (KickFacingRemaining <= 0.f)
		{
			bKickClipWindowed = false;
			if (bKatanaInHand && CurrentMove != EDodgeMove::Iaido)
			{
				SetKatanaInHand(false);
			}
		}
	}
	if (HasKickBack())
	{
		KickEmberRemaining -= DeltaSeconds;
		if (KickEmberRemaining <= 0.f)
		{
			KickEmberRemaining = FMath::FRandRange(0.3f, 0.5f);
			const FVector Feet = GetFeetLocation() + FMath::VRand().GetSafeNormal2D() * 22.f;
			const FLinearColor Ember = FMath::Lerp(FLinearColor(1.f, 0.32f, 0.12f), FLinearColor(1.f, 0.72f, 0.32f), FMath::FRand());
			DodgeFX::Sparks(this, Feet, FVector::UpVector, Ember * 0.7f, 1, 260.f, 0.55f);
		}
	}

	// The shield bubble shimmers, and flickers in its last two seconds.
	if (ShieldRemaining > 0.f)
	{
		ShieldRemaining = FMath::Max(0.f, ShieldRemaining - DeltaSeconds);
	}
	const bool bShowShield = ShieldRemaining > 0.f && !bDead
		&& (ShieldRemaining > 2.f || FMath::Frac(ShieldRemaining * 4.f) > 0.35f);
	ShieldBubble->SetHiddenInGame(!bShowShield);
	if (bShowShield && ShieldMaterial)
	{
		const float Time = GetWorld()->GetTimeSeconds();
		ShieldMaterial->SetScalarParameterValue(TEXT("Fade"), 0.85f + 0.15f * FMath::Sin(Time * 6.f));
		ShieldBubble->SetRelativeRotation(FRotator(0.f, Time * 90.f, 0.f));
	}
}

void ADodgeCharacter::GiveShield(float Seconds)
{
	ShieldRemaining = FMath::Max(ShieldRemaining, Seconds);
}

void ADodgeCharacter::GiveKickBack(int32 Charges, float Seconds)
{
	KickBackCharges = FMath::Max(KickBackCharges, Charges);
	KickBackRemaining = FMath::Max(KickBackRemaining, Seconds);
}

bool ADodgeCharacter::UseKickBack(const FVector& WeaponLocation)
{
	if (!HasKickBack())
	{
		return false;
	}
	--KickBackCharges;
	if (KickBackCharges <= 0)
	{
		KickBackRemaining = 0.f;
	}

	// Free to move: turn and kick. The crescent kick clip is the combo's, played fast and on the spot (no leap),
	// so it reads as a reflex rather than a move, and the player keeps control throughout. Since 25 Dec 2026 his kicks
	// take turns: the crescent, then the capoeira martelo, chapa and queshada (only their kick, from the measured feet).
	// Kaede and Tsuki send it home their own way (UseHeroKickBack).
	const FVector ToWeapon = (WeaponLocation - GetActorLocation()).GetSafeNormal2D();
	const int32 Crescent = static_cast<int32>(EDodgeCombo::Crescent);
	UAnimSequenceBase* Clip = ComboAnimations.IsValidIndex(Crescent) ? ComboAnimations[Crescent].Get() : nullptr;
	float KickStart = 0.f;
	float KickLength = Clip ? Clip->GetPlayLength() : 0.f;
	bool bWindowed = false;
	if (Hero == EDodgeHero::James && !KickAnimations.IsEmpty())
	{
		const int32 Turn = KickTurn++ % (KickAnimations.Num() + 1);
		if (Turn > 0 && KickAnimations[Turn - 1])
		{
			Clip = KickAnimations[Turn - 1];
			KickLength = Clip->GetPlayLength();
			float Start = 0.f, End = 0.f;
			if (GetMeasuredKick(Clip, Start, End))
			{
				KickStart = Start;
				KickLength = End - Start;
				bWindowed = true;
			}
		}
	}
	if (Hero != EDodgeHero::James)
	{
		UseHeroKickBack(WeaponLocation);
	}
	else if (!IsPerformingMove() && Clip && KickLength > 0.f && !ToWeapon.IsNearlyZero())
	{
		SetActorRotation(FRotator(0.f, ToWeapon.Rotation().Yaw, 0.f));
		// A longer take's kick plays a little slower than the crescent's whole clip would (at most 2.6x its speed).
		const float Rate = bWindowed ? FMath::Clamp(KickLength / KickAnimationSeconds, 1.f, 2.6f) : KickLength / KickAnimationSeconds;
		if (PlayMoveClip(Clip, Rate, KickStart, 0.04f, 0.2f))
		{
			GetCharacterMovement()->bOrientRotationToMovement = false;
			KickFacingRemaining = KickLength / Rate;
			bKickClipWindowed = bWindowed;
		}
	}
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.75f, 1.25f);
	PlayMoveFoley(0.6f, 0.6f);
	// The strike lands with a little weight: the world catches for a beat and the view jolts toward the weapon.
	AddCameraKick(ToWeapon.IsNearlyZero() ? GetActorForwardVector() : ToWeapon, 5.f, 1.5f);
	AddCameraTrauma(0.12f);
	if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
	{
		PlayerController->Rumble(0.45f, 0.12f);
		PlayerController->TriggerHitStop(0.04f);
	}
	return true;
}

bool ADodgeCharacter::AddLife()
{
	if (bDead || Lives >= MaxLives)
	{
		return false;
	}
	++Lives;
	return true;
}

void ADodgeCharacter::UpdateFootsteps()
{
	// A step sounds when a foot of the (hidden) animated mannequin comes down onto the floor, so the steps match the
	// run's own rhythm. Ankles sit about 8 cm up when the foot is flat.
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float Speed = GetVelocity().Size2D();
	const bool bCanStep = !bDead && !Movement->IsFalling() && Speed > 120.f
		&& (CurrentMove == EDodgeMove::None || CurrentMove == EDodgeMove::Cartwheel);
	const float Floor = GetFeetLocation().Z - 6.f;
	const FName Feet[2] = { TEXT("foot_l"), TEXT("foot_r") };
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		const float Height = GetMesh()->GetSocketLocation(Feet[Foot]).Z - Floor;
		if (Height > 17.f)
		{
			bFootLifted[Foot] = true;
		}
		else if (Height < 12.f && bFootLifted[Foot])
		{
			bFootLifted[Foot] = false;
			if (bCanStep)
			{
				const float Volume = FMath::GetMappedRangeValueClamped(FVector2D(120.f, 750.f), FVector2D(0.18f, 0.45f), Speed);
				ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Footstep, Volume);
			}
		}
	}
}

// ---- Moves ----------------------------------------------------------------------------------

void ADodgeCharacter::JumpOrFlip(const FVector& InputDirection)
{
	if (bDead || CurrentMove == EDodgeMove::Iaido)
	{
		return; // Kaede's stance roots her: no jumping out of it.
	}

	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move->IsFalling())
	{
		// A slip, a hard landing or the taunt: a jump gets out once it is past its committed part, not before.
		const bool bLightMove = CurrentMove == EDodgeMove::Slip || CurrentMove == EDodgeMove::Landing || IsTaunting()
			|| CurrentMove == EDodgeMove::Stand;
		if (bLightMove && !ReleaseLightMove())
		{
			return;
		}
		if (IsInGroundMove())
		{
			// Jump straight out of a roll or slide, keeping its speed. (A normal jump is not allowed while crouched.)
			EndMove();
			LaunchCharacter(FVector(0.f, 0.f, Move->JumpZVelocity), false, true);
		}
		else
		{
			Jump();
		}
		LastJumpWorldTime = GetWorld()->GetTimeSeconds();
		// A fresh jump always has its flip, even if a move done on the floor (a ground combo) used up the last one.
		bAirFlipUsed = false;
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Jump, 0.5f);
		PlayMoveFoley(0.2f, 0.f);
		DodgeFX::Dust(this, GetFeetLocation(), 6, 200.f, 0.7f);
		return;
	}

	// In the air: one flip per jump, which also jumps again. Pushing a direction flips forward, else backward.
	// (Kaede's flips share a cooldown; the running flip takes turns with the front flip for James and Tsuki.)
	if (!bAirFlipUsed && !IsPerformingMove() && UseKaedeFlip())
	{
		LastAirJumpWorldTime = GetWorld()->GetTimeSeconds();
		bAirFlipUsed = true;
		const FVector Forward = GetActorForwardVector();
		if (InputDirection.IsNearlyZero())
		{
			LaunchCharacter(Forward * -250.f + FVector(0.f, 0.f, FlipJumpZ), false, true);
			StartMove(EDodgeMove::BackFlip, BackFlipDuration, Forward);
			ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.8f, 0.9f);
		}
		else
		{
			LaunchCharacter(Forward * 250.f + FVector(0.f, 0.f, FlipJumpZ), false, true);
			if (PickVariant(AirFlipSlot, RunFlipAnimation))
			{
				MoveAnimationOverride = RunFlipAnimation;
				MoveVariantName = TEXT("RUNNING FLIP");
			}
			StartMove(EDodgeMove::Flip, FlipDuration, Forward);
			ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.8f);
		}
		return;
	}
	TryCloudStep(InputDirection);
}

bool ADodgeCharacter::TryCloudStep(const FVector& InputDirection)
{
	// Cloud Step: the flip is spent (or a move is playing), but a puff of cloud under his feet gives him one more jump
	// (two with the perk). A move playing carries on through it (its clip stretches to the longer flight, see
	// UpdateMove); with none, he tucks into a short flip.
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const int32 Allowed = GameMode ? GameMode->GetCloudJumps() : 0;
	const double Now = GetWorld()->GetTimeSeconds();
	if (bDead || CloudStepsUsed >= Allowed || CurrentMove == EDodgeMove::Stagger || Now - LastAirJumpWorldTime < 0.12)
	{
		return false;
	}
	UCharacterMovementComponent* Move = GetCharacterMovement();
	++CloudStepsUsed;
	LastAirJumpWorldTime = Now;
	bAirFlipUsed = true;
	const FVector Forward = GetActorForwardVector();
	// Up off the cloud, keeping most of his way through the air.
	LaunchCharacter(FVector(Move->Velocity.X * 0.85f, Move->Velocity.Y * 0.85f, CloudStepJumpZ), true, true);
	const FVector Feet = GetFeetLocation();
	const float Gravity = FMath::Max(Move->GetGravityZ() * -1.f, 100.f);
	const float Height = FMath::Max(0.f, Feet.Z - DodgeArena::FloorTopZ);
	const float FlightSeconds = (CloudStepJumpZ + FMath::Sqrt(FMath::Square(CloudStepJumpZ) + 2.f * Gravity * Height)) / Gravity;
	if (IsPerformingMove())
	{
		// Long enough to reach the floor again.
		MoveDuration = FMath::Max(MoveDuration, MoveElapsed + FlightSeconds + 0.1f);
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.6f, 1.2f);
	}
	else if (InputDirection.IsNearlyZero())
	{
		StartMove(EDodgeMove::BackFlip, FMath::Min(BackFlipDuration, FlightSeconds + 0.1f), Forward);
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.7f, 1.1f);
	}
	else
	{
		StartMove(EDodgeMove::Flip, FMath::Min(FlipDuration, FlightSeconds + 0.1f), Forward);
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.7f, 1.15f);
	}
	ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::CloudStep, Feet, 0.9f);
	PlayMoveFoley(0.15f, 0.f);
	if (ADodgePowerFX* PowerFX = ADodgePowerFX::Get(this))
	{
		PowerFX->OnCloudStep(Feet, Move->Velocity);
	}
	return true;
}

bool ADodgeCharacter::TryCorkscrew(const FVector& Direction)
{
	if (bDead || !ReleaseLightMove() || IsPerformingMove() || GroundMoveCooldownRemaining > 0.f || GetCharacterMovement()->IsFalling())
	{
		return false;
	}
	const FVector Along = Direction.GetSafeNormal2D();
	// Kaede's leaping somersaults (and the twist) share her flip cooldown; the side somersault stays on the floor.
	const bool bSideSomersault = !Along.IsNearlyZero() && FMath::Abs(FVector::DotProduct(Along, GetActorForwardVector())) <= 0.7f;
	if (!bSideSomersault && !UseKaedeFlip())
	{
		return false;
	}
	bAirFlipUsed = true; // The leap is this jump's air move.
	if (Along.IsNearlyZero())
	{
		// No direction: the butterfly twist, carried a little the way the body faces.
		LaunchCharacter(GetActorForwardVector() * CorkscrewSpeed + FVector(0.f, 0.f, CorkscrewJumpZ), true, true);
		StartMove(EDodgeMove::Corkscrew, CorkscrewDuration, GetActorForwardVector());
	}
	else
	{
		// A somersault the way pushed, chosen by that way compared with the body's facing, which it keeps.
		const float Ahead = FVector::DotProduct(Along, GetActorForwardVector());
		const float ToRight = FVector::DotProduct(Along, GetActorRightVector());
		float JumpZ = SomersaultJumpZ;
		float Duration = FlipDuration;
		if (Ahead > 0.7f)
		{
			MoveAnimationOverride = FlipAnimation;
			if (PickVariant(FrontSomersaultSlot, FrontFlipKickAnimation))
			{
				MoveAnimationOverride = FrontFlipKickAnimation;
				MoveVariantName = TEXT("FRONT FLIP KICK");
			}
		}
		else if (Ahead < -0.7f)
		{
			MoveAnimationOverride = BackFlipAnimation;
			Duration = BackFlipDuration;
			if (PickVariant(BackSomersaultSlot, StandBackflipAnimation))
			{
				MoveAnimationOverride = StandBackflipAnimation;
				MoveVariantName = TEXT("STANDING BACKFLIP");
			}
		}
		else
		{
			// The side somersault (capoeira macaco) goes over a hand planted on the floor: the clip itself lifts the
			// body, so it travels along the floor rather than leaping (a leap left the hand waving in the air).
			MoveAnimationOverride = ToRight > 0.f ? SideFlipRightAnimation : SideFlipLeftAnimation;
			bGroundSomersault = true;
			GroundSomersaultSpeed = SomersaultSpeed * 0.75f;
			Duration = 0.85f;
		}
		if (bGroundSomersault)
		{
			bAirFlipUsed = false;
			GetCharacterMovement()->Velocity *= FVector(0.3f, 0.3f, 1.f);
		}
		else
		{
			LaunchCharacter(Along * SomersaultSpeed + FVector(0.f, 0.f, JumpZ), true, true);
		}
		StartMove(EDodgeMove::Corkscrew, Duration, Along);
	}
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Jump, 0.45f);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.9f, 1.15f);
	DodgeFX::Dust(this, GetFeetLocation(), 9, 300.f, 0.9f);
	return true;
}

bool ADodgeCharacter::TryFlick(const FVector& Direction)
{
	const bool bInAir = GetCharacterMovement()->IsFalling();
	if (bDead || !ReleaseLightMove() || IsPerformingMove() || (bInAir && bAirFlipUsed) || (!bInAir && GroundMoveCooldownRemaining > 0.f))
	{
		return false;
	}
	const FVector Along = Direction.GetSafeNormal2D();
	if (Along.IsNearlyZero() || !UseKaedeFlip())
	{
		return false;
	}
	bAirFlipUsed = true;
	const float Ahead = FVector::DotProduct(Along, GetActorForwardVector());
	float JumpZ = FlickJumpZ;
	float Speed = FlickSpeed;
	float Duration = 1.0f;
	if (Ahead > 0.7f)
	{
		MoveAnimationOverride = TwistFlipAnimation;
		Duration = 0.95f;
	}
	else if (Ahead < -0.7f)
	{
		MoveAnimationOverride = AerialBackFlipAnimation;
		JumpZ = FlickJumpZ + 80.f;
		Speed = FlickSpeed * 0.8f;
		Duration = 1.05f;
	}
	else
	{
		// The aerial is a low, fast spin: a smaller leap keeps the clip at its own speed instead of floating.
		MoveAnimationOverride = AerialEvadeAnimation;
		JumpZ = FlickJumpZ - 260.f;
		Speed = FlickSpeed * 1.1f;
		Duration = 1.1f;
		if (PickVariant(SideFlickSlot, CorkscrewEvadeAnimation))
		{
			MoveAnimationOverride = CorkscrewEvadeAnimation;
			MoveVariantName = TEXT("CORKSCREW EVADE");
			JumpZ = FlickJumpZ - 120.f; // A higher spin than the aerial's.
		}
	}
	if (Hero == EDodgeHero::Kaede)
	{
		// Kaede has no twisting flip and no stylish backflip: a plain front flip and backflip instead.
		if (MoveAnimationOverride == TwistFlipAnimation)
		{
			MoveAnimationOverride = FlipAnimation;
		}
		else if (MoveAnimationOverride == AerialBackFlipAnimation)
		{
			MoveAnimationOverride = BackFlipAnimation;
			JumpZ = FlickJumpZ;
		}
	}
	LaunchCharacter(Along * Speed + FVector(0.f, 0.f, JumpZ), true, true);
	StartMove(EDodgeMove::Corkscrew, Duration, Along);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Jump, 0.5f);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 1.f, 1.05f);
	if (!bInAir)
	{
		DodgeFX::Dust(this, GetFeetLocation(), 10, 320.f, 1.f);
	}
	return true;
}

namespace
{
	/** How each combo moves the body. Durations fit the time in the air (gravity 1568 cm/s/s) or the clip. */
	struct FComboMove
	{
		const TCHAR* Name;
		float Duration;   // Seconds; 0: the clip's length at ClipRate.
		float JumpZ;      // Airborne combos: the leap's upward speed. 0 for combos along the ground.
		float Speed;      // How fast it travels (cm/s).
		bool bLow;        // Crouches the capsule, so high weapons pass over.
		bool bBackward;   // The body faces away from the way it travels.
		// Added 23 Dec 2026.
		float ClipRate = 0.f;  // Plays the clip this fast instead of stretching it over Duration.
		int32 Loops = 1;       // A looping clip (the bicycle kick's pedalling) plays up to this many times.
		/**
		 * A grounded clip that keeps its hips' path (import_mixamo.py KEEP_HIP_PATH) carries the body this far over the
		 * move, in cm against the body (X to its LEFT, Y forward: the mannequin's mesh axes), so the feet stay planted.
		 */
		FVector2D Travel = FVector2D::ZeroVector;
	};
	const FComboMove ComboMoves[] = {
		{ TEXT("HURRICANE KICK"), 1.05f, 820.f, 650.f, false, false },
		{ TEXT("CRESCENT KICK"),  0.95f, 660.f, 450.f, false, false },
		{ TEXT("BUTTERFLY KICKS"), 1.5f, 0.f,   450.f, true,  false },
		{ TEXT("BACKFLIP KICK"),  1.0f,  800.f, 450.f, false, true },
		{ TEXT("JUMP BACK"),      0.8f,  0.f,   520.f, false, true },
		// A lower backflip than the backflip kick (the clip's own flip is quick); the charge and the uppercut play on the
		// floor after the landing (see Landed), carrying him forward as the clip's hips do.
		{ TEXT("BACKFLIP UPPERCUT"), 1.0f, 560.f, 230.f, false, true },
		// The pedalling loops through the leap; it blends back out just before the feet touch down.
		{ TEXT("BICYCLE KICK"),   0.95f, 700.f, 560.f, false, false, 1.15f, 3 },
		{ TEXT("SPINNING BACK KICK"), 0.f, 0.f, 0.f,  false, false, 1.15f, 1, FVector2D(-44.f, 24.f) },
		{ TEXT("SHOWBOAT"),       0.f,   0.f,   0.f,   false, false, 1.f },
	};
	/** The backflip uppercut: how fast its floor part (the charge and the punch) plays, and how far it carries him. */
	constexpr float UppercutTailRate = 1.25f;
	constexpr float UppercutTravelForward = 173.f; // The import report: the hips drift 173 cm from 0.80 s on.
	/** The slips' clips and the retreat: how fast they play, and the retreat's step back (cm, from its hips). */
	constexpr float RetreatPlayRate = 1.6f;
	constexpr float RetreatTravelBack = 47.f;
	/** A slip can be followed by any move after this long; a push of the stick lets it go a little later. */
	constexpr float SlipCancelSeconds = 0.3f;
	constexpr float RetreatCancelSeconds = 0.5f;
	constexpr float HardLandingCancelSeconds = 0.25f;
	constexpr float HardLandingSteerSeconds = 0.45f;
	static_assert(UE_ARRAY_COUNT(ComboMoves) == static_cast<int32>(EDodgeCombo::Count), "One entry per EDodgeCombo");
}

const TCHAR* ADodgeCharacter::GetComboName(EDodgeCombo Combo)
{
	const int32 Index = static_cast<int32>(Combo);
	return Index < static_cast<int32>(EDodgeCombo::Count) ? ComboMoves[Index].Name : TEXT("");
}

bool ADodgeCharacter::TryCombo(EDodgeCombo Combo, const FVector& Direction)
{
	const int32 Index = static_cast<int32>(Combo);
	if (bDead || Index >= static_cast<int32>(EDodgeCombo::Count) || !ComboAnimations.IsValidIndex(Index) || !ComboAnimations[Index])
	{
		return false;
	}
	const FComboMove& Spec = ComboMoves[Index];
	const bool bAirborne = Spec.JumpZ > 0.f;
	const bool bInAir = GetCharacterMovement()->IsFalling();
	const bool bTaunt = Combo == EDodgeCombo::Taunt;
	ReleaseLightMove();

	// The first of the two buttons may already have started its own move: cut it short if it only just began.
	// (Not the taunt, which is one button, and not a hard landing, which is committed for a moment.)
	const bool bJustStartedMove = !bTaunt && IsPerformingMove() && MoveElapsed < 0.4f
		&& CurrentMove != EDodgeMove::Stagger && CurrentMove != EDodgeMove::Combo && CurrentMove != EDodgeMove::Landing
		&& CurrentMove != EDodgeMove::Iaido;
	const bool bJustJumped = bInAir && GetWorld()->GetTimeSeconds() - LastJumpWorldTime < 0.45;
	if (IsPerformingMove() && !bJustStartedMove)
	{
		return false;
	}
	if (bInAir && (!bAirborne || (bAirFlipUsed && !bJustJumped && !bJustStartedMove)))
	{
		return false; // Ground combos need the floor; an air combo is the jump's one air move.
	}
	if (!bInAir && !bJustStartedMove && GroundMoveCooldownRemaining > 0.f)
	{
		return false;
	}
	if (IsPerformingMove())
	{
		EndMove();
	}

	// The way it travels: the way pushed, else ahead (or back, for the backward moves). The taunt keeps his facing.
	FVector Along = bTaunt ? FVector::ZeroVector : Direction.GetSafeNormal2D();
	if (Along.IsNearlyZero())
	{
		Along = GetActorForwardVector().GetSafeNormal2D() * (Spec.bBackward ? -1.f : 1.f);
	}
	const FVector Facing = Spec.bBackward ? -Along : Along;
	SetActorRotation(FRotator(0.f, Facing.Rotation().Yaw, 0.f));
	// Clips that play at their own pace last as long as the clip (each loop of it) at that pace.
	float Duration = Spec.Duration;
	UAnimSequenceBase* Clip = ComboAnimations[Index];
	if (Duration <= 0.f)
	{
		Duration = Clip->GetPlayLength() * FMath::Max(1, Spec.Loops) / FMath::Max(Spec.ClipRate, 0.1f);
	}

	CurrentCombo = Combo;
	bComboLow = Spec.bLow;
	bComboGrounded = !bAirborne;
	ComboGroundSpeed = Spec.Speed;
	bAirFlipUsed = true;
	GroundMoveCooldownRemaining = 0.f;
	if (bAirborne)
	{
		LaunchCharacter(Along * Spec.Speed + FVector(0.f, 0.f, Spec.JumpZ), true, true);
		DodgeFX::Dust(this, GetFeetLocation(), 10, 320.f, 1.f);
	}
	else if (!bTaunt)
	{
		DodgeFX::Dust(this, GetFeetLocation(), 7, 260.f, 0.9f, -Along);
	}
	if (!bAirborne && (bTaunt || Spec.Speed <= 0.f))
	{
		// On the spot: he plants his feet (the spinning back kick drifts as its hips do, below).
		GetCharacterMovement()->Velocity *= FVector(0.15f, 0.15f, 1.f);
	}
	MoveAnimationOverride = Clip;
	StartMove(EDodgeMove::Combo, Duration, Along);
	LightMoveTravel = Spec.Travel.IsNearlyZero() ? FVector::ZeroVector : MeshDriftToWorld(Facing, Spec.Travel);

	if (!bTaunt)
	{
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Jump, 0.5f);
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 1.f, 1.1f);
	}
	if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		GameMode->AnnounceMove(Spec.Name);
	}
	return true;
}

bool ADodgeCharacter::TryEscape()
{
	if (bDead || !ReleaseLightMove() || IsPerformingMove() || GroundMoveCooldownRemaining > 0.f || GetCharacterMovement()->IsFalling())
	{
		return false;
	}
	StartMove(EDodgeMove::Escape, EscapeDuration, GetActorForwardVector());
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.75f, 0.75f);
	DodgeFX::Dust(this, GetFeetLocation(), 5, 180.f, 0.7f);
	return true;
}

bool ADodgeCharacter::TryCartwheel(const FVector& Direction)
{
	if (bDead || !ReleaseLightMove() || IsPerformingMove() || GroundMoveCooldownRemaining > 0.f || GetCharacterMovement()->IsFalling())
	{
		return false;
	}
	StartMove(EDodgeMove::Cartwheel, CartwheelDuration, Direction.IsNearlyZero() ? GetActorRightVector() : Direction);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.7f, 0.8f);
	DodgeFX::Dust(this, GetFeetLocation(), 5, 220.f, 0.8f);
	return true;
}

bool ADodgeCharacter::TryRoll(const FVector& Direction)
{
	if (bDead || !ReleaseLightMove() || IsPerformingMove() || GroundMoveCooldownRemaining > 0.f || GetCharacterMovement()->IsFalling())
	{
		return false;
	}
	StartMove(EDodgeMove::Roll, RollDuration, Direction);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Roll, 0.9f);
	DodgeFX::Dust(this, GetFeetLocation(), 6, 260.f, 0.8f, -Direction);
	return true;
}

bool ADodgeCharacter::TrySlide(const FVector& Direction)
{
	if (bDead || !ReleaseLightMove() || IsPerformingMove() || GroundMoveCooldownRemaining > 0.f || GetCharacterMovement()->IsFalling())
	{
		return false;
	}
	// James and Tsuki: every other slide is the back slide (only its slide, measured from the hips).
	if (PickVariant(SlideVariantSlot, BackslideAnimation))
	{
		float Start = 0.f, End = 0.f;
		if (GetMeasuredLow(BackslideAnimation, Start, End))
		{
			MoveAnimationOverride = BackslideAnimation;
			MoveVariantName = TEXT("BACK SLIDE");
			MoveClipStart = Start;
			MoveClipEnd = End;
		}
	}
	StartMove(EDodgeMove::Slide, SlideDuration, Direction);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Slide, 0.8f);
	DodgeFX::Dust(this, GetFeetLocation(), 8, 340.f, 1.f, -Direction);
	SlideDustRemaining = 0.f;
	return true;
}

bool ADodgeCharacter::IsDodging() const
{
	// Kaede rooted in her stance is not dodging (a blade she lets pass is a sidestep at best); Tsuki is for a moment after
	// her rewind step (FOX STEP).
	if (CurrentMove == EDodgeMove::Iaido)
	{
		return false;
	}
	return IsPerformingMove() || GetCharacterMovement()->IsFalling()
		|| (Hero == EDodgeHero::Tsuki && GetSecondsSinceRewind() <= DodgeHero::FoxStepSeconds);
}

void ADodgeCharacter::UpdateLean(float DeltaSeconds)
{
	// Leaning into turns, as a runner does rounding a bend: the body tips about the feet toward the inside of the
	// turn, by how hard the turn pulls sideways. Only while running freely; the moves pose the body themselves.
	const FVector Velocity = GetVelocity();
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	float Wanted = 0.f;
	if (DeltaSeconds > 0.f && !IsPerformingMove() && !Movement->IsFalling() && !bDead && Velocity.Size2D() > 250.f)
	{
		const float Sideways = FVector::DotProduct((Velocity - LastVelocity) / DeltaSeconds, GetActorRightVector());
		const float Speed = FMath::GetMappedRangeValueClamped(FVector2D(250.f, 750.f), FVector2D(0.3f, 1.f), Velocity.Size2D());
		// On the skates he carves: the whole body banks into the turn like a speed skater (about twice the runner's lean).
		const float Bank = bSkating ? 0.75f : 0.3f;
		const float MaxLean = bSkating ? 22.f : 9.f;
		Wanted = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Sideways, 980.f)) * Bank * Speed, -MaxLean, MaxLean);
	}
	LastVelocity = Velocity;
	LeanRoll = FMath::FInterpTo(LeanRoll, Wanted, DeltaSeconds, bSkating ? 4.f : 6.f);
	// And tucks forward over the blades as he picks up speed.
	const float WantedTuck = bSkating && !IsPerformingMove() && !Movement->IsFalling()
		? FMath::GetMappedRangeValueClamped(FVector2D(300.f, 1100.f), FVector2D(0.f, 11.f), Velocity.Size2D()) : 0.f;
	SkateTuck = FMath::FInterpTo(SkateTuck, WantedTuck, DeltaSeconds, 5.f);
	// Skidding to a stop on snow or ice (never on level 1's wood: bSkidding is only set where the floor sprays), he
	// leans back against it, heels dug in.
	const float WantedSkidLean = bSkidding && !IsPerformingMove()
		? FMath::GetMappedRangeValueClamped(FVector2D(220.f, 750.f), FVector2D(3.f, 12.f), Velocity.Size2D()) : 0.f;
	SkidLean = FMath::FInterpTo(SkidLean, WantedSkidLean, DeltaSeconds, WantedSkidLean > SkidLean ? 18.f : 7.f);
	if (!IsPerformingMove())
	{
		// The mesh's origin is at its feet, so turning it about the forward axis tips it from the feet up.
		const FQuat Lean(FVector::ForwardVector, FMath::DegreesToRadians(-LeanRoll));
		if (SkateTuck > 0.01f || SkidLean > 0.01f)
		{
			const FQuat Tuck(FVector::RightVector, FMath::DegreesToRadians(SkateTuck - SkidLean));
			GetMesh()->SetRelativeRotation(Tuck * Lean * GetBaseRotationOffset());
		}
		else
		{
			GetMesh()->SetRelativeRotation(Lean * GetBaseRotationOffset());
		}
	}
}

void ADodgeCharacter::UpdateWeaponWatch()
{
	WatchedWeapons.RemoveAll([](const FWatchedWeapon& Watched) { return !Watched.Weapon.IsValid(); });
	if (bDead)
	{
		return;
	}
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	if (!GameMode)
	{
		return;
	}
	// The game mode's list of weapons in the air (no walk over every actor each frame).
	for (const TWeakObjectPtr<ADodgeProjectile>& Entry : GameMode->GetProjectiles())
	{
		ADodgeProjectile* Weapon = Entry.Get();
		if (!Weapon || Weapon->IsReturned() || Weapon->IsFrozen())
		{
			continue;
		}
		FWatchedWeapon* Watched = WatchedWeapons.FindByPredicate(
			[Weapon](const FWatchedWeapon& Entry) { return Entry.Weapon.Get() == Weapon; });
		const FVector Location = Weapon->GetActorLocation();
		if (!Watched)
		{
			Watched = &WatchedWeapons.AddDefaulted_GetRef();
			Watched->Weapon = Weapon;
			Watched->LastLocation = Location;
		}
		const FVector Velocity = Weapon->GetVelocity();
		if (Watched->bDone || Velocity.SizeSquared() < 100.f)
		{
			Watched->LastLocation = Location;
			continue;
		}
		// Fast weapons cover half a metre a frame: check the path between frames, not just where they are now.
		const float Radius = ADodgeProjectile::GetRadius(Weapon->GetType());
		for (int32 Step = 1; Step <= 4; ++Step)
		{
			const FVector Along = FMath::Lerp(Watched->LastLocation, Location, Step / 4.f);
			const float Gap = GetGapToSphere(Along, Radius);
			if (Gap < Watched->BestGap)
			{
				Watched->BestGap = Gap;
				Watched->BestLocation = Along;
				Watched->bMoveAtBest = IsDodging();
			}
		}
		Watched->LastLocation = Location;
		// Moving away now: it has gone past.
		if (FVector::DotProduct(GetActorLocation() - Location, Velocity) < 0.f)
		{
			Watched->bDone = true;
			if (Watched->BestGap > -12.f && Watched->BestGap < PerfectDodgeGap && Watched->bMoveAtBest)
			{
				UE_LOG(LogTemp, Display, TEXT("Dodge: perfect dodge, %.0f cm"), Watched->BestGap);
				PerfectDodge(Weapon, Velocity);
			}
			else if (Watched->BestGap > -12.f && Watched->BestGap < 6.f && !Watched->bMoveAtBest && !IsInvulnerable()
				&& ShieldRemaining <= 0.f)
			{
				// A blade that grazed him as he stood: a small flinch, and the part it brushed gives a little.
				ReactToBlow(Watched->BestLocation, Velocity.GetSafeNormal(), 0.25f);
				PlayFlinch(Watched->BestLocation);
			}
		}
	}
}

void ADodgeCharacter::PerfectDodge(const AActor* Weapon, const FVector& Velocity)
{
	const double Now = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	if (Now - LastPerfectDodgeRealTime < 0.35)
	{
		return;
	}
	LastPerfectDodgeRealTime = Now;

	// A blade a hand's width away, mid-flip: the body catches for a frame or so (a hit-stop, unless the world is in
	// slow motion already), the view jolts the way the blade went and widens a touch, and the colours fringe.
	const ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController());
	const bool bSlowAlready = PlayerController && (PlayerController->GetDodgeCamBlend() > 0.f || PlayerController->IsFocusing());
	if (!bSlowAlready && FreezeRemaining <= 0.f)
	{
		DilationBeforeFreeze = CustomTimeDilation;
		FrozenDilation = CustomTimeDilation * 0.08f;
		CustomTimeDilation = FrozenDilation;
		FreezeRemaining = 0.05f;
	}
	AddCameraKick(Velocity, 7.f, 3.5f);
	AddCameraTrauma(0.14f);
	FringeKick = 1.f;
	// A pale flick of sparks where the edge went by.
	DodgeFX::Sparks(this, Weapon->GetActorLocation(), Velocity.GetSafeNormal(), FLinearColor(1.f, 0.9f, 0.72f) * 0.8f, 6, 420.f, 0.35f);
}

void ADodgeCharacter::StartMove(EDodgeMove Move, float Duration, const FVector& Direction)
{
	// A move takes the slot over from the stance, the bow or a flinch (its clip blends in over theirs).
	if (Ambient != EAmbient::None)
	{
		Ambient = EAmbient::None;
		AmbientMontage = nullptr;
		bAmbientTurn = false;
	}
	AmbientStillSeconds = 0.f;
	bComboLanded = false;
	bAirClipBlendingOut = false;
	CurrentMove = Move;
	MoveElapsed = 0.f;
	// On snow and ice the ground moves run longer (and farther, see UpdateMove): their length is fixed as they start.
	MoveTimeScale = Move == EDodgeMove::Roll || Move == EDodgeMove::Slide || Move == EDodgeMove::Escape ? GetGroundMoveTimeScale() : 1.f;
	MoveDuration = FMath::Max(Duration * MoveTimeScale, 0.05f);
	if (GetMesh()->GlobalAnimRateScale != 1.f)
	{
		GetMesh()->GlobalAnimRateScale = 1.f; // The skates' slow stride is for the run only: the move's clip plays as it should.
	}
	MoveDirection = Direction.GetSafeNormal2D();
	if (MoveDirection.IsNearlyZero())
	{
		MoveDirection = GetActorForwardVector();
	}

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (IsInGroundMove())
	{
		if (Move != EDodgeMove::Combo)
		{
			SetActorRotation(FRotator(0.f, MoveDirection.Rotation().Yaw, 0.f));
		}
		Movement->MaxAcceleration = 20000.f; // Reach move speed at once.
		Crouch();
	}
	if (Move == EDodgeMove::Cartwheel)
	{
		// The clip is already side-on: the body faces sideways and wheels along the skeleton's forward axis,
		// i.e. the actor's forward. So face the way asked for and the wheel goes that way.
		SetActorRotation(FRotator(0.f, MoveDirection.Rotation().Yaw, 0.f));
		Movement->MaxAcceleration = 20000.f;
		Movement->MaxWalkSpeed = CartwheelSpeed;
	}
	// Spinning and sideways moves keep their own facing (the character would otherwise turn to its travel).
	if (Move == EDodgeMove::Stagger || Move == EDodgeMove::Combo || Move == EDodgeMove::Slip || Move == EDodgeMove::Landing
		|| Move == EDodgeMove::Stand)
	{
		Movement->MaxAcceleration = 20000.f;
	}
	if (Move == EDodgeMove::Corkscrew && bGroundSomersault)
	{
		Movement->MaxAcceleration = 20000.f;
	}
	if (Move == EDodgeMove::BackFlip || Move == EDodgeMove::Corkscrew || Move == EDodgeMove::Cartwheel
		|| Move == EDodgeMove::Escape || Move == EDodgeMove::Stagger || Move == EDodgeMove::Combo
		|| Move == EDodgeMove::Slip || Move == EDodgeMove::Landing || Move == EDodgeMove::Stand || Move == EDodgeMove::Iaido)
	{
		Movement->bOrientRotationToMovement = false;
	}

	// A real animation for this move, if one has been added, stretched or squeezed to fit the move's length.
	// Otherwise the body is turned by code (see UpdateMove), holding a still pose during rolls and slides.
	bMoveUsesAnimation = false;
	AirClipTouchDown = -1.f;
	MoveMontage = nullptr;
	UAnimSequenceBase* MoveAnimation = MoveAnimationOverride ? MoveAnimationOverride.Get() : GetMoveAnimation(Move);
	if (MoveAnimation && MoveAnimation->GetPlayLength() > 0.f)
	{
		const float Length = MoveAnimation->GetPlayLength();
		float Rate = Length / MoveDuration;
		float StartAt = 0.f;
		int32 Loops = 1;
		// Three frames to blend in: quick enough that the move answers the button at once, long enough not to pop.
		float BlendIn = 0.1f;
		float BlendOut = 0.2f;
		if (Move == EDodgeMove::Combo && ComboMoves[static_cast<int32>(CurrentCombo)].ClipRate > 0.f)
		{
			// Clips that play at their own pace (the taunt, the spinning back kick, the bicycle kick's pedalling).
			const FComboMove& Spec = ComboMoves[static_cast<int32>(CurrentCombo)];
			Rate = Spec.ClipRate;
			Loops = FMath::Max(1, Spec.Loops);
		}
		if (Move == EDodgeMove::Slip)
		{
			BlendIn = 0.07f; // Light and instant: the head starts moving on the press.
		}
		if (Move == EDodgeMove::Landing)
		{
			BlendIn = 0.06f; // The feet are already on the floor: take the weight at once.
			BlendOut = 0.3f;
		}
		if (Move == EDodgeMove::Stand)
		{
			// Standing dodges play at their own pace (the glide loops its stride) and answer the stick at once.
			Rate = StandClipRate;
			Loops = StandClipLoops;
			BlendIn = 0.06f;
		}
		const bool bAirborneMove = Move == EDodgeMove::Flip || Move == EDodgeMove::BackFlip
			|| (Move == EDodgeMove::Corkscrew && !bGroundSomersault) || (Move == EDodgeMove::Combo && !bComboGrounded)
			|| (Move == EDodgeMove::Stand && CurrentStand == EDodgeStand::Hop);
		const FClipFlight* Flight = bAirborneMove ? FindClipFlight(MoveAnimation) : nullptr;
		// The acrobatics added on 25 Dec 2026 are not in the table: their flight is measured from their feet.
		FClipFlight Measured{ nullptr, 0.f, 0.f };
		if (bAirborneMove && !Flight && GetMeasuredFlight(MoveAnimation, Measured.TakeOff, Measured.TouchDown))
		{
			Flight = &Measured;
		}
		if (Flight)
		{
			// In step with the leap: from the push off the floor (or, in the air, from the take-off itself) to the
			// clip's landing frame at the moment the feet meet the floor. UpdateMove keeps it in step as it flies.
			const bool bFromFloor = !Movement->IsFalling();
			StartAt = FMath::Max(0.f, Flight->TakeOff - (bFromFloor ? 0.06f : 0.f));
			const float Air = PredictSecondsToLand();
			Rate = FMath::Clamp((Flight->TouchDown - StartAt) / FMath::Max(Air, 0.1f), MinAirRate, MaxAirRate);
			AirClipTouchDown = Flight->TouchDown;
			AirClipRate = Rate;
			MoveDuration = Air + 0.4f; // The landing ends the move; this is only a backstop.
			BlendIn = bFromFloor ? 0.1f : 0.12f;
		}
		else if (MoveClipStart >= 0.f && MoveClipEnd > MoveClipStart)
		{
			// Only a window of a longer take (the back slide's slide, after its sprint).
			StartAt = MoveClipStart;
			Rate = (MoveClipEnd - MoveClipStart) / MoveDuration;
		}
		else if (Move == EDodgeMove::Corkscrew && bGroundSomersault)
		{
			StartAt = 0.1f; // The clip opens with a slow crouch; start where the hand reaches for the floor.
			Rate = (Length - StartAt) / MoveDuration;
		}
		else if (Move == EDodgeMove::Cartwheel)
		{
			// Skip the first slow shuffle; the move ends once he's back on his feet and the stand-up plays out
			// as it blends away. UpdateMove travels at the clip's own speed so the hands and feet stay planted.
			StartAt = FMath::Min(CartwheelClipStart, Length * 0.5f);
			Rate = (FMath::Min(CartwheelClipEnd, Length) - StartAt) / MoveDuration;
			CartwheelClipRate = Rate;
		}
		MoveMontage = PlayMoveClip(MoveAnimation, Rate, StartAt, BlendIn, BlendOut, Loops);
		bMoveUsesAnimation = MoveMontage.IsValid();
	}
	else if (IsInGroundMove() && GroundMovePose)
	{
		PlayMoveClip(GroundMovePose, 1.f, 0.f, 0.08f, 0.2f);
	}
	OnMoveStarted(Move);
}

UAnimMontage* ADodgeCharacter::PlayMoveClip(UAnimSequenceBase* Clip, float Rate, float StartAt, float BlendIn, float BlendOut,
	int32 Loops)
{
	UAnimInstance* Animation = GetMesh()->GetAnimInstance();
	if (!Animation || !Clip)
	{
		return nullptr;
	}
	return Animation->PlaySlotAnimationAsDynamicMontage(Clip, MoveSlot, BlendIn, BlendOut, Rate, FMath::Max(1, Loops), -1.f, StartAt);
}

float ADodgeCharacter::PredictSecondsToLand() const
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float Gravity = FMath::Max(1.f, -Movement->GetGravityZ());
	const float UpSpeed = Movement->PendingLaunchVelocity.IsNearlyZero() ? GetVelocity().Z : Movement->PendingLaunchVelocity.Z;
	const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	float Floor = DodgeArena::FloorTopZ;
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(DodgeLanding), false, this);
	if (GetWorld()->LineTraceSingleByObjectType(Hit, Feet + FVector(0.f, 0.f, 5.f), Feet - FVector(0.f, 0.f, 3000.f),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		Floor = Hit.ImpactPoint.Z;
	}
	const float Height = FMath::Max(0.f, Feet.Z - Floor);
	return (UpSpeed + FMath::Sqrt(FMath::Max(0.f, UpSpeed * UpSpeed + 2.f * Gravity * Height))) / Gravity;
}

UAnimSequenceBase* ADodgeCharacter::GetMoveAnimation(EDodgeMove Move) const
{
	switch (Move)
	{
	case EDodgeMove::Roll:  return RollAnimation;
	case EDodgeMove::Slide: return SlideAnimation;
	case EDodgeMove::Flip:  return FlipAnimation;
	case EDodgeMove::BackFlip:  return BackFlipAnimation;
	case EDodgeMove::Corkscrew: return CorkscrewAnimation;
	case EDodgeMove::Cartwheel: return CartwheelAnimation;
	case EDodgeMove::Escape:    return EscapeAnimation;
	case EDodgeMove::Slip:
		return CurrentSlip == EDodgeSlip::Back ? RetreatAnimation : CurrentSlip == EDodgeSlip::Left ? SlipLeftAnimation : SlipRightAnimation;
	case EDodgeMove::Landing:   return HardLandingAnimation;
	case EDodgeMove::Stand:
		return StandAnimations.IsValidIndex(static_cast<int32>(CurrentStand)) ? StandAnimations[static_cast<int32>(CurrentStand)].Get() : nullptr;
	default:                return nullptr;
	}
}

void ADodgeCharacter::UpdateMove(float DeltaSeconds)
{
	MoveElapsed += DeltaSeconds;
	const float T = FMath::Clamp(MoveElapsed / MoveDuration, 0.f, 1.f);
	UCharacterMovementComponent* Move = GetCharacterMovement();

	// An airborne clip stays in step with the leap: whatever the jump's height, air control or a pedestal below,
	// its landing frame arrives with the floor. If it would get there early, it all but holds the frame before it,
	// the legs reaching for the floor.
	UAnimInstance* MoveAnimationInstance = GetMesh()->GetAnimInstance();
	if (AirClipTouchDown > 0.f && Move->IsFalling() && MoveMontage.IsValid() && MoveAnimationInstance)
	{
		const float ClipLeft = AirClipTouchDown - MoveAnimationInstance->Montage_GetPosition(MoveMontage.Get());
		const float Wanted = ClipLeft > 0.02f
			? FMath::Clamp(ClipLeft / FMath::Max(PredictSecondsToLand(), 0.05f), MinAirRate, MaxAirRate) : 0.1f;
		AirClipRate = FMath::FInterpTo(AirClipRate, Wanted, DeltaSeconds, 12.f);
		MoveAnimationInstance->Montage_SetPlayRate(MoveMontage.Get(), AirClipRate);
	}

	switch (CurrentMove)
	{
	case EDodgeMove::Roll:
	{
		// A full forward turn, curling up (lower and smaller) in the middle of it.
		Move->MaxWalkSpeedCrouched = RollSpeed * GetGroundMoveScale(T, RollSpeed, RollSpeed);
		AddMovementInput(MoveDirection, 1.f);
		const float Angle = 2.f * PI * FMath::SmoothStep(0.f, 1.f, T);
		const float Curl = FMath::Sin(PI * T);
		if (!bMoveUsesAnimation)
		{
			ApplyBodyPose(FQuat(FVector::RightVector, Angle), FVector(0.f, 0.f, -40.f * Curl), 1.f - 0.45f * Curl);
		}
		break;
	}
	case EDodgeMove::Slide:
	{
		// Lean back about 70 degrees, feet first, and drop the hips near the floor. Slows as it goes.
		Move->MaxWalkSpeedCrouched = FMath::Lerp(SlideStartSpeed, SlideEndSpeed, T) * GetGroundMoveScale(T, SlideStartSpeed, SlideEndSpeed);
		AddMovementInput(MoveDirection, 1.f);
		const float Lean = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(FMath::Min(T / 0.15f, (1.f - T) / 0.2f), 0.f, 1.f));
		if (!bMoveUsesAnimation)
		{
			ApplyBodyPose(FQuat(FVector::RightVector, FMath::DegreesToRadians(-70.f) * Lean), FVector(0.f, 0.f, -61.f * Lean), 1.f);
		}
		break;
	}
	case EDodgeMove::Flip:
	case EDodgeMove::BackFlip:
	{
		// A full somersault (backwards for the backflip) with a slight tuck.
		const float Direction = CurrentMove == EDodgeMove::BackFlip ? -1.f : 1.f;
		const float Angle = Direction * 2.f * PI * FMath::InterpEaseInOut(0.f, 1.f, T, 2.f);
		const float Tuck = FMath::Sin(PI * T);
		if (!bMoveUsesAnimation)
		{
			ApplyBodyPose(FQuat(FVector::RightVector, Angle), FVector::ZeroVector, 1.f - 0.3f * Tuck);
		}
		break;
	}
	case EDodgeMove::Corkscrew:
	{
		// The side somersault runs along the floor, fastest as the legs go over, easing off as the feet come down.
		if (bGroundSomersault && !Move->IsFalling())
		{
			Move->MaxWalkSpeed = GroundSomersaultSpeed * (0.45f + 0.85f * FMath::Sin(PI * FMath::Min(T * 1.1f, 1.f)));
			AddMovementInput(MoveDirection, 1.f);
		}
		// A full twist about the body's long axis, tilted a little.
		const float Angle = 2.f * PI * FMath::InterpEaseInOut(0.f, 1.f, T, 2.f);
		if (!bMoveUsesAnimation)
		{
			ApplyBodyPose(FQuat(FVector::UpVector, Angle) * FQuat(FVector::ForwardVector, 0.4f * FMath::Sin(PI * T)),
				FVector::ZeroVector, 1.f);
		}
		break;
	}
	case EDodgeMove::Escape:
	{
		// A deep duck on the feet while weapons pass above, drifting as the clip's hips do.
		Move->MaxWalkSpeedCrouched = EscapeTravel.Size() / (MoveDuration / MoveTimeScale) * GetGroundMoveScale(T, 1.f, 1.f);
		AddMovementInput(MeshDriftToWorld(MoveDirection, EscapeTravel).GetSafeNormal2D(), 1.f);
		if (!bMoveUsesAnimation)
		{
			ApplyBodyPose(FQuat::Identity, FVector(0.f, 0.f, -40.f * FMath::Sin(PI * T)), 1.f);
		}
		break;
	}
	case EDodgeMove::Stagger:
	{
		// Pushed back across the floor as the clip's hips travel, so the feet stay planted.
		if (!Move->IsFalling())
		{
			Move->MaxWalkSpeed = StaggerTravel.Size() / MoveDuration;
			AddMovementInput(StaggerTravel.GetSafeNormal2D(), 1.f);
		}
		break;
	}
	case EDodgeMove::Combo:
	{
		// Ground combos run along the floor at their own speed; airborne ones fly on the leap's speed. Clips that keep
		// their hips' path (the spinning back kick, the uppercut after the backflip) are carried as their hips drift.
		if (bComboGrounded && !Move->IsFalling())
		{
			if (!LightMoveTravel.IsNearlyZero())
			{
				Move->MaxWalkSpeed = LightMoveTravel.Size2D() / MoveDuration;
				AddMovementInput(LightMoveTravel.GetSafeNormal2D(), 1.f);
			}
			else
			{
				Move->MaxWalkSpeed = ComboGroundSpeed;
				Move->MaxWalkSpeedCrouched = ComboGroundSpeed;
				if (ComboGroundSpeed > 0.f)
				{
					AddMovementInput(MoveDirection, 1.f);
				}
			}
		}
		// The bicycle kick's pedalling has no landing of its own: it blends back to the fall just before the feet
		// meet the floor, so the template's landing takes the weight.
		if (CurrentCombo == EDodgeCombo::BicycleKick && Move->IsFalling() && !bAirClipBlendingOut && MoveElapsed > 0.25f
			&& PredictSecondsToLand() < 0.2f && MoveMontage.IsValid() && MoveAnimationInstance)
		{
			bAirClipBlendingOut = true;
			MoveAnimationInstance->Montage_Stop(0.2f, MoveMontage.Get());
		}
		break;
	}
	case EDodgeMove::Stand:
		UpdateStand(DeltaSeconds);
		break;
	case EDodgeMove::Iaido:
		UpdateIaido(DeltaSeconds);
		return; // Ends itself when she has resheathed (or by EndMove from a hit).
	case EDodgeMove::Slip:
	case EDodgeMove::Landing:
	{
		// On the spot (the retreat steps back as its hips do; the hard landing settles a few cm).
		if (!Move->IsFalling())
		{
			Move->MaxWalkSpeed = LightMoveTravel.Size2D() / MoveDuration;
			if (!LightMoveTravel.IsNearlyZero())
			{
				AddMovementInput(LightMoveTravel.GetSafeNormal2D(), 1.f);
			}
		}
		break;
	}
	case EDodgeMove::Cartwheel:
	{
		if (bMoveUsesAnimation)
		{
			// Travel exactly as fast as the clip's planted hand or foot moves back under the body (measured
			// from A_Dodge_Cartwheel, cm/s of clip time every 0.1 s), so nothing skates across the stone.
			static const float ClipSpeed[] = { 90.f, 95.f, 150.f, 215.f, 285.f, 240.f, 180.f, 85.f, 160.f, 230.f,
				280.f, 220.f, 180.f, 120.f, 90.f, 45.f, 30.f };
			constexpr int32 Samples = UE_ARRAY_COUNT(ClipSpeed);
			const float ClipTime = CartwheelClipStart + T * MoveDuration * CartwheelClipRate;
			const float Index = FMath::Clamp(ClipTime * 10.f, 0.f, Samples - 1.001f);
			const int32 Low = FMath::FloorToInt(Index);
			const float Speed = FMath::Lerp(ClipSpeed[Low], ClipSpeed[Low + 1], Index - Low) * CartwheelClipRate * CartwheelTravelScale;
			Move->MaxWalkSpeed = Speed;
			Move->Velocity = MoveDirection.GetSafeNormal2D() * Speed + FVector(0.f, 0.f, Move->Velocity.Z);
			AddMovementInput(MoveDirection, 1.f);
		}
		else
		{
			// No clip: wheel over by code, a full turn about the body's forward axis.
			AddMovementInput(MoveDirection, 1.f);
			const float Angle = CartwheelClipSide * 2.f * PI * FMath::SmoothStep(0.f, 1.f, T);
			ApplyBodyPose(FQuat(FVector::ForwardVector, Angle), FVector::ZeroVector, 1.f);
		}
		break;
	}
	default:
		break;
	}

	if (T >= 1.f)
	{
		EndMove();
	}
}

void ADodgeCharacter::EndMove(float BlendOutSeconds)
{
	const EDodgeMove Ended = CurrentMove;
	if (Ended == EDodgeMove::Stand)
	{
		OnStandEnded();
	}
	CurrentMove = EDodgeMove::None;
	MoveAnimationOverride = nullptr;
	MoveVariantName = nullptr;
	MoveClipStart = -1.f;
	MoveClipEnd = -1.f;
	AirClipTouchDown = -1.f;
	if (Ended == EDodgeMove::Iaido)
	{
		// Cut short (a hit) before her draw was scored: the blades she did cut still count.
		if (IaidoPhase == EIaido::Cut && !bIaidoScored)
		{
			bIaidoScored = true;
			if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
			{
				GameMode->RegisterSteelCut(IaidoCutAt, IaidoPerfectBlades, true);
				GameMode->RegisterSteelCut(IaidoCutAt, IaidoBlades, false);
			}
		}
		IaidoPhase = EIaido::Ready;
		SetKatanaInHand(false);
	}
	if (Ended == EDodgeMove::Corkscrew && bGroundSomersault)
	{
		UCharacterMovementComponent* Move = GetCharacterMovement();
		Move->MaxAcceleration = DefaultMaxAcceleration;
		Move->MaxWalkSpeed = DefaultMaxWalkSpeed;
		GroundMoveCooldownRemaining = GroundMoveCooldown;
	}
	bGroundSomersault = false;

	if (Ended == EDodgeMove::Roll || Ended == EDodgeMove::Slide || Ended == EDodgeMove::Escape)
	{
		UnCrouch();
		UCharacterMovementComponent* Move = GetCharacterMovement();
		Move->MaxAcceleration = DefaultMaxAcceleration;
		Move->MaxWalkSpeedCrouched = DefaultMaxWalkSpeedCrouched;
		GroundMoveCooldownRemaining = GroundMoveCooldown;
	}
	if (Ended == EDodgeMove::Combo)
	{
		UCharacterMovementComponent* Move = GetCharacterMovement();
		if (bComboLow)
		{
			UnCrouch();
		}
		Move->MaxAcceleration = DefaultMaxAcceleration;
		Move->MaxWalkSpeed = DefaultMaxWalkSpeed;
		Move->MaxWalkSpeedCrouched = DefaultMaxWalkSpeedCrouched;
		GroundMoveCooldownRemaining = bComboGrounded ? GroundMoveCooldown : 0.f;
		bComboLow = false;
		bComboGrounded = false;
	}
	if (Ended == EDodgeMove::Stagger || Ended == EDodgeMove::Slip || Ended == EDodgeMove::Landing)
	{
		UCharacterMovementComponent* Move = GetCharacterMovement();
		Move->MaxAcceleration = DefaultMaxAcceleration;
		Move->MaxWalkSpeed = DefaultMaxWalkSpeed;
	}
	LightMoveTravel = FVector::ZeroVector;
	bComboLanded = false;
	bAirClipBlendingOut = false;
	if (Ended == EDodgeMove::Cartwheel)
	{
		UCharacterMovementComponent* Move = GetCharacterMovement();
		Move->MaxAcceleration = DefaultMaxAcceleration;
		Move->MaxWalkSpeed = DefaultMaxWalkSpeed;
		GroundMoveCooldownRemaining = GroundMoveCooldown;
	}
	GetCharacterMovement()->bOrientRotationToMovement = true;
	if (Ended != EDodgeMove::None)
	{
		if (UAnimInstance* Animation = GetMesh()->GetAnimInstance())
		{
			Animation->StopSlotAnimation(BlendOutSeconds, MoveSlot);
		}
	}
	bMoveUsesAnimation = false;
	ResetBodyPose();
}

void ADodgeCharacter::ApplyBodyPose(const FQuat& Rotation, const FVector& Offset, float Scale)
{
	// The base offset is where the mesh normally sits (the character updates it when crouching).
	const FVector BaseLocation = GetBaseTranslationOffset();
	const FQuat BaseRotation = GetBaseRotationOffset();
	const FVector Hips = BaseLocation + FVector(0.f, 0.f, HipHeight);

	const FVector Location = Hips + Offset + Rotation.RotateVector((BaseLocation - Hips) * Scale);
	GetMesh()->SetRelativeLocationAndRotation(Location, Rotation * BaseRotation);
	GetMesh()->SetRelativeScale3D(FVector(Scale));
}

void ADodgeCharacter::ResetBodyPose()
{
	GetMesh()->SetRelativeLocationAndRotation(GetBaseTranslationOffset(), GetBaseRotationOffset());
	GetMesh()->SetRelativeScale3D(FVector::OneVector);
}

void ADodgeCharacter::Landed(const FHitResult& Hit)
{
	// Velocity still holds the fall here: land harder, thud louder.
	const float FallSpeed = -GetVelocity().Z;
	const FVector LandVelocity = GetVelocity();
	Super::Landed(Hit);
	bAirFlipUsed = false;
	CloudStepsUsed = 0;
	if (!bDead)
	{
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Land, FMath::GetMappedRangeValueClamped(
			FVector2D(300.f, 1400.f), FVector2D(0.25f, 1.f), FallSpeed));
		OnLandFoley(FallSpeed);
		if (FallSpeed > 450.f)
		{
			const float Strength = FMath::GetMappedRangeValueClamped(FVector2D(450.f, 1400.f), FVector2D(0.6f, 1.3f), FallSpeed);
			DodgeFX::Dust(this, GetFeetLocation(), FMath::RoundToInt(6.f + 6.f * Strength), 320.f * Strength, Strength);
		}
		// A big landing (out of a flip, not a hop) dips the camera and gives it a short, soft shake.
		if (FallSpeed > 650.f)
		{
			const float Weight = FMath::GetMappedRangeValueClamped(FVector2D(650.f, 1500.f), FVector2D(0.f, 1.f), FallSpeed);
			AddCameraTrauma(0.1f + 0.18f * Weight);
			AddCameraKick(-FVector::UpVector, 3.f + 6.f * Weight);
		}
		// Only big drops (flips, corkscrews) thump the gamepad; a plain jump stays quiet.
		if (FallSpeed > 700.f)
		{
			if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
			{
				PlayerController->Rumble(FMath::GetMappedRangeValueClamped(FVector2D(700.f, 1400.f), FVector2D(0.2f, 0.45f), FallSpeed), 0.12f);
			}
		}
	}
	UAnimInstance* LandAnimation = GetMesh()->GetAnimInstance();
	if (CurrentMove == EDodgeMove::Combo && CurrentCombo == EDodgeCombo::FlipUppercut && !bComboGrounded && !bComboLanded
		&& MoveElapsed > 0.3f * MoveDuration && MoveMontage.IsValid() && LandAnimation)
	{
		// The backflip uppercut lands into its second half on the floor: the charge forward and the rising punch.
		// The clip's hips carry that charge (kept from the touchdown on), so the body travels as they do.
		bComboLanded = true;
		bComboGrounded = true;
		AirClipTouchDown = -1.f;
		const float Position = LandAnimation->Montage_GetPosition(MoveMontage.Get());
		LandAnimation->Montage_SetPlayRate(MoveMontage.Get(), UppercutTailRate);
		MoveElapsed = 0.f;
		MoveDuration = FMath::Max((MoveMontage->GetPlayLength() - Position) / UppercutTailRate, 0.1f);
		LightMoveTravel = GetActorForwardVector().GetSafeNormal2D() * UppercutTravelForward;
		GetCharacterMovement()->Velocity *= FVector(0.f, 0.f, 1.f);
		return;
	}
	if (CurrentMove == EDodgeMove::Flip || CurrentMove == EDodgeMove::BackFlip
		|| (CurrentMove == EDodgeMove::Corkscrew && !bGroundSomersault)
		|| (CurrentMove == EDodgeMove::Combo && !bComboGrounded && MoveElapsed > 0.4f * MoveDuration)
		|| (CurrentMove == EDodgeMove::Stand && CurrentStand == EDodgeStand::Hop))
	{
		// The move is over (the player is free at once), but its clip plays on through the landing as it blends
		// away: the knees bend and take the weight instead of the body snapping upright.
		float BlendOut = 0.2f;
		UAnimInstance* Animation = GetMesh()->GetAnimInstance();
		if (AirClipTouchDown > 0.f && MoveMontage.IsValid() && Animation)
		{
			const float Tail = MoveMontage->GetPlayLength() - Animation->Montage_GetPosition(MoveMontage.Get());
			Animation->Montage_SetPlayRate(MoveMontage.Get(), LandingTailRate);
			BlendOut = FMath::Clamp(Tail / LandingTailRate, 0.18f, 0.32f);
		}
		EndMove(BlendOut);
	}
	// From a big aerial or a long drop: the heavy landing instead of the clip's own (not after a small jump).
	if (!bDead && FallSpeed >= HardLandingSpeed && HardLandingAnimation && !IsPerformingMove())
	{
		StartHardLanding();
	}
	// On snow and ice: a spray, and the hard landing skids a little along his momentum.
	OnSnowLanding(FallSpeed, LandVelocity);
}

void ADodgeCharacter::StartHardLanding()
{
	GetCharacterMovement()->Velocity *= FVector(0.f, 0.f, 1.f);
	CurrentSlip = EDodgeSlip::Right;
	MoveAnimationOverride = nullptr;
	StartMove(EDodgeMove::Landing, HardLandingAnimation->GetPlayLength() / FMath::Max(HardLandingPlayRate, 0.1f),
		GetActorForwardVector());
}

bool ADodgeCharacter::ReleaseLightMove()
{
	if (!IsPerformingMove())
	{
		return true;
	}
	float Committed = -1.f;
	if (CurrentMove == EDodgeMove::Slip)
	{
		Committed = CurrentSlip == EDodgeSlip::Back ? RetreatCancelSeconds : SlipCancelSeconds;
	}
	else if (CurrentMove == EDodgeMove::Landing)
	{
		Committed = HardLandingCancelSeconds;
	}
	else if (IsTaunting())
	{
		Committed = TauntCommitSeconds;
	}
	else if (CurrentMove == EDodgeMove::Stand)
	{
		Committed = GetStandCommitSeconds();
	}
	if (Committed >= 0.f && MoveElapsed >= Committed)
	{
		EndMove(0.15f);
		return true;
	}
	return false;
}

bool ADodgeCharacter::SteerOutOfMove(const FVector& Input)
{
	if (!IsPerformingMove())
	{
		return true;
	}
	if (CurrentMove == EDodgeMove::Iaido)
	{
		SteerHeroArt(Input); // She turns in place to it; she never walks out of the stance.
		return false;
	}
	if (Input.IsNearlyZero())
	{
		return false;
	}
	float After = -1.f;
	if (CurrentMove == EDodgeMove::Slip)
	{
		// Once the head is back on line (the retreat: once the step back is done).
		After = MoveDuration * (CurrentSlip == EDodgeSlip::Back ? 0.45f : 0.55f);
	}
	else if (CurrentMove == EDodgeMove::Landing)
	{
		After = HardLandingSteerSeconds;
	}
	else if (IsTaunting())
	{
		After = TauntCommitSeconds;
	}
	else if (CurrentMove == EDodgeMove::Stand)
	{
		// Out of stand mode (the button let go), the stick walks him off once the dodge has done its work.
		const float Committed = GetStandCommitSeconds();
		After = Committed < 0.f ? -1.f : Committed + 0.1f;
	}
	if (After >= 0.f && MoveElapsed >= After)
	{
		EndMove(0.22f);
		return true;
	}
	return false;
}

bool ADodgeCharacter::TrySlip(const FVector& Direction)
{
	if (bDead || GetCharacterMovement()->IsFalling() || !ReleaseLightMove() || IsPerformingMove())
	{
		return false;
	}
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector Along = Direction.GetSafeNormal2D();
	EDodgeSlip Slip = EDodgeSlip::Right;
	bool bChosen = false;
	if (!Along.IsNearlyZero())
	{
		const float Ahead = FVector::DotProduct(Along, Forward);
		const float Side = FVector::DotProduct(Along, Right);
		if (Ahead < -0.5f && RetreatAnimation)
		{
			Slip = EDodgeSlip::Back;
			bChosen = true;
		}
		else if (FMath::Abs(Side) > 0.4f)
		{
			Slip = Side > 0.f ? EDodgeSlip::Right : EDodgeSlip::Left;
			bChosen = true;
		}
	}
	if (!bChosen)
	{
		// Ahead or no direction: slip off the line of the nearest weapon coming at him, to the side it will not pass.
		float Nearest = TNumericLimits<float>::Max();
		for (const FWatchedWeapon& Watched : WatchedWeapons)
		{
			const AActor* Weapon = Watched.Weapon.Get();
			if (!Weapon || Watched.bDone)
			{
				continue;
			}
			const FVector Velocity = Weapon->GetVelocity();
			const FVector ToMe = GetActorLocation() - Weapon->GetActorLocation();
			if (Velocity.SizeSquared() < 100.f || FVector::DotProduct(ToMe, Velocity) <= 0.f || ToMe.SizeSquared() >= Nearest)
			{
				continue;
			}
			Nearest = ToMe.SizeSquared();
			// Where it passes closest, and on which side of him.
			const FVector Passes = Weapon->GetActorLocation() + Velocity * (FVector::DotProduct(ToMe, Velocity) / Velocity.SizeSquared());
			Slip = FVector::DotProduct(Passes - GetActorLocation(), Right) > 0.f ? EDodgeSlip::Left : EDodgeSlip::Right;
		}
	}
	UAnimSequenceBase* Clip = Slip == EDodgeSlip::Back ? RetreatAnimation.Get()
		: Slip == EDodgeSlip::Left ? SlipLeftAnimation.Get() : SlipRightAnimation.Get();
	if (!Clip || Clip->GetPlayLength() <= 0.f)
	{
		return false;
	}
	CurrentSlip = Slip;
	MoveAnimationOverride = nullptr;
	GetCharacterMovement()->Velocity *= FVector(0.2f, 0.2f, 1.f);
	const float Rate = Slip == EDodgeSlip::Back ? RetreatPlayRate : SlipPlayRate;
	StartMove(EDodgeMove::Slip, Clip->GetPlayLength() / Rate, Forward);
	LightMoveTravel = Slip == EDodgeSlip::Back ? -Forward * RetreatTravelBack : FVector::ZeroVector;
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.45f, Slip == EDodgeSlip::Back ? 0.95f : 1.3f);
	return true;
}

bool ADodgeCharacter::TryTaunt()
{
	return !GetCharacterMovement()->IsFalling() && TryCombo(EDodgeCombo::Taunt, FVector::ZeroVector);
}

// ---- Hits -----------------------------------------------------------------------------------

TConstArrayView<ADodgeCharacter::FBodyPartBones> ADodgeCharacter::GetBodyPartBones()
{
	// The hidden mannequin does the animating (James copies its pose), so its bones are the body. The radii are a
	// little slimmer than the limbs look: a blade that seems to graze him is a dodge, never a cheap hit.
	static const FBodyPartBones Parts[] = {
		{ TEXT("pelvis"), TEXT("spine_03"), 15.f, 0.f },
		{ TEXT("spine_03"), TEXT("neck_01"), 14.f, 0.f },
		{ TEXT("neck_01"), TEXT("head"), 10.f, 14.f },
		{ TEXT("upperarm_l"), TEXT("lowerarm_l"), 6.f, 0.f },
		{ TEXT("lowerarm_l"), TEXT("hand_l"), 5.f, 8.f },
		{ TEXT("thigh_l"), TEXT("calf_l"), 8.f, 0.f },
		{ TEXT("calf_l"), TEXT("foot_l"), 6.f, 0.f },
		{ TEXT("foot_l"), TEXT("ball_l"), 5.f, 6.f },
		{ TEXT("upperarm_r"), TEXT("lowerarm_r"), 6.f, 0.f },
		{ TEXT("lowerarm_r"), TEXT("hand_r"), 5.f, 8.f },
		{ TEXT("thigh_r"), TEXT("calf_r"), 8.f, 0.f },
		{ TEXT("calf_r"), TEXT("foot_r"), 6.f, 0.f },
		{ TEXT("foot_r"), TEXT("ball_r"), 5.f, 6.f },
	};
	return Parts;
}

const TArray<ADodgeCharacter::FBodyPart>& ADodgeCharacter::GetBodyParts() const
{
	// Built once a frame, and again if the pose was finalized since (a weapon ticking after the mesh sees this frame's
	// body even if something read last frame's earlier on).
	if (BodyPartsFrame == GFrameCounter && !bBodyPoseChanged)
	{
		return BodyParts;
	}
	BodyPartsFrame = GFrameCounter;
	bBodyPoseChanged = false;
	BodyParts.Reset();

	const USkeletalMeshComponent* Body = GetMesh();
	const USkeletalMesh* Mesh = Body ? Body->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh)
	{
		return BodyParts;
	}
	const TConstArrayView<FBodyPartBones> Table = GetBodyPartBones();
	if (BodyBonesMesh.Get() != Mesh || BodyBoneIndices.Num() != 2 * Table.Num())
	{
		// The bone names, as indices, once per mesh.
		BodyBonesMesh = Mesh;
		BodyBoneIndices.Reset(2 * Table.Num());
		for (const FBodyPartBones& Part : Table)
		{
			BodyBoneIndices.Add(Body->GetBoneIndex(Part.From));
			BodyBoneIndices.Add(Body->GetBoneIndex(Part.To));
		}
	}
	const FTransform& ToWorld = Body->GetComponentTransform();
	const TArray<FTransform>& Pose = Body->GetComponentSpaceTransforms();
	for (int32 Index = 0; Index < Table.Num(); ++Index)
	{
		const int32 From = BodyBoneIndices[2 * Index];
		const int32 To = BodyBoneIndices[2 * Index + 1];
		if (!Pose.IsValidIndex(From) || !Pose.IsValidIndex(To))
		{
			continue;
		}
		const FVector A = ToWorld.TransformPosition(Pose[From].GetLocation());
		FVector B = ToWorld.TransformPosition(Pose[To].GetLocation());
		if (Table[Index].Extend > 0.f)
		{
			// The bone ends at the joint: carry on past it (the hand, the toes, the top of the head).
			B += (B - A).GetSafeNormal() * Table[Index].Extend;
		}
		BodyParts.Add({ A, B, Table[Index].Radius });
	}
	return BodyParts;
}

void ADodgeCharacter::TickAfterPose(AActor* Other)
{
	if (Other && Other != this && GetMesh())
	{
		Other->AddTickPrerequisiteComponent(GetMesh());
	}
}

void ADodgeCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetMesh() && BoneFinalizedHandle.IsValid())
	{
		GetMesh()->UnregisterOnBoneTransformsFinalizedDelegate(BoneFinalizedHandle);
		BoneFinalizedHandle.Reset();
	}
	if (GetWorld() && ActorSpawnedHandle.IsValid())
	{
		GetWorld()->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		ActorSpawnedHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

bool ADodgeCharacter::SweepHitsBody(const FVector& A, const FVector& B, float Radius, FVector* OutPoint) const
{
	constexpr float HitForgiveness = 12.f;
	// Under the shield the bubble is what a blade meets.
	if (ShieldRemaining > 0.f)
	{
		const FVector Centre = GetActorLocation();
		const FVector Closest = FMath::ClosestPointOnSegment(Centre, A, B);
		if (FVector::Dist(Closest, Centre) <= 115.f + Radius)
		{
			if (OutPoint)
			{
				*OutPoint = Closest;
			}
			return true;
		}
		return false;
	}
	const TArray<FBodyPart>& Parts = GetBodyParts();
	if (Parts.IsEmpty())
	{
		// No skeleton to test against: fall back to the capsule.
		const float Gap = FMath::Min(GetGapToSphere(A, Radius), GetGapToSphere(B, Radius));
		if (Gap <= 0.f && OutPoint)
		{
			*OutPoint = B;
		}
		return Gap <= 0.f;
	}
	for (const FBodyPart& Piece : Parts)
	{
		FVector OnPath, OnBody;
		FMath::SegmentDistToSegmentSafe(A, B, Piece.A, Piece.B, OnPath, OnBody);
		// A little forgiving, as action games are: a blade must sink a few cm into a limb to count, so a pass
		// that only kisses the outline (a roll that is still dropping) is a dodge, not a hit.
		if (FVector::Dist(OnPath, OnBody) <= FMath::Max(Piece.Radius + Radius - HitForgiveness, 4.f))
		{
			if (OutPoint)
			{
				*OutPoint = OnPath;
			}
			return true;
		}
	}
	return false;
}

float ADodgeCharacter::GetGapToSphere(const FVector& Center, float Radius) const
{
	const TArray<FBodyPart>& Parts = GetBodyParts();
	if (!Parts.IsEmpty())
	{
		float Best = TNumericLimits<float>::Max();
		for (const FBodyPart& Piece : Parts)
		{
			const FVector Closest = FMath::ClosestPointOnSegment(Center, Piece.A, Piece.B);
			Best = FMath::Min(Best, FVector::Dist(Center, Closest) - Piece.Radius - Radius);
		}
		return Best;
	}

	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const float CapsuleRadius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FVector CapsuleCenter = Capsule->GetComponentLocation();
	const FVector Axis(0.f, 0.f, FMath::Max(HalfHeight - CapsuleRadius, 0.f));

	const FVector Closest = FMath::ClosestPointOnSegment(Center, CapsuleCenter - Axis, CapsuleCenter + Axis);
	return FVector::Dist(Center, Closest) - CapsuleRadius - Radius;
}

// ---- Super Speed's defence (25 Dec 2026) ------------------------------------------------------------
// The power used to make him faster and nothing else, so a sped-up James ran into the blades he couldn't read in
// time. Now speed is the dodge: moving fast, a blade that reaches him meets only the afterimage he left behind. It
// scores (TOO FAST), but less than reading the blade and dodging it close, and standing still he is hit as ever.

bool ADodgeCharacter::OutrunsHit(float SpeedBlend, EDodgeMove Move, bool bTaunting, bool bStandMode, float Speed2D, float BoostedRunSpeed)
{
	// Only while the power is really on (not in its first or last moments), and never planted.
	if (SpeedBlend < 0.5f || bStandMode)
	{
		return false;
	}
	switch (Move)
	{
	case EDodgeMove::None:
		break; // Running (or a plain jump off the run): only fast enough counts.
	case EDodgeMove::Stand:   // Feet planted.
	case EDodgeMove::Stagger: // Already knocked back.
	case EDodgeMove::Landing: // A heavy crouch on the spot.
	case EDodgeMove::Iaido:   // Kaede rooted in her stance (or resheathing).
		return false;
	case EDodgeMove::Combo:
		return !bTaunting; // The taunt stands wide open on purpose.
	default:
		return true; // Rolls, slides, flips, cartwheels, slips, kicks: every dodge move is a blur at this speed.
	}
	return BoostedRunSpeed > 0.f && Speed2D >= OutrunRunFraction * BoostedRunSpeed;
}

bool ADodgeCharacter::IsOutrunning() const
{
	if (bDead)
	{
		return false;
	}
	const ADodgeGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	if (!GameMode || GameMode->GetSpeedRemaining() <= 0.f)
	{
		return false;
	}
	return OutrunsHit(GameMode->GetSpeedBlend(), CurrentMove, IsTaunting(), IsInStandMode(), GetVelocity().Size2D(),
		DefaultMaxWalkSpeed * FMath::Max(GameMode->GetSpeedRunScale(), 1.f));
}

bool ADodgeCharacter::TryOutrunHit(const FVector& Where, const FVector& WeaponVelocity, bool bIcicle)
{
	if (!IsOutrunning())
	{
		return false;
	}
	++OutrunCount;
	// The afterimage he leaves where it went through, a soft whoosh and the lightest buzz: no flinch, no hit-stop.
	if (ADodgePowerFX* PowerFX = ADodgePowerFX::Get(this))
	{
		PowerFX->OnOutrun(Where, WeaponVelocity);
	}
	ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::NearMiss, Where, 0.7f, 1.35f);
	if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
	{
		PlayerController->Rumble(0.18f, 0.08f);
	}
	if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		GameMode->RegisterOutrun(Where, bIcicle);
	}
	return true;
}

bool ADodgeCharacter::RunOutrunSelfTest()
{
	bool bAll = true;
	auto Check = [&bAll](bool bOk, const TCHAR* What)
	{
		UE_LOG(LogTemp, Display, TEXT("DodgeOutrun: selftest %s: %s"), bOk ? TEXT("ok  ") : TEXT("FAIL"), What);
		bAll &= bOk;
	};
	constexpr float Boosted = 750.f * 1.36f;
	Check(OutrunsHit(1.f, EDodgeMove::None, false, false, Boosted, Boosted), TEXT("sped up, running flat out: a blade goes through"));
	Check(OutrunsHit(1.f, EDodgeMove::None, false, false, Boosted * 0.6f, Boosted), TEXT("sped up, running at 60%: through"));
	Check(!OutrunsHit(1.f, EDodgeMove::None, false, false, 0.f, Boosted), TEXT("sped up, standing still: hit"));
	Check(!OutrunsHit(1.f, EDodgeMove::None, false, false, Boosted * 0.4f, Boosted), TEXT("sped up, barely moving (40%): hit"));
	Check(!OutrunsHit(1.f, EDodgeMove::None, false, true, Boosted, Boosted), TEXT("sped up, in stand mode: hit"));
	Check(!OutrunsHit(1.f, EDodgeMove::Stand, false, false, 0.f, Boosted), TEXT("sped up, a stand dodge: hit"));
	Check(OutrunsHit(1.f, EDodgeMove::Roll, false, false, 0.f, Boosted) && OutrunsHit(1.f, EDodgeMove::Flip, false, false, 0.f, Boosted)
		&& OutrunsHit(1.f, EDodgeMove::Slip, false, false, 0.f, Boosted), TEXT("sped up, any dodge move (roll, flip, slip): through"));
	Check(!OutrunsHit(1.f, EDodgeMove::Stagger, false, false, Boosted, Boosted) && !OutrunsHit(1.f, EDodgeMove::Landing, false, false, Boosted, Boosted),
		TEXT("a stagger or a hard landing: hit"));
	Check(OutrunsHit(1.f, EDodgeMove::Combo, false, false, 0.f, Boosted) && !OutrunsHit(1.f, EDodgeMove::Combo, true, false, 0.f, Boosted),
		TEXT("a combo goes through, the taunt does not"));
	Check(!OutrunsHit(0.f, EDodgeMove::Roll, false, false, Boosted, Boosted) && !OutrunsHit(0.3f, EDodgeMove::None, false, false, Boosted, Boosted),
		TEXT("no Super Speed (or only its fading edge): hit"));
	return bAll;
}

bool ADodgeCharacter::TryTakeHit(const FVector& ProjectileVelocity)
{
	if (bDead || bGodMode || InvulnerableRemaining > 0.f)
	{
		return false;
	}

	// The shield takes the hit instead: the weapon shatters on the bubble.
	if (ShieldRemaining > 0.f)
	{
		ShieldRemaining = 0.f;
		InvulnerableRemaining = 0.5f;
		const FVector Toward = -ProjectileVelocity.GetSafeNormal();
		const FVector Impact = GetActorLocation() + Toward * 110.f + FVector(0.f, 0.f, 20.f);
		DodgeFX::Sparks(this, Impact, Toward + FVector(0.f, 0.f, 0.3f), FLinearColor(0.3f, 0.85f, 1.f), 16, 700.f, 0.8f);
		ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Clang, Impact, 1.f, 0.85f);
		// The bubble takes it, but he still feels it: a flinch away from the blow, a beat of hit-stop, a jolt.
		const FVector BlowAt = PendingHitContactFrame == GFrameCounter ? PendingHitContact : Impact;
		const FVector OnBody = GetActorLocation() + (BlowAt - GetActorLocation()).GetSafeNormal2D() * 25.f
			+ FVector(0.f, 0.f, FMath::Clamp(BlowAt.Z - GetActorLocation().Z, -40.f, 60.f));
		ReactToBlow(OnBody, ProjectileVelocity.GetSafeNormal(), 0.4f);
		PlayFlinch(GetActorLocation() - ProjectileVelocity.GetSafeNormal2D() * 200.f);
		AddCameraKick(ProjectileVelocity.GetSafeNormal2D(), 7.f, -1.5f);
		AddCameraTrauma(0.22f);
		if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
		{
			PlayerController->Rumble(0.5f, 0.2f);
			PlayerController->TriggerHitStop(0.05f);
		}
		if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
		{
			GameMode->AddCallout(TEXT("SHIELD BLOCKED IT"), FLinearColor(0.4f, 0.85f, 1.f));
		}
		return true;
	}

	// Practice (24 Dec 2026): NO DAMAGE keeps every life (the hit lands as a flinch, no stagger), and with damage on the
	// last life is never lost: the hearts fill up again instead, so practice never ends in a game over.
	ADodgeGameMode* HitGameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const bool bPractice = HitGameMode && HitGameMode->IsPractice();
	if (bPractice && HitGameMode->GetPracticeOptions().bNoDamage)
	{
		// No damage: the hit is counted and felt (a flinch, sparks, a jolt), but it neither costs a life nor staggers
		// him, so a heavy volley can never lock him out of the move he is practising.
		LastHitRealTime = DodgeAutopilot::RealSeconds();
		HitGameMode->NotifyPlayerHit();
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Hit);
		const FVector Contact = TakeHitContact(ProjectileVelocity);
		ReactToBlow(Contact, ProjectileVelocity.GetSafeNormal(), 0.6f);
		PlayFlinch(GetActorLocation() - ProjectileVelocity.GetSafeNormal2D() * 200.f);
		DodgeFX::Sparks(this, Contact, ProjectileVelocity.GetSafeNormal2D() + FVector(0.f, 0.f, 0.3f), FLinearColor(1.f, 0.35f, 0.1f), 6, 600.f, 0.6f);
		AddCameraTrauma(0.25f);
		AddCameraKick(ProjectileVelocity.GetSafeNormal2D(), 7.f, -1.5f);
		if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
		{
			PlayerController->Rumble(0.6f, 0.2f);
		}
		InvulnerableRemaining = 0.5f;
		return true;
	}
	Lives = FMath::Max(0, Lives - 1);
	if (bPractice && Lives == 0)
	{
		Lives = MaxLives;
		HitGameMode->NotePracticeRefill();
	}
	LastHitRealTime = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.

	if (HitGameMode)
	{
		HitGameMode->NotifyPlayerHit();
	}
	ADodgeGameMode::PlayDodgeSound(this, Lives == 0 ? EDodgeSound::Death : EDodgeSound::Hit);
	// The camera is knocked the way the blow travels, and shakes hard for a moment.
	AddCameraTrauma(Lives == 0 ? 0.85f : 0.6f);
	AddCameraKick(ProjectileVelocity.GetSafeNormal2D(), Lives == 0 ? 22.f : 14.f, Lives == 0 ? -4.f : -2.5f);
	if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(GetController()))
	{
		PlayerController->TriggerHitStop(Lives == 0 ? 0.16f : 0.09f);
		PlayerController->Rumble(1.f, Lives == 0 ? 0.7f : 0.4f);
	}

	const FVector HitDirection = ProjectileVelocity.GetSafeNormal2D();

	// The struck part of the body snaps away from the blow (the fatal one hardest), over the reaction clip.
	const FVector Contact = TakeHitContact(ProjectileVelocity);
	ReactToBlow(Contact, ProjectileVelocity.GetSafeNormal(), Lives == 0 ? 1.45f : 1.f);

	// A short spray of sparks where the blade struck, out the far side.
	DodgeFX::Sparks(this, Contact, HitDirection + FVector(0.f, 0.f, 0.3f), FLinearColor(1.f, 0.35f, 0.1f), Lives == 0 ? 14 : 9, 650.f, 0.7f);
	if (Lives == 0)
	{
		Die(HitDirection);
	}
	else
	{
		if (IsPerformingMove())
		{
			EndMove();
		}
		// Stagger back on the feet, the way the weapon was travelling, with a real hit reaction.
		static const FVector2D HitDrifts[] = { { 0.f, -104.f }, { 0.f, 150.f }, { -116.f, 0.f }, { 104.f, 0.f } };
		const int32 Reaction = PickReaction(HitDirection, HitDrifts, HitAnimations);
		if (Reaction != INDEX_NONE)
		{
			const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
			StaggerTravel = MeshDriftToWorld(Forward, HitDrifts[Reaction]);
			GetCharacterMovement()->Velocity *= FVector(0.2f, 0.2f, 1.f);
			MoveAnimationOverride = HitAnimations[Reaction];
			StartMove(EDodgeMove::Stagger, HitAnimations[Reaction]->GetPlayLength() / HitReactionPlayRate, Forward);
		}
		InvulnerableRemaining = InvulnerableSeconds;
	}
	return true;
}

int32 ADodgeCharacter::PickReaction(const FVector& PushDirection, const FVector2D* Drifts,
	const TArray<TObjectPtr<UAnimSequenceBase>>& Clips) const
{
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	int32 Best = INDEX_NONE;
	float BestDot = -2.f;
	for (int32 Index = 0; Index < Clips.Num(); ++Index)
	{
		if (!Clips[Index])
		{
			continue;
		}
		const FVector Drift = MeshDriftToWorld(Forward, Drifts[Index]).GetSafeNormal2D();
		const float Dot = FVector::DotProduct(Drift, PushDirection);
		if (Dot > BestDot)
		{
			BestDot = Dot;
			Best = Index;
		}
	}
	return Best;
}

void ADodgeCharacter::Die(const FVector& HitDirection)
{
	if (IsPerformingMove())
	{
		EndMove();
	}
	bDead = true;
	InvulnerableRemaining = 0.f;

	// Stop dead where the blow landed (still falling if in the air) and let nothing else touch the body.
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->Velocity *= FVector(0.f, 0.f, 1.f);
	Movement->bOrientRotationToMovement = false;
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Skin->SetVisibility(true);

	// Fall the way the blow pushes: a real death fall, holding its last pose on the floor.
	static const FVector2D DeathDrifts[] = { { -13.f, -82.f }, { -7.f, 127.f }, { 88.f, -12.f }, { -127.f, 23.f } };
	const int32 Fall = PickReaction(HitDirection, DeathDrifts, DeathAnimations);
	// Each clip starts just before its collapse (the clips spend a second or more wobbling first), blends in from
	// the current pose, and holds its last frame on the floor.
	static const float DeathStarts[] = { 1.0f, 0.4f, 0.6f, 0.6f };
	UAnimInstance* Animation = GetMesh()->GetAnimInstance();
	if (Fall != INDEX_NONE && Animation)
	{
		if (UAnimMontage* Montage = UAnimMontage::CreateSlotAnimationAsDynamicMontage(DeathAnimations[Fall], MoveSlot, 0.2f, 0.2f, 1.f, 1))
		{
			Montage->bEnableAutoBlendOut = false;
			Animation->Montage_Play(Montage, DeathPlayRate, EMontagePlayReturnType::MontageLength, DeathStarts[Fall]);
		}

		// When the body reaches the floor (clip seconds, from the hips' height in each clip): a heavy thump and dust.
		static const float FloorTimes[] = { 2.15f, 2.15f, 1.55f, 1.95f };
		const float Delay = (FloorTimes[Fall] - DeathStarts[Fall]) / DeathPlayRate;
		FTimerHandle FallTimer;
		GetWorldTimerManager().SetTimer(FallTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			const FVector Hips = GetMesh()->GetBoneLocation(TEXT("pelvis"));
			const FVector Floor(Hips.X, Hips.Y, GetFeetLocation().Z);
			ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::BodyFall, Floor, 1.f);
			DodgeFX::Dust(this, Floor, 12, 380.f, 1.2f);
		}), Delay, false);
	}

	if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		GameMode->NotifyPlayerDied();
	}
}

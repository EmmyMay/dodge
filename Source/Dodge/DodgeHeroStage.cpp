#include "DodgeHeroStage.h"

#include "DodgeFX.h"
#include "DodgeHero.h"
#include "DodgeLauncher.h"
#include "DodgeRetargetAnimInstance.h"
#include "DodgeShadowClone.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Retargeter/IKRetargeter.h"

namespace
{
	// The turntable: one hero every 120 degrees, an ellipse a little deeper than it is wide.
	constexpr float StepDegrees = 120.f;
	constexpr float DepthRadius = 165.f;
	constexpr float SideRadius = 105.f;
	/** The dais: a round of dark lacquered stone on a wider step, its top this far above the arena floor. */
	constexpr float DaisHeight = 24.f;
	constexpr float DaisRadius = 250.f;
	constexpr float StepHeight = 9.f;
	/** The camera: a 25 degree vertical view (43 across at 16:9), 5.6 m from the front hero, eye level at the hips. */
	constexpr float CameraFOV = 43.f;
	constexpr float CameraDistance = 600.f;
	constexpr float CameraHeight = 100.f;
	/** Looking down a little: the front hero's feet end near 79% down the screen, clear of the name plate under them. */
	constexpr float CameraPitch = -2.2f;
	/** The front hero at 62% across the screen: the camera moves left by this much of the half-width. */
	constexpr float FrontScreenOffset = 0.24f;
	constexpr float TurnSeconds = 0.5f;
	/** The day while the stage is up. */
	constexpr float SunScale = 0.28f;
	constexpr float SkyScale = 0.4f;

	const TCHAR* const MannyPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	const FLinearColor Foxfire(0.36f, 0.68f, 1.f);

	UAnimSequenceBase* LoadClip(const TCHAR* Name)
	{
		return LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Dodge/Animations/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	/** One step of a signature: a clip, and when (into it) the katana changes hands. */
	struct FSignatureStep
	{
		const TCHAR* Clip;
		float KatanaAt;   // -1: no change
		bool bKatanaIn;   // in the hand from KatanaAt
		bool bEchoAtStart; // Tsuki: her shape left in foxfire where she stands as the step begins
	};

	TArray<FSignatureStep> Signature(EDodgeHero Hero)
	{
		switch (Hero)
		{
		case EDodgeHero::Kaede:
			// The outward cut, the blade in her hand from the first frame (with a glint): Withdrawing Sword turns her
			// back to the camera mid-draw, so the page shows the cut, facing out. Then Sheathing: home at the hip at 1.2 s.
			return { { TEXT("A_Kaede_CutOut"), 0.01f, true, false }, { TEXT("A_Kaede_Sheathe"), 1.2f, false, false } };
		case EDodgeHero::Tsuki:
			return { { TEXT("A_Dodge_SideStepRight"), -1.f, false, true } };
		default:
			return { { TEXT("A_Dodge_Martelo"), -1.f, false, false } };
		}
	}

	float EaseInOutCubic(float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		return T < 0.5f ? 4.f * T * T * T : 1.f - FMath::Pow(-2.f * T + 2.f, 3.f) * 0.5f;
	}
}

ADodgeHeroStage::ADodgeHeroStage()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	SetActorEnableCollision(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Root);
	Camera->SetUsingAbsoluteLocation(true);
	Camera->SetUsingAbsoluteRotation(true);
	Camera->FieldOfView = CameraFOV;
	Camera->bConstrainAspectRatio = false;
	{
		// The grade over the arena's own: a shallow focus on the front hero, the rest darker, cooler and quieter.
		FPostProcessSettings& Post = Camera->PostProcessSettings;
		Camera->PostProcessBlendWeight = 1.f;
		Post.bOverride_DepthOfFieldFocalDistance = true;
		Post.DepthOfFieldFocalDistance = CameraDistance;
		Post.bOverride_DepthOfFieldFstop = true;
		// A large sensor at f/1.4 (a ~115 mm lens for this view): the hall goes soft, the heroes behind a little.
		Post.DepthOfFieldFstop = 1.4f;
		Post.bOverride_DepthOfFieldSensorWidth = true;
		Post.DepthOfFieldSensorWidth = 90.f;
		Post.bOverride_VignetteIntensity = true;
		Post.VignetteIntensity = 0.9f;
		Post.bOverride_ColorSaturation = true;
		Post.ColorSaturation = FVector4(1.f, 1.f, 1.f, 0.9f);
		Post.bOverride_ColorContrast = true;
		Post.ColorContrast = FVector4(1.f, 1.f, 1.f, 1.1f);
		Post.bOverride_ColorGainShadows = true;
		Post.ColorGainShadows = FVector4(0.9f, 0.95f, 1.08f, 1.f);
		Post.bOverride_AutoExposureBias = true;
		Post.AutoExposureBias = -0.55f;
		Post.bOverride_FilmGrainIntensity = true;
		Post.FilmGrainIntensity = 0.07f;
		Post.bOverride_BloomIntensity = true;
		Post.BloomIntensity = 0.45f;
	}

	auto MakePiece = [this](const TCHAR* Name)
	{
		UStaticMeshComponent* Piece = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Piece->SetupAttachment(Root);
		Piece->SetUsingAbsoluteLocation(true);
		Piece->SetUsingAbsoluteRotation(true);
		Piece->SetUsingAbsoluteScale(true);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Piece;
	};
	Dais = MakePiece(TEXT("Dais"));
	DaisStep = MakePiece(TEXT("DaisStep"));
	DaisEdge = MakePiece(TEXT("DaisEdge"));
	FrontPool = MakePiece(TEXT("FrontPool"));
	FrontPool->SetCastShadow(false);
	DaisEdge->SetCastShadow(false);

	auto MakeSpot = [this](const TCHAR* Name, float Inner, float Outer)
	{
		USpotLightComponent* Light = CreateDefaultSubobject<USpotLightComponent>(Name);
		Light->SetupAttachment(Root);
		Light->SetUsingAbsoluteLocation(true);
		Light->SetUsingAbsoluteRotation(true);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetInnerConeAngle(Inner);
		Light->SetOuterConeAngle(Outer);
		Light->SetAttenuationRadius(1400.f);
		return Light;
	};
	KeyLight = MakeSpot(TEXT("KeyLight"), 14.f, 30.f);
	KeyLight->SetSourceRadius(40.f);
	KeyLight->SetSoftSourceRadius(80.f);
	KeyLight->SetLightColor(FLinearColor(1.f, 0.9f, 0.8f));
	RimLight = MakeSpot(TEXT("RimLight"), 12.f, 28.f);
	RimLight->SetCastShadows(false);
	FillLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FillLight"));
	FillLight->SetupAttachment(Root);
	FillLight->SetUsingAbsoluteLocation(true);
	FillLight->SetMobility(EComponentMobility::Movable);
	FillLight->SetIntensityUnits(ELightUnits::Candelas);
	FillLight->SetCastShadows(false);
	FillLight->SetAttenuationRadius(900.f);
	FillLight->SetLightColor(FLinearColor(0.7f, 0.8f, 1.f));
	FillLight->SetSpecularScale(0.2f);
}

void ADodgeHeroStage::Activate(APlayerController* Controller, const FVector& Feet, float ViewYaw, int32 InSelected)
{
	UWorld* World = GetWorld();
	if (!World || bActive)
	{
		return;
	}
	bActive = true;
	StageController = Controller;
	Selected = FMath::Clamp(InSelected, 0, DodgeHero::Count - 1);
	Spin = SpinTarget = SpinFrom = static_cast<float>(Selected);
	ChangeTime = World->GetRealTimeSeconds() - TurnSeconds;
	bSignatureDue = true;

	// The stage looks the way the camera looked; -DodgeStageYaw=<degrees> turns it (to try other backdrops).
	float Yaw = ViewYaw;
	FParse::Value(FCommandLine::Get(), TEXT("DodgeStageYaw="), Yaw);
	const FVector Ahead = FRotator(0.f, Yaw, 0.f).Vector();
	ToCamera = -Ahead;
	Side = FRotationMatrix(FRotator(0.f, Yaw, 0.f)).GetUnitAxis(EAxis::Y);
	Centre = Feet + FVector(0.f, 0.f, DaisHeight);
	SetActorLocation(Centre);

	// The dais: a round of dark lacquered stone on a rougher, wider step, a fine gold edge round its top, and a soft
	// pool of light in the front hero's colour where they stand.
	auto Surface = [this](const FLinearColor& Color, float Roughness, float Metallic)
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(DodgeFX::SurfaceMaterial(), this);
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		Material->SetScalarParameterValue(TEXT("Metallic"), Metallic);
		Material->SetScalarParameterValue(TEXT("Glow"), 0.f);
		return Material;
	};
	if (UStaticMesh* Cylinder = DodgeFX::CylinderMesh())
	{
		// The engine's cylinder: 100 across and 100 tall, its pivot in the middle.
		Dais->SetStaticMesh(Cylinder);
		Dais->SetWorldScale3D(FVector(DaisRadius / 50.f, DaisRadius / 50.f, (DaisHeight - StepHeight) / 100.f));
		Dais->SetWorldLocation(Feet + FVector(0.f, 0.f, StepHeight + (DaisHeight - StepHeight) * 0.5f));
		Dais->SetMaterial(0, Surface(FLinearColor(0.018f, 0.015f, 0.014f), 0.28f, 0.f));
		DaisStep->SetStaticMesh(Cylinder);
		DaisStep->SetWorldScale3D(FVector((DaisRadius + 26.f) / 50.f, (DaisRadius + 26.f) / 50.f, StepHeight / 100.f));
		DaisStep->SetWorldLocation(Feet + FVector(0.f, 0.f, StepHeight * 0.5f));
		DaisStep->SetMaterial(0, Surface(FLinearColor(0.035f, 0.032f, 0.03f), 0.85f, 0.f));
		// The pool: a flat disc of soft light just over the top under the front place.
		FrontPool->SetStaticMesh(Cylinder);
		FrontPool->SetWorldScale3D(FVector(1.9f, 1.9f, 0.004f));
		FrontPool->SetWorldLocation(Feet + FVector(0.f, 0.f, DaisHeight + 0.4f) + ToCamera * DepthRadius);
		if (UMaterialInterface* Glow = DodgeFX::GlowMaterial())
		{
			PoolMaterial = UMaterialInstanceDynamic::Create(Glow, this);
			PoolMaterial->SetScalarParameterValue(TEXT("Glow"), 0.35f);
			PoolMaterial->SetScalarParameterValue(TEXT("Fade"), 1.f);
			PoolMaterial->SetScalarParameterValue(TEXT("Radial"), 1.f);
			PoolMaterial->SetScalarParameterValue(TEXT("Softness"), 2.f);
			PoolMaterial->SetScalarParameterValue(TEXT("WhiteCore"), 0.f);
			FrontPool->SetMaterial(0, PoolMaterial);
		}
	}
	if (UStaticMesh* Ring = DodgeFX::GlowRingMesh())
	{
		// The ring is 50 in radius in its own plane.
		DaisEdge->SetStaticMesh(Ring);
		const FBox RingBox = Ring->GetBoundingBox();
		const float RingRadius = FMath::Max(RingBox.GetExtent().X, 1.f);
		const float Scale = (DaisRadius - 6.f) / RingRadius;
		DaisEdge->SetWorldScale3D(FVector(Scale, Scale, 0.35f));
		DaisEdge->SetWorldLocation(Feet + FVector(0.f, 0.f, DaisHeight + 0.2f));
		DaisEdge->SetMaterial(0, Surface(FLinearColor(0.85f, 0.56f, 0.2f), 0.3f, 1.f));
	}

	// The camera and the lights stay on the front place: whoever turns into it is lit.
	const FVector Front = Centre + ToCamera * DepthRadius;
	const float HalfWidth = CameraDistance * FMath::Tan(FMath::DegreesToRadians(CameraFOV * 0.5f));
	const FVector CameraAt = Front + ToCamera * CameraDistance - Side * (HalfWidth * FrontScreenOffset) + FVector(0.f, 0.f, CameraHeight);
	Camera->SetWorldLocationAndRotation(CameraAt, FRotator(CameraPitch, Yaw, 0.f));
	auto Aim = [](USceneComponent* Light, const FVector& From, const FVector& To)
	{
		Light->SetWorldLocationAndRotation(From, (To - From).Rotation());
	};
	Aim(KeyLight, Front + ToCamera * 260.f - Side * 220.f + FVector(0.f, 0.f, 330.f), Front + FVector(0.f, 0.f, 105.f));
	Aim(RimLight, Front - ToCamera * 240.f + Side * 170.f + FVector(0.f, 0.f, 250.f), Front + FVector(0.f, 0.f, 135.f));
	FillLight->SetWorldLocation(Front + ToCamera * 300.f + Side * 120.f + FVector(0.f, 0.f, 140.f));
	float Key = 160.f, Rim = 260.f, Fill = 14.f;
	FParse::Value(FCommandLine::Get(), TEXT("DodgeStageKey="), Key);
	FParse::Value(FCommandLine::Get(), TEXT("DodgeStageRim="), Rim);
	FParse::Value(FCommandLine::Get(), TEXT("DodgeStageFill="), Fill);
	BaseKey = Key;
	BaseRim = Rim;
	LightScale = RimScale = -1.f; // Set from the front hero on the first tick.
	KeyLight->SetIntensity(Key);
	RimLight->SetIntensity(Rim);
	FillLight->SetIntensity(Fill);

	CalmIdle = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	BoxerIdle = LoadClip(TEXT("A_Dodge_MmaIdle"));
	if (!CalmIdle)
	{
		CalmIdle = BoxerIdle;
	}
	Heroes.SetNum(DodgeHero::Count);
	for (int32 Index = 0; Index < DodgeHero::Count; ++Index)
	{
		BuildHero(Index);
	}
	PlaceHeroes();

	// The arena's throwers and their plinths go; the day dims so the dais reads as lit.
	for (TActorIterator<ADodgeLauncher> It(World); It; ++It)
	{
		if (!It->IsHidden())
		{
			It->SetActorHiddenInGame(true);
			Hidden.Add(*It);
		}
	}
	if (APawn* Pawn = Controller ? Controller->GetPawn() : nullptr)
	{
		if (!Pawn->IsHidden())
		{
			Pawn->SetActorHiddenInGame(true);
			Hidden.Add(Pawn);
		}
	}
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (ULightComponent* Light = It->GetLightComponent())
		{
			SunDimmed.Add({ Light, Light->Intensity });
			Light->SetIntensity(Light->Intensity * SunScale);
		}
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (USkyLightComponent* Sky = It->GetLightComponent())
		{
			SkyDimmed.Add({ Sky, Sky->Intensity });
			Sky->SetIntensity(Sky->Intensity * SkyScale);
		}
	}
	if (Controller)
	{
		OldViewTarget = Controller->GetViewTarget();
		Controller->SetViewTargetWithBlend(this, 0.45f, VTBlend_EaseInOut, 2.f);
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge hero stage: up at (%.0f, %.0f, %.0f) looking %.0f degrees, %d heroes, %d actors hidden"),
		Centre.X, Centre.Y, Centre.Z, Yaw, Heroes.Num(), Hidden.Num());
}

void ADodgeHeroStage::Deactivate()
{
	if (!bActive)
	{
		return;
	}
	bActive = false;
	for (AActor* Actor : Hidden)
	{
		if (IsValid(Actor))
		{
			Actor->SetActorHiddenInGame(false);
		}
	}
	Hidden.Reset();
	for (const TPair<TWeakObjectPtr<ULightComponent>, float>& Pair : SunDimmed)
	{
		if (ULightComponent* Light = Pair.Key.Get())
		{
			Light->SetIntensity(Pair.Value);
		}
	}
	for (const TPair<TWeakObjectPtr<USkyLightComponent>, float>& Pair : SkyDimmed)
	{
		if (USkyLightComponent* Sky = Pair.Key.Get())
		{
			Sky->SetIntensity(Pair.Value);
		}
	}
	SunDimmed.Reset();
	SkyDimmed.Reset();
	if (StageController)
	{
		AActor* Back = IsValid(OldViewTarget) && OldViewTarget != this ? OldViewTarget.Get() : StageController->GetPawn();
		if (Back)
		{
			StageController->SetViewTargetWithBlend(Back, 0.35f, VTBlend_EaseInOut, 2.f);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge hero stage: down"));
}

void ADodgeHeroStage::BuildHero(int32 Index)
{
	FDodgeStageHero& Hero = Heroes[Index];
	const EDodgeHero Which = DodgeHero::FromIndex(Index);
	const FDodgeHeroInfo& Info = DodgeHero::Get(Which);
	const FDodgeHeroInfo& James = DodgeHero::Get(EDodgeHero::James);
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Info.MeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UIKRetargeter* Retargeter = Mesh ? LoadObject<UIKRetargeter>(nullptr, Info.RetargeterPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (!Mesh || !Retargeter)
	{
		Mesh = LoadObject<USkeletalMesh>(nullptr, James.MeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		Retargeter = LoadObject<UIKRetargeter>(nullptr, James.RetargeterPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		Hero.bStandIn = Which != EDodgeHero::James;
	}
	Hero.Retargeter = Retargeter;

	USkeletalMeshComponent* Driver = NewObject<USkeletalMeshComponent>(this, *FString::Printf(TEXT("StageDriver%d"), Index));
	Driver->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr, MannyPath, nullptr, LOAD_NoWarn | LOAD_Quiet));
	Driver->SetupAttachment(Root);
	Driver->SetUsingAbsoluteLocation(true);
	Driver->SetUsingAbsoluteRotation(true);
	Driver->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Driver->SetHiddenInGame(true);
	Driver->SetCastShadow(false);
	Driver->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Driver->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Driver->RegisterComponent();
	Hero.Driver = Driver;

	USkeletalMeshComponent* Skin = NewObject<USkeletalMeshComponent>(this, *FString::Printf(TEXT("StageSkin%d"), Index));
	Skin->SetSkeletalMeshAsset(Mesh);
	Skin->SetupAttachment(Driver);
	Skin->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Skin->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	// Heroes must be in Heroes before the anim instance is made: its proxy asks GetRetargeterFor.
	Hero.Skin = Skin;
	Skin->SetAnimInstanceClass(UDodgeRetargetAnimInstance::StaticClass());
	Skin->RegisterComponent();
	Skin->AddTickPrerequisiteComponent(Driver);

	if (Hero.bStandIn)
	{
		if (UMaterialInterface* Energy = DodgeFX::EnergyMaterial())
		{
			Hero.Tint = UMaterialInstanceDynamic::Create(Energy, this);
			Hero.Tint->SetVectorParameterValue(TEXT("Color"), Info.Color);
			Hero.Tint->SetScalarParameterValue(TEXT("Glow"), 0.55f);
			Hero.Tint->SetScalarParameterValue(TEXT("Fade"), 0.7f);
			Hero.Tint->SetScalarParameterValue(TEXT("RimPower"), 2.2f);
			Hero.Tint->SetScalarParameterValue(TEXT("Core"), 0.1f);
			Skin->SetOverlayMaterial(Hero.Tint);
		}
	}

	if (Which == EDodgeHero::Kaede)
	{
		UStaticMesh* SayaMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Dodge/HeroProps/SM_Saya.SM_Saya"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UStaticMesh* KatanaMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Dodge/HeroProps/SM_Katana.SM_Katana"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (SayaMesh && KatanaMesh)
		{
			auto Make = [this](const TCHAR* Name, UStaticMesh* PropMesh, USceneComponent* Parent, FName Socket, const FTransform& Relative)
			{
				UStaticMeshComponent* Prop = NewObject<UStaticMeshComponent>(this, Name);
				Prop->SetStaticMesh(PropMesh);
				Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Prop->SetupAttachment(Parent, Socket);
				Prop->SetRelativeTransform(Relative);
				Prop->RegisterComponent();
				return Prop;
			};
			const bool bSocket = Skin->DoesSocketExist(DodgeHero::SayaSocket);
			Hero.Saya = Make(TEXT("StageSaya"), SayaMesh, bSocket ? static_cast<USceneComponent*>(Skin) : Driver,
				bSocket ? DodgeHero::SayaSocket : DodgeHero::SayaHipBone, bSocket ? FTransform::Identity : DodgeHero::SayaAtHip());
			Hero.Katana = Make(TEXT("StageKatana"), KatanaMesh, Hero.Saya, NAME_None, DodgeHero::KatanaInSaya());
		}
	}
	PlayClip(Index, IdleFor(Index), true);
	// Each one a little out of step with the others.
	if (Driver->GetSingleNodeInstance())
	{
		Driver->SetPosition(0.37f * Index, false);
	}
}

UIKRetargeter* ADodgeHeroStage::GetRetargeterFor(const USkeletalMeshComponent* Mesh) const
{
	for (const FDodgeStageHero& Hero : Heroes)
	{
		if (Hero.Skin == Mesh)
		{
			return Hero.Retargeter;
		}
	}
	return nullptr;
}

void ADodgeHeroStage::PlayClip(int32 Index, UAnimSequenceBase* Clip, bool bLoop)
{
	USkeletalMeshComponent* Driver = Heroes.IsValidIndex(Index) ? Heroes[Index].Driver.Get() : nullptr;
	if (Driver && Clip)
	{
		Driver->PlayAnimation(Clip, bLoop);
		Heroes[Index].ClipLength = Clip->GetPlayLength();
	}
	else if (Heroes.IsValidIndex(Index))
	{
		Heroes[Index].ClipLength = 0.f;
	}
}

void ADodgeHeroStage::SetKatanaInHand(FDodgeStageHero& Hero, bool bInHand)
{
	Hero.bKatanaInHand = bInHand;
	if (!Hero.Katana || !Hero.Saya)
	{
		return;
	}
	if (!bInHand)
	{
		Hero.Katana->AttachToComponent(Hero.Saya, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		Hero.Katana->SetRelativeTransform(DodgeHero::KatanaInSaya());
	}
	else if (Hero.Skin->DoesSocketExist(DodgeHero::KatanaSocket))
	{
		Hero.Katana->AttachToComponent(Hero.Skin, FAttachmentTransformRules::SnapToTargetNotIncludingScale, DodgeHero::KatanaSocket);
		Hero.Katana->SetRelativeTransform(FTransform::Identity);
	}
	else
	{
		Hero.Katana->AttachToComponent(Hero.Driver, FAttachmentTransformRules::SnapToTargetNotIncludingScale, DodgeHero::KatanaHandBone);
		Hero.Katana->SetRelativeTransform(DodgeHero::KatanaInHand());
	}
	if (bInHand && bActive)
	{
		// Steel catching the key light as the blade comes to hand.
		DodgeFX::Flash(this, Hero.Katana->GetComponentLocation(), FLinearColor(1.f, 0.95f, 0.85f), 22.f, 0.16f);
	}
}

void ADodgeHeroStage::SetSelected(int32 Index)
{
	Index = FMath::Clamp(Index, 0, DodgeHero::Count - 1);
	if (Index == Selected)
	{
		return;
	}
	// The short way round: from Spin to the nearest turn that puts Index in front.
	const float Count = static_cast<float>(DodgeHero::Count);
	float Delta = FMath::Fmod(static_cast<float>(Index) - SpinTarget, Count);
	if (Delta > Count * 0.5f) { Delta -= Count; }
	if (Delta < -Count * 0.5f) { Delta += Count; }
	Selected = Index;
	SpinFrom = Spin;
	SpinTarget += Delta;
	ChangeTime = GetWorld()->GetRealTimeSeconds();
	bSignatureDue = true;
}

void ADodgeHeroStage::PlaySignature(int32 Index)
{
	if (!Heroes.IsValidIndex(Index))
	{
		return;
	}
	FDodgeStageHero& Hero = Heroes[Index];
	Hero.SignatureStep = 0;
	Hero.SignatureTime = 0.f;
	const TArray<FSignatureStep> Steps = Signature(DodgeHero::FromIndex(Index));
	PlayClip(Index, LoadClip(Steps[0].Clip), false);
	if (Steps[0].bEchoAtStart)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ADodgeShadowClone* Echo = GetWorld()->SpawnActor<ADodgeShadowClone>(ADodgeShadowClone::StaticClass(), Hero.Skin->GetComponentTransform(), Params))
		{
			Echo->Setup(Hero.Skin, Hero.Skin->Bounds.Origin, 1.1f);
			Echo->SetColors(FLinearColor(0.02f, 0.05f, 0.14f), Foxfire, FLinearColor(0.12f, 0.22f, 0.45f));
		}
	}
}

void ADodgeHeroStage::StepSignature(int32 Index, float DeltaSeconds)
{
	FDodgeStageHero& Hero = Heroes[Index];
	if (Hero.SignatureStep < 0)
	{
		return;
	}
	const EDodgeHero Which = DodgeHero::FromIndex(Index);
	const TArray<FSignatureStep> Steps = Signature(Which);
	const FSignatureStep& Step = Steps[FMath::Clamp(Hero.SignatureStep, 0, Steps.Num() - 1)];
	const float Before = Hero.SignatureTime;
	Hero.SignatureTime += DeltaSeconds;
	if (Step.KatanaAt >= 0.f && Before < Step.KatanaAt && Hero.SignatureTime >= Step.KatanaAt)
	{
		SetKatanaInHand(Hero, Step.bKatanaIn);
	}
	const float Length = Hero.ClipLength;
	if (Hero.SignatureTime < Length - 0.02f)
	{
		return;
	}
	++Hero.SignatureStep;
	Hero.SignatureTime = 0.f;
	if (Hero.SignatureStep < Steps.Num())
	{
		PlayClip(Index, LoadClip(Steps[Hero.SignatureStep].Clip), false);
	}
	else
	{
		Hero.SignatureStep = -1;
		if (Hero.bKatanaInHand)
		{
			SetKatanaInHand(Hero, false);
		}
		PlayClip(Index, IdleFor(Index), true);
	}
}

void ADodgeHeroStage::CancelSignature(int32 Index)
{
	FDodgeStageHero& Hero = Heroes[Index];
	if (Hero.SignatureStep < 0)
	{
		return;
	}
	Hero.SignatureStep = -1;
	SetKatanaInHand(Hero, false);
	PlayClip(Index, IdleFor(Index), true);
}

UAnimSequenceBase* ADodgeHeroStage::IdleFor(int32 Index) const
{
	return DodgeHero::FromIndex(Index) == EDodgeHero::James && BoxerIdle ? BoxerIdle.Get() : CalmIdle.Get();
}

FVector ADodgeHeroStage::SlotLocation(float AngleDegrees) const
{
	const float Radians = FMath::DegreesToRadians(AngleDegrees);
	return Centre + ToCamera * (FMath::Cos(Radians) * DepthRadius) + Side * (FMath::Sin(Radians) * SideRadius);
}

float ADodgeHeroStage::GetSettled() const
{
	const UWorld* World = GetWorld();
	return World ? FMath::Clamp(static_cast<float>(World->GetRealTimeSeconds() - ChangeTime) / TurnSeconds, 0.f, 1.f) : 1.f;
}

void ADodgeHeroStage::PlaceHeroes()
{
	const UWorld* World = GetWorld();
	const float T = EaseInOutCubic(World ? static_cast<float>(World->GetRealTimeSeconds() - ChangeTime) / TurnSeconds : 1.f);
	Spin = FMath::Lerp(SpinFrom, SpinTarget, T);
	const FVector CameraAt = Camera->GetComponentLocation();
	for (int32 Index = 0; Index < Heroes.Num(); ++Index)
	{
		FDodgeStageHero& Hero = Heroes[Index];
		if (!Hero.Driver)
		{
			continue;
		}
		float Angle = FMath::Fmod((static_cast<float>(Index) - Spin) * StepDegrees, 360.f);
		if (Angle > 180.f) { Angle -= 360.f; }
		if (Angle <= -180.f) { Angle += 360.f; }
		Hero.Angle = Angle;
		const FVector At = SlotLocation(Angle);
		// Facing the camera; the front one turned a touch towards the page on the left (a three-quarter view).
		const float Front = 1.f - FMath::Clamp(FMath::Abs(Angle) / StepDegrees, 0.f, 1.f);
		const FVector Look = (CameraAt - At).GetSafeNormal2D();
		const float Yaw = Look.Rotation().Yaw - 14.f * Front;
		// The mannequin's mesh faces +Y.
		Hero.Driver->SetWorldLocationAndRotation(At, FRotator(0.f, Yaw - 90.f, 0.f));
	}
}

bool ADodgeHeroStage::GetHeroSpan(int32 Index, FVector& OutFeet, FVector& OutHead) const
{
	if (!Heroes.IsValidIndex(Index) || !Heroes[Index].Skin)
	{
		return false;
	}
	const USkeletalMeshComponent* Skin = Heroes[Index].Skin;
	OutFeet = Heroes[Index].Driver->GetComponentLocation();
	OutHead = FVector(OutFeet.X, OutFeet.Y, Skin->Bounds.Origin.Z + Skin->Bounds.BoxExtent.Z);
	// Bounds pad a little; never taller than a tall person.
	OutHead.Z = FMath::Min(OutHead.Z, OutFeet.Z + 195.f);
	return true;
}

float ADodgeHeroStage::GetBackness(int32 Index) const
{
	return Heroes.IsValidIndex(Index) ? FMath::Clamp(FMath::Abs(Heroes[Index].Angle) / StepDegrees, 0.f, 1.f) : 1.f;
}

bool ADodgeHeroStage::IsStandIn(int32 Index) const
{
	return Heroes.IsValidIndex(Index) && Heroes[Index].bStandIn;
}

void ADodgeHeroStage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bActive)
	{
		return;
	}
	PlaceHeroes();
	// The rim takes the front hero's colour.
	const FLinearColor Color = DodgeHero::Get(DodgeHero::FromIndex(Selected)).Color;
	RimLight->SetLightColor(FMath::Lerp(FLinearColor(0.9f, 0.92f, 1.f), Color, 0.55f));
	// Each hero's own light: white cloth (Tsuki's outfit, Kaede's sleeves) takes less, so it keeps its weave.
	const EDodgeHero Front = DodgeHero::FromIndex(Selected);
	const float KeyWant = Front == EDodgeHero::Tsuki ? 0.45f : Front == EDodgeHero::Kaede ? 0.8f : 1.f;
	const float RimWant = Front == EDodgeHero::Tsuki ? 0.45f : Front == EDodgeHero::Kaede ? 0.8f : 1.f;
	LightScale = LightScale < 0.f ? KeyWant : FMath::FInterpTo(LightScale, KeyWant, DeltaSeconds, 6.f);
	RimScale = RimScale < 0.f ? RimWant : FMath::FInterpTo(RimScale, RimWant, DeltaSeconds, 6.f);
	KeyLight->SetIntensity(BaseKey * LightScale);
	RimLight->SetIntensity(BaseRim * RimScale);
	if (PoolMaterial)
	{
		PoolMaterial->SetVectorParameterValue(TEXT("Color"), Color);
		PoolMaterial->SetScalarParameterValue(TEXT("Glow"), 0.35f * LightScale);
	}
	if (bSignatureDue && GetSettled() >= 1.f)
	{
		bSignatureDue = false;
		PlaySignature(Selected);
	}
	for (int32 Index = 0; Index < Heroes.Num(); ++Index)
	{
		if (Index != Selected)
		{
			CancelSignature(Index);
		}
		StepSignature(Index, DeltaSeconds);
	}
}

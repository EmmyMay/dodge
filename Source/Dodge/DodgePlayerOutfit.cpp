#include "DodgePlayerOutfit.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Materials/MaterialInterface.h"
#include "ReferenceSkeleton.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	// Where things are on James in his reference pose, in the mesh's own space (x = his left, y = his front, z = up,
	// cm; the mesh faces +Y). Tools/make_player_outfit.py prints the knot ("TAILS: knot anchor ..."); the spheres
	// were fitted to the same mesh (its report lists the back of the head, neck and upper back).
	const FVector KnotAnchor(0.f, -10.66f, 171.2f);
	const FVector HeadCentre(0.f, 1.5f, 168.f);

	// Spheres (Start == End) and capsules on his bones, fitted to the mesh in its reference pose. The back is a
	// capsule down the spine (no round top for the tails to roll off), the hood lump a small sphere.
	struct FColliderSpec
	{
		const TCHAR* StartBone;
		FVector Start;
		const TCHAR* EndBone;
		FVector End;
		float Radius;
	};
	const FColliderSpec ColliderSpecs[] = {
		{ TEXT("Head"), FVector(0.f, 1.5f, 168.f), TEXT("Head"), FVector(0.f, 1.5f, 168.f), 9.8f },
		{ TEXT("Neck"), FVector(0.f, -7.f, 155.f), TEXT("Neck"), FVector(0.f, -7.f, 155.f), 9.3f },
		{ TEXT("Neck"), FVector(0.f, -2.5f, 152.f), TEXT("Spine1"), FVector(0.f, -1.5f, 122.f), 11.6f },
		{ TEXT("LeftShoulder"), FVector(11.f, -3.f, 149.f), TEXT("LeftShoulder"), FVector(11.f, -3.f, 149.f), 9.f },
		{ TEXT("RightShoulder"), FVector(-11.f, -3.f, 149.f), TEXT("RightShoulder"), FVector(-11.f, -3.f, 149.f), 9.f },
	};
	// The tails at rest: out of the knot, then down the back of the neck and over the hood.
	const FVector RestDown = FVector(0.f, -0.2f, -1.f).GetSafeNormal();
	constexpr float RestPull = 1.6f;     // 1/s: a weak pull towards that shape, so they settle instead of wandering
	constexpr float Friction = 0.55f;    // share of a touching point's speed lost per step (cloth on cloth)
	constexpr float ClothGap = 0.7f;     // the ribbon's half-thickness and a little air
	constexpr float Gravity = 900.f;     // cm/s^2, a little under real: light cloth with air under it
	constexpr float Drag = 2.6f;         // 1/s: how fast the tails lose speed relative to still air
	constexpr float MaxStep = 1.f / 90.f;

	int32 FindBone(const FReferenceSkeleton& Skeleton, const TCHAR* Name)
	{
		const FString Suffix = FString(TEXT(":")) + Name;
		for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
		{
			const FString Bone = Skeleton.GetBoneName(Index).ToString();
			if (Bone == Name || Bone.EndsWith(Suffix))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	FTransform RefPoseInMeshSpace(const FReferenceSkeleton& Skeleton, int32 Bone)
	{
		const TArray<FTransform>& Pose = Skeleton.GetRefBonePose();
		FTransform Result = Pose[Bone];
		for (int32 Parent = Skeleton.GetParentIndex(Bone); Parent != INDEX_NONE; Parent = Skeleton.GetParentIndex(Parent))
		{
			Result = Result * Pose[Parent];
		}
		return Result;
	}
}

UDodgeHeadbandTails::UDodgeHeadbandTails(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	// After the skin has its final pose for the frame (its animation finishes during physics).
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	bUseComplexAsSimpleCollision = false;
	SetCastShadow(true);
	// The cloth material is loaded in Setup, not here: a constructor reference would keep it loaded in every editor
	// session, and Tools/import_player.py could then not delete and rebuild /Game/Dodge/Player.
}

void UDodgeHeadbandTails::BeginPlay()
{
	Super::BeginPlay();
	bReady = Setup();
	bDisabled = !bReady;
	if (bDisabled)
	{
		SetVisibility(false);
		SetComponentTickEnabled(false);
	}
}

bool UDodgeHeadbandTails::Setup()
{
	USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(GetAttachParent());
	const USkinnedAsset* Asset = Skin ? Skin->GetSkinnedAsset() : nullptr;
	UMaterialInterface* Cloth = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dodge/Player/MI_Player_Outfit.MI_Player_Outfit"),
		nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Asset || !Cloth)
	{
		return false;
	}
	SetMaterial(0, Cloth);
	// Only a character dressed by Tools/make_player_outfit.py has the headband these tails hang from.
	if (Skin->GetMaterialIndex(TEXT("James_outfit")) == INDEX_NONE)
	{
		UE_LOG(LogTemp, Log, TEXT("Dodge: %s has no James_outfit material slot, so no headband tails"), *GetNameSafe(Asset));
		return false;
	}
	const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
	HeadBone = FindBone(Skeleton, TEXT("Head"));
	if (HeadBone == INDEX_NONE)
	{
		return false;
	}
	Body = Skin;
	const FTransform Head = RefPoseInMeshSpace(Skeleton, HeadBone);
	HeadCentreLocal = Head.InverseTransformPosition(HeadCentre);
	HeadBackLocal = Head.InverseTransformVectorNoScale(FVector(0.f, -1.f, 0.f));
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float Sign = Side == 0 ? 1.f : -1.f;
		FTail& Tail = Tails[Side];
		const FVector Root = KnotAnchor + FVector(Sign * 0.9f, -0.2f, -0.5f);
		// Out of the knot down and back, the two spreading a little.
		const FVector Out = FVector(Sign * 0.32f, -0.55f, -1.f).GetSafeNormal();
		Tail.Length = Side == 0 ? 1.f : 0.88f;
		Tail.Width = Side == 0 ? 3.1f : 2.9f;
		Tail.RootLocal = Head.InverseTransformPosition(Root);
		Tail.SecondLocal = Head.InverseTransformPosition(Root + Out * Spacing * Tail.Length);
		FVector Rest = Root + Out * Spacing * Tail.Length;
		const FVector Down = (RestDown + FVector(Sign * 0.12f, 0.f, 0.f)).GetSafeNormal();
		for (int32 Index = 0; Index < Points; ++Index)
		{
			Tail.RestLocal[Index] = Head.InverseTransformPosition(Index == 0 ? Root : Rest);
			if (Index > 0)
			{
				Rest += Down * Spacing * Tail.Length;
			}
		}
	}
	Colliders.Reset();
	for (const FColliderSpec& Spec : ColliderSpecs)
	{
		const int32 Start = FindBone(Skeleton, Spec.StartBone);
		const int32 End = FindBone(Skeleton, Spec.EndBone);
		if (Start != INDEX_NONE && End != INDEX_NONE)
		{
			FCollider& Collider = Colliders.AddDefaulted_GetRef();
			Collider.Bone = Start;
			Collider.Local = RefPoseInMeshSpace(Skeleton, Start).InverseTransformPosition(Spec.Start);
			Collider.EndBone = End;
			Collider.EndLocal = RefPoseInMeshSpace(Skeleton, End).InverseTransformPosition(Spec.End);
			Collider.Radius = Spec.Radius;
		}
	}
	return true;
}

void UDodgeHeadbandTails::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	USkeletalMeshComponent* Skin = Body.Get();
	if (!bReady || !Skin)
	{
		return;
	}
	// Seen exactly when the character is, with the same power-up aura.
	const bool bShown = !bSuppressed && Skin->IsVisible() && !Skin->bHiddenInGame;
	if (IsVisible() != bShown)
	{
		SetVisibility(bShown);
	}
	if (GetOverlayMaterial() != Skin->GetOverlayMaterial())
	{
		SetOverlayMaterial(Skin->GetOverlayMaterial());
	}
	if (!bShown)
	{
		bNeedReset = true;
		return;
	}
	Simulate(DeltaTime);
	Draw();
	// -DodgeLogTails: where the knot, the spheres and the tail ends are, in his mesh's space, twice a second.
	static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("DodgeLogTails"));
	LogClock += DeltaTime;
	if (bLog && LogClock > 0.5f)
	{
		LogClock = 0.f;
		const FTransform ToMesh = Skin->GetComponentTransform();
		auto M = [&ToMesh](const FVector& World) { return ToMesh.InverseTransformPosition(World); };
		FString Text = FString::Printf(TEXT("Dodge tails: head %s root %s end0 %s end1 %s |"),
			*M(Skin->GetBoneTransform(HeadBone).GetLocation()).ToCompactString(), *M(Tails[0].Point[0]).ToCompactString(),
			*M(Tails[0].Point[Points - 1]).ToCompactString(), *M(Tails[1].Point[Points - 1]).ToCompactString());
		for (const FCollider& Collider : Colliders)
		{
			Text += TEXT(" ") + M(Skin->GetBoneTransform(Collider.Bone).TransformPosition(Collider.Local)).ToCompactString();
		}
		UE_LOG(LogTemp, Log, TEXT("%s"), *Text);
	}
}

void UDodgeHeadbandTails::Simulate(float Seconds)
{
	USkeletalMeshComponent* Skin = Body.Get();
	const FTransform Head = Skin->GetBoneTransform(HeadBone);
	const FVector Root = Head.TransformPosition(Tails[0].RootLocal);
	// A teleport (respawn, a new level, the camera's title moves) or the first frame: hang them at rest.
	if (bNeedReset || FVector::DistSquared(Root, LastRoot) > FMath::Square(120.f))
	{
		for (FTail& Tail : Tails)
		{
			for (int32 Index = 0; Index < Points; ++Index)
			{
				Tail.Point[Index] = Head.TransformPosition(Tail.RestLocal[Index]);
				Tail.Previous[Index] = Tail.Point[Index];
			}
		}
		bNeedReset = false;
	}
	LastRoot = Root;

	struct FWorldCapsule
	{
		FVector Start;
		FVector End;
		float Radius;
	};
	TArray<FWorldCapsule, TInlineAllocator<8>> World;
	for (const FCollider& Collider : Colliders)
	{
		World.Add({ Skin->GetBoneTransform(Collider.Bone).TransformPosition(Collider.Local),
			Skin->GetBoneTransform(Collider.EndBone).TransformPosition(Collider.EndLocal), Collider.Radius + ClothGap });
	}
	FVector RestWorld[2][Points];
	for (int32 Side = 0; Side < 2; ++Side)
	{
		for (int32 Index = 0; Index < Points; ++Index)
		{
			RestWorld[Side][Index] = Head.TransformPosition(Tails[Side].RestLocal[Index]);
		}
	}

	const float Total = FMath::Clamp(Seconds, 0.f, 0.05f);
	if (Total <= 0.f)
	{
		return;
	}
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(Total / MaxStep), 1, 6);
	const float Step = Total / Steps;
	const float Keep = FMath::Exp(-Drag * Step);
	const FVector Fall(0.f, 0.f, -Gravity * Step * Step);
	const float Pull = 1.f - FMath::Exp(-RestPull * Step);
	for (int32 Pass = 0; Pass < Steps; ++Pass)
	{
		int32 Side = 0;
		// The knot moves with the head over the frame: blend its held points towards this frame's place.
		const float Alpha = float(Pass + 1) / Steps;
		for (FTail& Tail : Tails)
		{
			const FVector* Rest = RestWorld[Side++];
			const FVector A = Rest[0];
			const FVector B = Rest[1];
			Tail.Previous[0] = Tail.Point[0];
			Tail.Previous[1] = Tail.Point[1];
			Tail.Point[0] = FMath::Lerp(Tail.Point[0], A, Alpha);
			Tail.Point[1] = FMath::Lerp(Tail.Point[1], B, Alpha);
			for (int32 Index = 2; Index < Points; ++Index)
			{
				const FVector Velocity = (Tail.Point[Index] - Tail.Previous[Index]) * Keep;
				Tail.Previous[Index] = Tail.Point[Index];
				Tail.Point[Index] += Velocity + Fall;
				Tail.Point[Index] += (Rest[Index] - Tail.Point[Index]) * Pull;
			}
			const float Segment = Spacing * Tail.Length;
			for (int32 Iteration = 0; Iteration < 4; ++Iteration)
			{
				for (int32 Index = 2; Index < Points; ++Index)
				{
					// Keep each link its length (the point above is held, or already placed this pass).
					FVector Link = Tail.Point[Index] - Tail.Point[Index - 1];
					const float Length = Link.Size();
					if (Length > KINDA_SMALL_NUMBER)
					{
						Tail.Point[Index] = Tail.Point[Index - 1] + Link * (Segment / Length);
					}
					// Cloth does not fold back on itself at a point: keep two links apart at least 1.5 links.
					const FVector Skip = Tail.Point[Index] - Tail.Point[Index - 2];
					const float Reach = Skip.Size();
					if (Reach < Segment * 1.5f && Reach > KINDA_SMALL_NUMBER)
					{
						Tail.Point[Index] = Tail.Point[Index - 2] + Skip * (Segment * 1.5f / Reach);
					}
					for (const FWorldCapsule& Capsule : World)
					{
						const FVector Near = FMath::ClosestPointOnSegment(Tail.Point[Index], Capsule.Start, Capsule.End);
						const FVector Away = Tail.Point[Index] - Near;
						const float Distance = Away.Size();
						if (Distance < Capsule.Radius)
						{
							Tail.Point[Index] = Near + (Distance > KINDA_SMALL_NUMBER ? Away / Distance : FVector::UpVector) * Capsule.Radius;
							// Touching cloth grips: lose most of the sliding speed (no rolling round the hood).
							Tail.Previous[Index] = FMath::Lerp(Tail.Previous[Index], Tail.Point[Index], Friction);
						}
					}
				}
			}
		}
	}
}

void UDodgeHeadbandTails::Draw()
{
	USkeletalMeshComponent* Skin = Body.Get();
	const FTransform Head = Skin->GetBoneTransform(HeadBone);
	const FVector Behind = Head.TransformVectorNoScale(HeadBackLocal).GetSafeNormal();
	const FTransform ToLocal = GetComponentTransform().Inverse();
	Vertices.Reset();
	Normals.Reset();
	UVs.Reset();
	Colors.Reset();
	Tangents.Reset();
	const bool bBuildIndices = Triangles.Num() == 0;
	for (const FTail& Tail : Tails)
	{
		const int32 First = Vertices.Num();
		for (int32 Index = 0; Index < Points; ++Index)
		{
			const FVector Here = Tail.Point[Index];
			const FVector Along = (Tail.Point[FMath::Min(Index + 1, Points - 1)] - Tail.Point[FMath::Max(Index - 1, 0)]).GetSafeNormal();
			// The ribbon lies flat to his back: its face looks the way the back of his head does.
			FVector Side = FVector::CrossProduct(Along, Behind).GetSafeNormal();
			if (Side.IsNearlyZero())
			{
				Side = Head.TransformVectorNoScale(FVector::UpVector).GetSafeNormal();
			}
			const FVector Out = FVector::CrossProduct(Side, Along).GetSafeNormal();
			const float T = float(Index) / (Points - 1);
			const float Half = 0.5f * Tail.Width * FMath::Lerp(1.f, 0.82f, T);
			// The end is cut in a V: the middle stops short of the edges.
			const float Notch = Index == Points - 1 ? 1.4f : 0.f;
			const FVector Centre = Here - Along * Notch;
			const FVector Row[3] = { Here - Side * Half, Centre, Here + Side * Half };
			for (int32 Column = 0; Column < 3; ++Column)
			{
				Vertices.Add(ToLocal.TransformPosition(Row[Column]));
				Normals.Add(ToLocal.TransformVectorNoScale(Out));
				Tangents.Add(FProcMeshTangent(ToLocal.TransformVectorNoScale(Along), false));
				// The headband's strip of the outfit map (v 0.015-0.235, dark edges), running along the tail.
				UVs.Add(FVector2D(T * 3.f, 0.015f + 0.11f * Column));
				Colors.Add(FLinearColor::White);
			}
			if (bBuildIndices && Index > 0)
			{
				const int32 Above = First + (Index - 1) * 3;
				const int32 Below = First + Index * 3;
				for (int32 Column = 0; Column < 2; ++Column)
				{
					Triangles.Append({ Above + Column, Below + Column, Below + Column + 1 });
					Triangles.Append({ Above + Column, Below + Column + 1, Above + Column + 1 });
				}
			}
		}
	}
	if (!bMeshCreated)
	{
		CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, false);
		bMeshCreated = true;
	}
	else
	{
		UpdateMeshSection_LinearColor(0, Vertices, Normals, UVs, Colors, Tangents);
	}
}

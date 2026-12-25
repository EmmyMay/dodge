#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "DodgePlayerOutfit.generated.h"

class USkeletalMeshComponent;

/**
 * The two long tails of James's headband (25 Dec 2026). The rest of his ninja-trial gi (jacket, sash, headband and
 * its knot) is in the character mesh itself (Tools/make_player_outfit.py, then Tools/import_player.py); only the
 * tails move on their own: two ribbons of verlet points hanging from the knot at the back of his head, under
 * gravity and air drag with a weak pull towards hanging down his back, kept out of his head, neck, shoulders and
 * back by a few spheres and a capsule on his bones (touching points grip, like cloth on cloth). They are
 * drawn as a procedural mesh with the outfit's two-sided cloth material (MI_Player_Outfit).
 *
 * Attach it to the visible character mesh (ADodgeCharacter's Skin). It follows the Skin's Head bone, mirrors the
 * Skin's visibility and overlay material (the power-up aura), and switches itself off when the mesh has no
 * outfit (the plain James.fbx import), so nothing floats behind a character without the headband.
 */
UCLASS()
class UDodgeHeadbandTails : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	UDodgeHeadbandTails(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Puts the tails back at rest under the knot (also done by itself after a teleport). */
	void ResetTails() { bNeedReset = true; }
	/** James's tails only: hidden while another hero (character select) is shown. */
	void SetSuppressed(bool bOn) { bSuppressed = bOn; bNeedReset = true; }

	/** Points per tail and their spacing (cm): the tails are (Points - 1) * Spacing long. */
	static constexpr int32 Points = 10;
	static constexpr float Spacing = 3.f;

private:
	struct FTail
	{
		FVector Point[Points];
		FVector Previous[Points];
		FVector RootLocal = FVector::ZeroVector;  // in the Head bone's space
		FVector SecondLocal = FVector::ZeroVector; // the second point, also held: the knot sets the tail's first angle
		FVector RestLocal[Points];                 // the shape at rest, in the Head bone's space
		float Width = 3.f;
		float Length = 1.f;  // scale on Spacing (the two tails differ a little)
	};
	struct FCollider
	{
		int32 Bone = INDEX_NONE;      // a capsule from Local (in Bone's space) to EndLocal (in EndBone's space)
		FVector Local = FVector::ZeroVector;
		int32 EndBone = INDEX_NONE;
		FVector EndLocal = FVector::ZeroVector;
		float Radius = 0.f;
	};

	bool Setup();
	void Simulate(float Seconds);
	void Draw();

	TWeakObjectPtr<USkeletalMeshComponent> Body;
	int32 HeadBone = INDEX_NONE;
	FVector HeadCentreLocal = FVector::ZeroVector;
	FVector HeadBackLocal = FVector(0.f, -1.f, 0.f); // the back of the head, in the Head bone's space
	FTail Tails[2];
	TArray<FCollider> Colliders;
	bool bReady = false;
	bool bDisabled = false;
	bool bSuppressed = false;
	bool bNeedReset = true;
	bool bMeshCreated = false;
	FVector LastRoot = FVector::ZeroVector;
	float LogClock = 0.f;

	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	TArray<int32> Triangles;
};

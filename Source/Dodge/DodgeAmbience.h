#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgeAmbience.generated.h"

class UInstancedStaticMeshComponent;

/**
 * Cherry blossom petals drifting down through the courtyard on a light breeze, or (SetSnow, level 2) wind-blown snow
 * in two layers: fine flakes round the player and bigger ones further out. Both slow down with Focus.
 */
UCLASS()
class DODGE_API ADodgeAmbience : public AActor
{
	GENERATED_BODY()

public:
	ADodgeAmbience();

	virtual void Tick(float DeltaSeconds) override;

	/** Snow instead of petals. Call before BeginPlay (spawn deferred). */
	void SetSnow(bool bInSnow) { bSnow = bInSnow; }

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UInstancedStaticMeshComponent> Petals;

	/** Snow only: the bigger flakes in the far layer. */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UInstancedStaticMeshComponent> FarFlakes;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	int32 PetalCount = 320;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	int32 NearFlakeCount = 2200;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	int32 FarFlakeCount = 1100;

	/** Half the width of the box the petals fall through, centred on the arena, and its height. */
	UPROPERTY(EditAnywhere, Category = "Dodge")
	float AreaHalfSize = 2200.f;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	float AreaHeight = 1100.f;

private:
	struct FPetal
	{
		FVector Location;
		float FallSpeed;
		float SwayPhase;
		float SwayRate;
		float Tumble;
		float TumbleRate;
		float Yaw;
		float Size;
	};

	void Respawn(FPetal& Petal, bool bAnywhere);
	void SetupSnow();
	void RespawnFlake(FPetal& Flake, bool bFar, bool bAnywhere, const FVector& Centre);
	void TickSnow(float DeltaSeconds);

	bool bSnow = false;
	float FlakeMeshScale = 1.f;
	TArray<FPetal> FarState;
	TArray<FTransform> FarTransforms;

	TArray<FPetal> State;
	TArray<FTransform> Transforms;
	FVector Wind = FVector(40.f, 70.f, 0.f);

	/** -DodgeLogFrameTime: this level's real frame times (ms) since the last report, and when the last frame began
	 *  (0: none yet, so the level load is never counted as a frame). */
	TArray<double> FrameTimes;
	double LastFrameSeconds = 0.0;
	void LogFrameTime();
};

#pragma once

// The hero select stage (25 Dec 2026, second pass): a stone dais in the middle of the arena with all three heroes on it,
// a turntable that brings the chosen one to the front, a key and a rim light on the front place, and a camera of its
// own with a long lens and a shallow depth of field. While it is up, the ninjas and their plinths are hidden, the
// player's own character is hidden and the day is dimmed so the dais reads as lit; Deactivate puts all of that back.
//
// Each hero on the dais is an unseen mannequin playing a clip (the calm idle, or the hero's signature once on being
// chosen) with the hero's own mesh on top copying that pose through the hero's retargeter, as the player's character
// does. The HUD draws the page over it (DodgeHUDHeroes.cpp) and asks where each hero stands on screen.

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgeHeroStage.generated.h"

class APlayerController;
class UAnimSequenceBase;
class UCameraComponent;
class UIKRetargeter;
class UMaterialInstanceDynamic;
class USkeletalMeshComponent;
class USpotLightComponent;
class UPointLightComponent;
class UStaticMeshComponent;

USTRUCT()
struct FDodgeStageHero
{
	GENERATED_BODY()

	/** The unseen mannequin that plays the clips. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Driver;
	/** The hero's own mesh (James's, tinted, when hers is missing), copying the driver's pose. */
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Skin;
	UPROPERTY(Transient)
	TObjectPtr<UIKRetargeter> Retargeter;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Tint;
	/** Kaede's katana and saya. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Katana;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Saya;

	bool bStandIn = false;
	/** The signature: -1 idle, else the step being played and how long it has played. */
	int32 SignatureStep = -1;
	float SignatureTime = 0.f;
	bool bKatanaInHand = false;
	/** The clip playing now, and how long it is. */
	float ClipLength = 0.f;
	/** Where the turntable has the hero now (degrees round the dais, 0 at the front). */
	float Angle = 0.f;
};

UCLASS(NotBlueprintable)
class ADodgeHeroStage : public AActor
{
	GENERATED_BODY()

public:
	ADodgeHeroStage();

	/** Builds the dais around Feet (the arena's middle), takes the view, hides the arena's throwers and dims the day. */
	void Activate(APlayerController* Controller, const FVector& Feet, float ViewYaw, int32 Selected);
	/** Gives the view back and shows what was hidden; then the stage can be destroyed. */
	void Deactivate();
	bool IsActive() const { return bActive; }

	/** Turns the chosen hero to the front; their signature plays when they get there. */
	void SetSelected(int32 Index);
	int32 GetSelected() const { return Selected; }
	/** Plays the hero's signature again (on confirm, or a click on the hero already in front). */
	void PlaySignature(int32 Index);

	/** Where a hero stands: the feet and the top of the head, in the world. */
	bool GetHeroSpan(int32 Index, FVector& OutFeet, FVector& OutHead) const;
	/** How far round the turntable is from the front for this hero, 0 in front and 1 at the back. */
	float GetBackness(int32 Index) const;
	bool IsStandIn(int32 Index) const;
	/** The retargeter for one of the stage's meshes (UDodgeRetargetAnimInstance asks), or null. */
	UIKRetargeter* GetRetargeterFor(const USkeletalMeshComponent* Mesh) const;
	/** 0 just after a change, 1 when the turntable has stopped. */
	float GetSettled() const;

	virtual void Tick(float DeltaSeconds) override;

private:
	void BuildHero(int32 Index);
	void PlayClip(int32 Index, UAnimSequenceBase* Clip, bool bLoop);
	void StepSignature(int32 Index, float DeltaSeconds);
	/** Back to the idle at once (turned away mid-signature). */
	void CancelSignature(int32 Index);
	UAnimSequenceBase* IdleFor(int32 Index) const;
	void SetKatanaInHand(FDodgeStageHero& Hero, bool bInHand);
	FVector SlotLocation(float AngleDegrees) const;
	void PlaceHeroes();

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Dais;
	/** The step under the dais, its gold edge, and the soft pool of the front hero's colour where they stand. */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> DaisStep;
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> DaisEdge;
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> FrontPool;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PoolMaterial;
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USpotLightComponent> KeyLight;
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USpotLightComponent> RimLight;
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UPointLightComponent> FillLight;

	UPROPERTY(Transient)
	TArray<FDodgeStageHero> Heroes;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> CalmIdle;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> BoxerIdle;

	/** What Activate hid or dimmed, to put back. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Hidden;
	UPROPERTY(Transient)
	TObjectPtr<AActor> OldViewTarget;
	UPROPERTY(Transient)
	TObjectPtr<APlayerController> StageController;
	TArray<TPair<TWeakObjectPtr<class ULightComponent>, float>> SunDimmed;
	TArray<TPair<TWeakObjectPtr<class USkyLightComponent>, float>> SkyDimmed;

	bool bActive = false;
	int32 Selected = 0;
	/** The turntable: where it is and where it is going (in hero steps; the front hero is Spin). */
	float Spin = 0.f;
	float SpinTarget = 0.f;
	float SpinFrom = 0.f;
	/** The lights at full (from the command line or the defaults), and how much of that the front hero gets now. */
	float BaseKey = 0.f;
	float BaseRim = 0.f;
	float LightScale = 1.f;
	float RimScale = 1.f;
	double ChangeTime = -100.0;
	bool bSignatureDue = false;
	/** The dais: its middle at the heroes' feet, the way to the camera, the camera's right. */
	FVector Centre = FVector::ZeroVector;
	FVector ToCamera = FVector::ForwardVector;
	FVector Side = FVector::RightVector;
};

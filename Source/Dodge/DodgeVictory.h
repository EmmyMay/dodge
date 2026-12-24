#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgeVictory.generated.h"

class ADodgeBurst;
class ADodgeCharacter;

/**
 * The level-clear celebration, played after the last wave and before the results screen (about 5.6 s, skippable
 * after 1.5 s). Spawned by ADodgeGameMode::ClearLevel. It runs in real time, so the slow motion does not stretch it.
 *
 *   0.0 s  the world drops into slow motion; every weapon still in the air shatters; the camera starts round James.
 *   1.15   a golden burst and petals round him, the victory sting, his flourish (A_Dodge_Armada); the title stamps in.
 *   1.3    the ninjas bow to him (held until about 4 s).
 *   1.6    fireworks in the sky either side of the title (drawn by the HUD: in the world the evening haze greyed them).
 *   1.9    the stars land one by one (a chime each); the score counts up from 2.9; NEW BEST at 4.2 if earned.
 *
 * The HUD draws the title, stars, score and NEW BEST from GetAge() and the timings below (ADodgeHUD::DrawVictory, DodgeHUD.cpp).
 */
UCLASS()
class DODGE_API ADodgeVictory : public AActor
{
	GENERATED_BODY()

public:
	ADodgeVictory();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Starts it. Throwers: the ninjas (ADodgeLauncher), who stop to bow. */
	void Begin(ADodgeCharacter* InPlayer, const TArray<AActor*>& InThrowers);
	bool IsPlaying() const { return bPlaying; }
	/** Ends it now, if it has played for at least SkipAfter. Returns true if it did. */
	bool Skip();
	/** Real seconds since it began. */
	float GetAge() const { return Age; }
	bool WasSkipped() const { return bSkipped; }

	// ---- Timings, in real seconds from the start (the HUD's overlay uses the same) ----
	static constexpr float SkipAfter = 1.5f;
	static constexpr float BurstAt = 1.15f;
	static constexpr float TitleAt = 1.15f;
	static constexpr float StarsAt = 1.9f;
	static constexpr float StarGap = 0.35f;
	static constexpr float ScoreAt = 2.9f;
	static constexpr float ScoreSeconds = 1.1f;
	static constexpr float BestAt = 4.2f;
	static constexpr float Length = 5.6f;
	static float StarAt(int32 Index) { return StarsAt + StarGap * Index; }

	/** One firework: when it goes up and bursts, where (0..1 of the screen), its colours and its pattern's seed. */
	struct FFirework
	{
		float LaunchAt = 0.f;
		float BurstAt = 0.f;
		FVector2D Screen = FVector2D::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		FLinearColor Inner = FLinearColor::White;
		int32 Seed = 0;
	};
	static constexpr int32 FireworkCount = 8;
	static constexpr float FireworkRise = 0.45f;
	static constexpr float FireworkLife = 1.5f;
	/** The same every time, so the HUD's drawing and this actor's bangs agree. */
	static FFirework GetFirework(int32 Index);

private:
	void Shatter();
	void GoldenBurst();
	void UpdateFireworks();
	void UpdateBows();
	void Finish();

	TWeakObjectPtr<ADodgeCharacter> Player;
	TArray<TWeakObjectPtr<AActor>> Throwers;
	/** Each thrower's skeleton and its animation (same order as Throwers), found once in Begin. */
	TArray<TWeakObjectPtr<class USkeletalMeshComponent>> ThrowerMeshes;
	TArray<TWeakObjectPtr<class UDodgeNinjaAnimInstance>> ThrowerAnimations;
	float Age = 0.f;
	int32 FireworksLaunched = 0;
	int32 FireworksBurst = 0;
	int32 StarsChimed = 0;
	bool bPlaying = false;
	bool bSkipped = false;
	bool bBurst = false;
	bool bPosed = false;
	bool bBestShown = false;
};
